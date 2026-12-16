// reTerminal Sticky: the e-paper panel and the GT911 touch behind `LGFX`
// (src/boards/reterminal_sticky.hpp explains the picture and the pins).
//
// The panel itself is driven by Seeed's own seeed_epaper component
// (lib/seeed_epaper, MIT), which finds out whether this unit has an
// SSD1677 or an SSD2677 and knows how each refreshes. This file only:
//   - turns the 240x400 color canvas into the panel's 800x480 frame, 2x2
//     panel pixels per canvas pixel. Game screens: each color becomes one
//     of four greys by brightness - white, light, dark, black - drawn as
//     fixed dot patterns (a 4x4 ordered dither), because only the
//     black-and-white partial refresh is quick and doesn't blink. The
//     games' themes are re-colored in exactly those greys on e-paper
//     (ui::set_greyscale). The first picture, the splash, uses the panel's
//     real four-grey mode instead (a full refresh, which the first picture
//     gets anyway), dithered to those four levels (Tom, 2026-12-16: "Grey
//     patterns + real grey splash").
//   - skips a refresh when the new frame is the same as the one shown, and
//   - runs the refreshes on a task of their own, one at a time: a picture
//     that changes while the panel is still busy waits and goes next, so
//     LVGL and touch never wait for the panel.
// Refreshes are partial (fast, no flashing), as in Seeed's dashboard, with a
// full one every kPartialLimit refreshes to clear the ghosting partials
// leave behind (and whenever the AI button asks for one).
#include "boards/board_select.h"

#ifdef STICKY_PIN_POWER_HOLD

#include <Arduino.h>
#include <atomic>
#include <cstring>
#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "epaper_panel.h"
#include "lvgl_port.h"

namespace {

constexpr int kPanelW = 800;                   // native: landscape, 1 bit a pixel
constexpr int kPanelH = 480;
constexpr int kStride = kPanelW / 8;
constexpr size_t kFrameBytes = size_t(kStride) * kPanelH;
constexpr int kCanvasW = STICKY_CANVAS_W;
constexpr int kCanvasH = STICKY_CANVAS_H;
static_assert(kCanvasW * STICKY_SCALE == kPanelH && kCanvasH * STICKY_SCALE == kPanelW,
              "the canvas, scaled, must fill the panel turned to portrait");

// Seeed's dashboard: up to 20 partial refreshes, then a full one
constexpr unsigned kPartialLimit = 20;
// A picture is sent once it has stopped changing for kSettleMs (a tap's
// highlight and the move after it go as one refresh), or after kMaxWaitMs
// of steady change (an animation still gets a refresh now and then).
constexpr uint32_t kSettleMs  = 40;
constexpr uint32_t kMaxWaitMs = 300;
// While the stylus is down, the picture waits (up to kTouchHoldMs): a key's
// pressed look would otherwise take a whole refresh of its own, and what
// the tap does would wait for that refresh to finish - two refreshes a tap.
// Held, the press and its result go out as one refresh after the lift.
constexpr uint32_t kTouchHoldMs = 600;
// After the lift, LVGL needs a read and a frame to act on the tap
constexpr uint32_t kAfterLiftMs = 60;
// The panel goes to standby when nothing changed for this long (Seeed:
// standby is an idle step, not part of every refresh)
constexpr uint32_t kStandbyMs = 3000;

seeed_epaper_panel_handle_t panel = nullptr;
spi_device_handle_t         spi = nullptr;
seeed_epaper_panel_model_t  model = SEEED_EPAPER_PANEL_SSD1677;
uint8_t*     frame = nullptr;                  // the 1-bit frame the task sends
uint8_t*     shown = nullptr;                  // the last 1-bit frame sent (skip repeats)
uint8_t*     gray = nullptr;                   // the splash's four-grey frame (freed after)
std::atomic<bool> job_gray{false};             // the task's job is `gray`
bool     gray_first = true;                    // the first picture goes out in grey
TaskHandle_t task = nullptr;
std::atomic<bool> busy{false};                 // the task owns `frame`
std::atomic<bool> clean{true};                 // next refresh full (the first one is)
bool     pending = false;                      // the canvas changed since the last send
uint32_t pending_since = 0, changed_at = 0;
bool     inverted = false;
bool     ready = false;

// ---- Canvas -> panel frame -------------------------------------------------

// 4x4 ordered dither (Bayer), 0..15
constexpr uint8_t kBayer[4][4] = {
    {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

// Brightness 0..255 of a canvas pixel (RGB565, bytes swapped as LovyanGFX
// keeps them), weighted 0.30 / 0.59 / 0.11
inline uint32_t lum(uint16_t raw)
{
    const uint16_t v = uint16_t(raw >> 8 | raw << 8);
    const uint32_t r = (v >> 11) & 0x1F, g = (v >> 5) & 0x3F, b = v & 0x1F;
    return (r * 527 * 77 + g * 259 * 150 + b * 527 * 29) >> 14;   // 5/6-bit channels to 0..255
}

// One of the four greys: 0 black, 1 dark, 2 light, 3 white. The grey
// themes use 0x00 / 0x55 / 0xAA / 0xFF; anything else (a custom theme's
// colors, text edges) goes to the nearest.
inline uint8_t grey4(uint16_t raw)
{
    const uint32_t y = lum(raw);
    return y >= 213 ? 3 : y >= 128 ? 2 : y >= 43 ? 1 : 0;
}

// How many of the 16 dots in a 4x4 tile are white for each grey: black 0,
// dark a third (5), light two thirds (11), white all
constexpr uint8_t kWhiteDots[4] = {0, 5, 11, 16};

// Text on a dot pattern is hard to read (Tom, 2026-12-16: "go through each
// and every screen"), and on the four-grey screens text sits on light and
// dark fills in many places. So a grey pixel is drawn as its pattern only
// inside an even patch of that grey: one that touches anything else - text,
// a line, an edge - becomes solid, the opposite of what it touches (next to
// black it turns white, next to white black; between two greys or between
// black and white it goes to the nearer one). Black text on a light fill
// gets a clean white edge, white text on a dark fill a black one, grey text
// turns solid, and shapes on a pattern get an outline.
uint8_t* cls = nullptr;                        // each canvas pixel's grey, 0..3

inline uint8_t settled(int sx, int sy)
{
    const uint8_t c = cls[sy * kCanvasW + sx];
    if (c == 0 || c == 3) return c;
    bool even = true, black = false, white = false;
    for (int dy = -1; dy <= 1; ++dy) {
        const int y = sy + dy < 0 ? 0 : sy + dy >= kCanvasH ? kCanvasH - 1 : sy + dy;
        const uint8_t* row = cls + y * kCanvasW;
        for (int dx = -1; dx <= 1; ++dx) {
            const int x = sx + dx < 0 ? 0 : sx + dx >= kCanvasW ? kCanvasW - 1 : sx + dx;
            const uint8_t n = row[x];
            even &= n == c;
            black |= n == 0;
            white |= n == 3;
        }
    }
    if (even) return c;
    if (white && !black) return 0;
    if (black && !white) return 3;
    return c == 2 ? 3 : 0;
}

// The panel frame, as Seeed's dashboard lays it out for its 180-degree
// turn with mirror_x: frame pixel (bx, by) shows canvas pixel
// (by / 2, (799 - bx) / 2). 1 = white.
void convert(const uint16_t* canvas, uint8_t* out, bool invert)
{
    for (int i = 0; i < kCanvasW * kCanvasH; ++i) cls[i] = grey4(canvas[i]);
    static uint8_t col[kCanvasH];              // one canvas column's dots
    for (int by = 0; by < kPanelH; ++by) {
        const int sx = by / STICKY_SCALE;
        if (by % STICKY_SCALE == 0) {
            for (int sy = 0; sy < kCanvasH; ++sy) col[sy] = kWhiteDots[settled(sx, sy)];
        }
        const uint8_t* bay = kBayer[by & 3];
        uint8_t* row = out + by * kStride;
        for (int byte = 0; byte < kStride; ++byte) {
            uint8_t bits = 0;
            for (int bit = 0; bit < 8; ++bit) {
                const int bx = byte * 8 + bit;
                const int sy = (kPanelW - 1 - bx) / STICKY_SCALE;
                const bool white = bay[bx & 3] < col[sy];
                if (white != invert) bits |= uint8_t(0x80 >> bit);
            }
            row[byte] = bits;
        }
    }
}

// The splash in the panel's four-grey mode: 2 bits a pixel, four pixels a
// byte, first pixel in the top bits, 0 = black .. 3 = white (Seeed's Gray4
// format), same layout as convert(). The picture is a painting, so its
// brightness is dithered between the four levels.
void convert_gray4(const uint16_t* canvas, uint8_t* out, bool invert)
{
    constexpr int kGrayStride = kPanelW / 4;
    for (int by = 0; by < kPanelH; ++by) {
        const int sx = by / STICKY_SCALE;
        const uint8_t* bay = kBayer[by & 3];
        uint8_t* row = out + by * kGrayStride;
        for (int byte = 0; byte < kGrayStride; ++byte) {
            uint8_t bits = 0;
            for (int k = 0; k < 4; ++k) {
                const int bx = byte * 4 + k;
                const int sy = (kPanelW - 1 - bx) / STICKY_SCALE;
                const uint32_t y = lum(canvas[sy * kCanvasW + sx]);
                uint32_t level = (y * 48 + bay[bx & 3] * 255) / (255 * 16);   // 0..3
                if (level > 3) level = 3;
                if (invert) level = 3 - level;
                bits |= uint8_t(level << (6 - 2 * k));
            }
            row[byte] = bits;
        }
    }
}

// ---- Refresh task --------------------------------------------------------------

unsigned partials = 0;
bool     failed = false;
bool     standby_due = false;

void refresh_task(void*)
{
    const seeed_epaper_area_t all = {0, 0, kPanelW, kPanelH};
    for (;;) {
        const TickType_t wait = standby_due ? pdMS_TO_TICKS(kStandbyMs) : portMAX_DELAY;
        if (ulTaskNotifyTake(pdTRUE, wait) == 0) {
            // Idle long enough: standby
            if (seeed_epaper_panel_standby(panel) != ESP_OK) failed = true;
            standby_due = false;
            continue;
        }
        const uint32_t t0 = millis();
        esp_err_t err;
        const char* kind;
        if (job_gray) {
            // Seeed's Gray4 steps: write the 2-bit frame, then a gray refresh
            err = seeed_epaper_panel_write_bitmap_gray4(panel, &all, gray, kPanelW / 4);
            if (err == ESP_OK) err = seeed_epaper_panel_commit(panel, &all, SEEED_EPAPER_REFRESH_GRAY4);
            clean = true;                      // back to black and white with a full refresh
            kind = "gray";
        } else {
            const bool full = clean.exchange(false) || failed || partials >= kPartialLimit;
            err = seeed_epaper_panel_refresh_area(
                panel, &all, frame, kStride, SEEED_EPAPER_PIXEL_FORMAT_MONO1_MSB,
                full ? SEEED_EPAPER_REFRESH_FULL : SEEED_EPAPER_REFRESH_PARTIAL);
            partials = full ? 0 : partials + 1;
            kind = full ? "full" : "partial";
        }
        failed = err != ESP_OK;
        // Standby after a gray refresh times out on the SSD1677 (Seeed's
        // dashboard skips it there); a black-and-white refresh follows anyway
        standby_due = !job_gray;
        if (failed) Serial.printf("[epaper] %s refresh failed: %s\n", kind, esp_err_to_name(err));
        else Serial.printf("[epaper] %s refresh %lu ms\n", kind, (unsigned long)(millis() - t0));
        if (failed) memset(shown, 0xA5, kFrameBytes);   // resend the next frame whatever it is
        job_gray = false;
        busy = false;
    }
}

// ---- Touch (GT911) -------------------------------------------------------------

constexpr uint32_t kI2cHz = 400000;
uint8_t  touch_addr = 0;
uint16_t sensor_w = 800, sensor_h = 480;       // the controller's own coordinate range

bool gt_read(uint16_t reg, uint8_t* buf, size_t n)
{
    const uint8_t r[2] = {uint8_t(reg >> 8), uint8_t(reg)};
    return lgfx::i2c::transactionWriteRead(STICKY_TOUCH_I2C_PORT, touch_addr, r, 2, buf, n, kI2cHz).has_value();
}

bool gt_write(uint16_t reg, uint8_t v)
{
    const uint8_t d[3] = {uint8_t(reg >> 8), uint8_t(reg), v};
    return lgfx::i2c::transactionWrite(STICKY_TOUCH_I2C_PORT, touch_addr, d, 3, kI2cHz).has_value();
}

// GT911 picks its address from INT's level while RST rises: low = 0x5D,
// high = 0x14 (Seeed's gt911 component, same timings)
void gt_reset(uint8_t addr)
{
    pinMode(STICKY_PIN_TOUCH_RST, OUTPUT);
    pinMode(STICKY_PIN_TOUCH_INT, OUTPUT);
    digitalWrite(STICKY_PIN_TOUCH_RST, LOW);
    digitalWrite(STICKY_PIN_TOUCH_INT, addr == 0x5D ? LOW : HIGH);
    delay(20);
    digitalWrite(STICKY_PIN_TOUCH_RST, HIGH);
    delay(10);
    digitalWrite(STICKY_PIN_TOUCH_INT, LOW);
    delay(60);
    pinMode(STICKY_PIN_TOUCH_INT, INPUT);
    delay(50);
}

bool touch_begin()
{
    pinMode(STICKY_PIN_TOUCH_EN, OUTPUT);
    digitalWrite(STICKY_PIN_TOUCH_EN, HIGH);
    delay(250);
    lgfx::i2c::init(STICKY_TOUCH_I2C_PORT, STICKY_PIN_TOUCH_SDA, STICKY_PIN_TOUCH_SCL);
    for (uint8_t addr : {uint8_t(0x5D), uint8_t(0x14)}) {
        gt_reset(addr);
        touch_addr = addr;
        uint8_t id[4] = {};
        if (gt_read(0x8140, id, 4) && id[0] == '9' && id[1] == '1' && id[2] == '1') {
            delay(30);
            uint8_t res[4] = {};
            if (gt_read(0x8146, res, 4)) {
                const uint16_t w = res[0] | res[1] << 8, h = res[2] | res[3] << 8;
                if (w) sensor_w = w;
                if (h) sensor_h = h;
            }
            gt_write(0x814E, 0);
            Serial.printf("[touch] GT911 at 0x%02X, %ux%u\n", addr, sensor_w, sensor_h);
            return true;
        }
    }
    Serial.println("[touch] GT911 not found");
    touch_addr = 0;
    return false;
}

// The controller's point -> canvas pixel. Seeed's dashboard maps the point
// to its 800x480 landscape picture in two steps; the first of them is the
// 480x800 portrait this firmware draws, so we stop there and halve it.
void touch_to_canvas(uint16_t rx, uint16_t ry, int16_t* x, int16_t* y)
{
    uint32_t tx = uint32_t(rx) * kPanelW / sensor_w;        // 0..800 (Seeed: mapCoord)
    uint32_t ty = uint32_t(ry) * kPanelH / sensor_h;        // 0..480
    if (tx > kPanelW) tx = kPanelW;
    if (ty > kPanelH) ty = kPanelH;
    const uint32_t px = (tx * (kPanelH - 1) + kPanelW / 2) / kPanelW;            // 0..479
    const uint32_t py = ((kPanelH - ty) * (kPanelW - 1) + kPanelH / 2) / kPanelH; // 0..799
    *x = int16_t(px / STICKY_SCALE);
    *y = int16_t(py / STICKY_SCALE);
}

// One reading. The controller only reports when something changed, so
// "no news" keeps the last state. Runs on the touch task only.
void touch_poll(bool* down, int16_t* x, int16_t* y)
{
    uint8_t status = 0;
    if (!gt_read(0x814E, &status, 1) || !(status & 0x80)) return;
    const uint8_t n = status & 0x0F;
    if (n == 0 || n > 5) {
        *down = false;
    } else {
        uint8_t p[6] = {};
        if (gt_read(0x8150, p, sizeof p)) {
            touch_to_canvas(p[0] | p[1] << 8, p[2] | p[3] << 8, x, y);
            *down = true;
        }
    }
    gt_write(0x814E, 0);
}

// Touch has a task of its own that reads the controller every kTouchPollMs,
// whatever the main loop is doing (Tom, 2026-12-16: taps felt sluggish and
// were often missed). LVGL reads touch only between drawing frames; a quick
// tap that went down and up while it was drawing used to be lost
// completely. The task remembers such a tap, and the next read reports it
// as a press at the point it went down, then the release - so LVGL sees
// every tap.
constexpr uint32_t kTouchPollMs = 10;
portMUX_TYPE touch_mux = portMUX_INITIALIZER_UNLOCKED;
bool     touch_down = false;                   // stylus on the glass now
bool     touch_tap = false;                    // a press LVGL hasn't seen yet
int16_t  touch_x = 0, touch_y = 0;             // canvas pixels, rotation 0
int16_t  tap_x = 0, tap_y = 0;                 // where that press went down
std::atomic<uint32_t> touch_since{0};          // millis() the stylus went down, 0 = up
std::atomic<uint32_t> touch_lift{0};           // millis() it last came up

void touch_task(void*)
{
    bool down = false;
    int16_t x = 0, y = 0;
    for (;;) {
        const bool was = down;
        touch_poll(&down, &x, &y);
        portENTER_CRITICAL(&touch_mux);
        touch_down = down;
        touch_x = x;
        touch_y = y;
        if (down && !was) { touch_tap = true; tap_x = x; tap_y = y; }
        portEXIT_CRITICAL(&touch_mux);
        if (down != was) {
            if (!down) touch_lift = millis();
            touch_since = down ? (millis() | 1) : 0;
        }
        vTaskDelay(pdMS_TO_TICKS(kTouchPollMs));
    }
}

} // namespace

// ---- LGFX ---------------------------------------------------------------------

bool LGFX::init()
{
    // Panel power, SD kept off the bus (its CS high) - Seeed's board_init
    pinMode(STICKY_PIN_SD_CS, OUTPUT);
    digitalWrite(STICKY_PIN_SD_CS, HIGH);
    pinMode(STICKY_PIN_EPD_EN, OUTPUT);
    digitalWrite(STICKY_PIN_EPD_EN, HIGH);
    delay(100);

    // The canvas the firmware draws on
    setColorDepth(16);
    setPsram(true);
    if (!createSprite(kCanvasW, kCanvasH)) {
        Serial.println("[epaper] no memory for the canvas");
        return false;
    }
    fillScreen(TFT_WHITE);
    frame = static_cast<uint8_t*>(heap_caps_malloc(kFrameBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    shown = static_cast<uint8_t*>(heap_caps_malloc(kFrameBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    gray = static_cast<uint8_t*>(heap_caps_malloc(kFrameBytes * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    cls = static_cast<uint8_t*>(heap_caps_malloc(size_t(kCanvasW) * kCanvasH, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!frame || !shown || !cls) return false;
    memset(shown, 0xA5, kFrameBytes);            // matches no real frame
    gray_first = gray != nullptr;

    // The busy wait uses a GPIO interrupt (Arduino may have the service already)
    const esp_err_t isr = gpio_install_isr_service(0);
    if (isr != ESP_OK && isr != ESP_ERR_INVALID_STATE) return false;

    spi_bus_config_t bus = {};
    bus.mosi_io_num = STICKY_PIN_EPD_MOSI;
    bus.miso_io_num = STICKY_PIN_EPD_MISO;
    bus.sclk_io_num = STICKY_PIN_EPD_SCK;
    // Unused data pins must be -1: left at 0 they would take GPIO 0, the
    // sensor bus's SCL (Seeed hit exactly that)
    bus.quadwp_io_num = bus.quadhd_io_num = -1;
    bus.data4_io_num = bus.data5_io_num = bus.data6_io_num = bus.data7_io_num = -1;
    bus.max_transfer_sz = kFrameBytes;
    if (spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK) return false;

    spi_device_interface_config_t dev = {};
    dev.clock_speed_hz = 10 * 1000 * 1000;
    dev.mode = 0;
    dev.spics_io_num = STICKY_PIN_EPD_CS;
    dev.flags = SPI_DEVICE_HALFDUPLEX | SPI_DEVICE_3WIRE;   // reads come back over MOSI
    dev.queue_size = 4;
    if (spi_bus_add_device(SPI2_HOST, &dev, &spi) != ESP_OK) return false;

    seeed_epaper_panel_config_t cfg = {};
    cfg.spi_handle = spi;
    cfg.pin_cs = gpio_num_t(STICKY_PIN_EPD_CS);
    cfg.pin_dc = gpio_num_t(STICKY_PIN_EPD_DC);
    cfg.pin_rst = gpio_num_t(STICKY_PIN_EPD_RST);
    cfg.pin_busy = gpio_num_t(STICKY_PIN_EPD_BUSY);
    cfg.pin_enable = GPIO_NUM_NC;
    // Seeed's probe defaults; the component sets the final BUSY polarity
    // and reset timing once it knows the controller
    cfg.busy_timeout_ms = 30000;
    cfg.reset_low_ms = 20;
    cfg.reset_high_ms = 10;
    cfg.busy_level = 0;
    cfg.busy_level_valid = true;
    cfg.enable_level = 1;
    cfg.enable_level_valid = true;
    cfg.manual_cs = false;
    cfg.mirror_x = true;
    // "SSD1677" asks for the SSD family: it probes and may become SSD2677
    if (seeed_epaper_new_panel(SEEED_EPAPER_PANEL_SSD1677, &cfg, &panel) != ESP_OK) {
        Serial.println("[epaper] panel not found");
        return false;
    }
    seeed_epaper_panel_get_model(panel, &model);
    // Waveforms depend on temperature: the SHT40 knows it better than the
    // controller's own sensor (Seeed does the same)
    float c;
    if (sticky_sensors_temperature(&c)) seeed_epaper_panel_set_external_temperature(panel, c);
    Serial.printf("[epaper] %s\n", sticky_display_controller());

    if (xTaskCreatePinnedToCore(refresh_task, "epaper", 6144, nullptr, 2, &task, 0) != pdPASS) return false;
    ready = true;

    // The games still run without touch
    if (touch_begin()) xTaskCreatePinnedToCore(touch_task, "touch", 3072, nullptr, 3, nullptr, 0);
    return true;
}

void LGFX::invertDisplay(bool invert)
{
    if (invert == inverted) return;
    inverted = invert;
    display();
}

uint_fast8_t LGFX::getTouch(lgfx::touch_point_t* tp, uint_fast8_t count)
{
    if (!count || !tp) return 0;
    portENTER_CRITICAL(&touch_mux);
    // A press not reported yet comes first, at the point it went down - even
    // if the stylus is already up again (the next read is the release)
    const bool tap = touch_tap;
    const bool down = tap || touch_down;
    int16_t x = tap ? tap_x : touch_x, y = tap ? tap_y : touch_y;
    touch_tap = false;
    portEXIT_CRITICAL(&touch_mux);
    if (!down) return 0;
    if (getRotation() == 2) {                    // Rotate 180 (the canvas is drawn turned)
        x = kCanvasW - 1 - x;
        y = kCanvasH - 1 - y;
    }
    tp->x = x;
    tp->y = y;
    tp->size = 1;
    tp->id = 0;
    return 1;
}

void LGFX::display()
{
    const uint32_t now = millis();
    if (!pending) pending_since = now;
    pending = true;
    changed_at = now;
}

// ---- Board services ------------------------------------------------------------

void sticky_display_loop()
{
    if (!ready || !pending || busy) return;
    const uint32_t now = millis();
    if (now - changed_at < kSettleMs && now - pending_since < kMaxWaitMs) return;
    const uint32_t down_at = touch_since;
    if (down_at && now - down_at < kTouchHoldMs) return;
    if (!down_at && now - touch_lift < kAfterLiftMs) return;
    LGFX& gfx = lvgl_port_gfx();
    const uint16_t* canvas = static_cast<const uint16_t*>(gfx.getBuffer());
    pending = false;
    if (gray_first) {                            // the splash
        gray_first = false;
        convert_gray4(canvas, gray, inverted);
        memset(shown, 0xA5, kFrameBytes);
        job_gray = true;
    } else {
        if (gray) { heap_caps_free(gray); gray = nullptr; }   // the task is idle: done with it
        convert(canvas, frame, inverted);
        // Nothing changed on the panel (a redraw of the same picture): no refresh
        if (!clean && memcmp(frame, shown, kFrameBytes) == 0) return;
        memcpy(shown, frame, kFrameBytes);
    }
    busy = true;
    xTaskNotifyGive(task);
}

bool sticky_display_gray4(const uint8_t* picture)
{
    if (!ready || !gray || !gray_first) return false;
    for (uint32_t t0 = millis(); busy && millis() - t0 < 10000;) delay(10);
    if (busy) return false;
    gray_first = false;                          // this is the grey picture
    pending = false;                             // (the canvas isn't shown)
    memcpy(gray, picture, kFrameBytes * 2);
    if (inverted)
        for (size_t i = 0; i < kFrameBytes * 2; ++i) gray[i] = uint8_t(~gray[i]);   // 3 - level
    memset(shown, 0xA5, kFrameBytes);            // the next mono frame differs
    job_gray = true;
    busy = true;
    xTaskNotifyGive(task);
    return true;
}

void sticky_display_clean()
{
    clean = true;
    // Re-send what is on the canvas, as a full refresh
    if (ready) lvgl_port_gfx().display();
}

void sticky_display_sleep()
{
    if (!ready) return;
    // Send what is waiting (at once), then wait for the panel to finish
    changed_at = pending_since = millis() - kMaxWaitMs;
    for (uint32_t t0 = millis(); (pending || busy) && millis() - t0 < 10000;) {
        sticky_display_loop();
        delay(10);
    }
    seeed_epaper_panel_sleep(panel);
}

const char* sticky_display_controller()
{
    if (!panel) return "none";
    return model == SEEED_EPAPER_PANEL_SSD2677 ? "SSD2677" : "SSD1677";
}

#endif // STICKY_PIN_POWER_HOLD
