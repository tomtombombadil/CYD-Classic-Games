// Speaker on boards with an ES8311 audio codec (Freenove ESP32-S3 Display):
// the ESP32 sends 16 kHz samples over I2S, the codec turns them into sound
// and a small amplifier drives the speaker connector. Same tones as the
// PWM speaker (speaker.cpp): square waves, volume as amplitude
// (volume / 100)^2, 100 % = half of full scale.
//
// A small task makes the samples; i2s_channel_write() blocks while the DMA
// buffers are full, so the samples themselves keep the time - notes keep
// their length however busy loop() is. When nothing is written the driver
// sends silence (auto_clear).
//
// The codec's register values (16 kHz, MCLK = 256 x 16 kHz, I2S slave,
// 16-bit, DAC to the output) follow Espressif's es8311 driver (Apache-2.0,
// shipped in Freenove's examples); see THIRD_PARTY_NOTICES.md.
#include "speaker.h"

#include "boards/board_select.h"

#if defined(BOARD_AUDIO_ES8311)

#include <Arduino.h>
#include <driver/i2s_std.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

namespace {

constexpr uint32_t kRate      = 16000;
constexpr int      kBlock     = 128;          // samples per write (8 ms)
constexpr int      kMaxTones  = 24;
constexpr int32_t  kFullPeak  = 16000;        // 100 % volume (of 32767)
constexpr uint32_t kAmpOffMs  = 10000;        // amp on this long after the last sound
constexpr uint32_t kAmpWakeMs = 100;          // the amp takes ~100 ms to wake
constexpr uint8_t  kCodecAddr = 0x18;

SpeakerTone        queue[kMaxTones];
int                count = 0;
uint32_t           gen = 0;                   // changes on every play / stop
int16_t            peak = 0;
bool               ready = false;
i2s_chan_handle_t  tx = nullptr;
TaskHandle_t       task = nullptr;
SemaphoreHandle_t  lock = nullptr;
int16_t            block[kBlock];

bool reg(uint8_t r, uint8_t v)
{
    return lgfx::i2c::writeRegister8(BOARD_I2C_PORT, kCodecAddr, r, v, 0, 100000).has_value();
}

bool codec_init()
{
    // The touch controller set the I2C bus up already (LovyanGFX); this
    // makes sure it is up even if touch failed.
    lgfx::i2c::init(BOARD_I2C_PORT, BOARD_PIN_I2C_SDA, BOARD_PIN_I2C_SCL);
    if (!reg(0x00, 0x1F)) return false;       // reset
    delay(20);
    static const uint8_t seq[][2] = {
        {0x00, 0x00}, {0x00, 0x80},           // power on, slave mode
        {0x01, 0x3F},                         // all clocks on, MCLK from its pin
        {0x02, 0x00},                         // pre-divide 1, multiply 1 (4.096 MHz)
        {0x03, 0x10}, {0x04, 0x10},           // ADC / DAC oversampling
        {0x05, 0x00},                         // ADC / DAC clock dividers 1
        {0x06, 0x03}, {0x07, 0x00}, {0x08, 0xFF},  // BCLK / LRCK dividers
        {0x09, 0x0C}, {0x0A, 0x0C},           // serial port in / out: I2S, 16-bit
        {0x0D, 0x01},                         // analog power up
        {0x0E, 0x02},                         // PGA + ADC modulator
        {0x12, 0x00},                         // DAC power up
        {0x13, 0x10},                         // output driver on
        {0x1C, 0x6A},                         // ADC equaliser bypass
        {0x37, 0x08},                         // DAC equaliser bypass
        {0x32, 0xBF},                         // DAC volume 0 dB (volume = samples)
    };
    for (auto& s : seq)
        if (!reg(s[0], s[1])) return false;
    return true;
}

void amp(bool on)
{
    digitalWrite(BOARD_PIN_AUDIO_EN, on ? LOW : HIGH);   // low = amplifier on
}

// Plays the queue from the start; false = a new play / stop came in
bool play_queue()
{
    SpeakerTone t[kMaxTones];
    xSemaphoreTake(lock, portMAX_DELAY);
    const int n = count;
    const uint32_t g = gen;
    const int16_t p = peak;
    for (int k = 0; k < n; ++k) t[k] = queue[k];
    xSemaphoreGive(lock);

    uint32_t phase = 0;
    for (int k = 0; k < n; ++k) {
        uint32_t left = uint32_t(t[k].ms) * kRate / 1000;
        const uint32_t step = t[k].hz ? uint32_t((uint64_t(t[k].hz) << 32) / kRate) : 0;
        while (left) {
            const int m = left < uint32_t(kBlock) ? int(left) : kBlock;
            for (int i = 0; i < m; ++i) {
                if (step) {
                    block[i] = (phase & 0x80000000u) ? p : int16_t(-p);
                    phase += step;
                } else {
                    block[i] = 0;
                }
            }
            size_t done = 0;
            i2s_channel_write(tx, block, m * sizeof(int16_t), &done, portMAX_DELAY);
            left -= m;
            if (gen != g) return false;
        }
    }
    return true;
}

void audio_task(void*)
{
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        amp(true);
        vTaskDelay(pdMS_TO_TICKS(kAmpWakeMs));
        bool more = true;
        while (more) {
            while (!play_queue()) {}
            // Let the buffered sound out, then the amplifier goes off -
            // unless another sound starts first.
            more = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(kAmpOffMs)) != 0;
        }
        amp(false);
    }
}

} // namespace

void speaker_begin()
{
    pinMode(BOARD_PIN_AUDIO_EN, OUTPUT);
    amp(false);

    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan.dma_desc_num  = 4;
    chan.dma_frame_num = kBlock;
    chan.auto_clear    = true;              // silence when nothing is written
    if (i2s_new_channel(&chan, &tx, nullptr) != ESP_OK) {
        Serial.println("[speaker] I2S channel failed");
        return;
    }
    i2s_std_config_t std = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG(kRate),   // MCLK = 256 x rate
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .mclk = gpio_num_t(BOARD_PIN_I2S_MCLK),
            .bclk = gpio_num_t(BOARD_PIN_I2S_BCLK),
            .ws   = gpio_num_t(BOARD_PIN_I2S_WS),
            .dout = gpio_num_t(BOARD_PIN_I2S_DOUT),
            .din  = I2S_GPIO_UNUSED,
            .invert_flags = {},
        },
    };
    if (i2s_channel_init_std_mode(tx, &std) != ESP_OK || i2s_channel_enable(tx) != ESP_OK) {
        Serial.println("[speaker] I2S setup failed");
        return;
    }
    // The codec needs MCLK running before it is set up
    if (!codec_init()) {
        Serial.println("[speaker] ES8311 codec not answering - no sound");
        return;
    }
    lock = xSemaphoreCreateMutex();
    if (!lock || xTaskCreatePinnedToCore(audio_task, "audio", 3072, nullptr, 5, &task, 0) != pdPASS) {
        Serial.println("[speaker] audio task failed");
        return;
    }
    ready = true;
}

void speaker_play(const SpeakerTone* tones, int n, uint8_t volume)
{
    if (!ready || n <= 0) return;
    if (!volume) { speaker_stop(); return; }
    if (volume > 100) volume = 100;
    if (n > kMaxTones) n = kMaxTones;
    const float a = (volume / 100.0f) * (volume / 100.0f);
    xSemaphoreTake(lock, portMAX_DELAY);
    for (int k = 0; k < n; ++k) queue[k] = tones[k];
    count = n;
    peak = int16_t(a * kFullPeak + 0.5f);
    if (!peak) peak = 1;
    ++gen;
    xSemaphoreGive(lock);
    xTaskNotifyGive(task);
}

void speaker_stop()
{
    if (!ready) return;
    xSemaphoreTake(lock, portMAX_DELAY);
    count = 0;
    ++gen;
    xSemaphoreGive(lock);
    xTaskNotifyGive(task);
}

void speaker_loop() {}

#endif
