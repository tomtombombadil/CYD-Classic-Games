// reTerminal Sticky: the power latch, the three buttons and deep sleep.
// Seeed's rules (board_init() and sticky_power.cpp in their repo): HOLD and
// LOCK go high at once and stay high - they are what keeps a battery-run
// board on; across deep sleep they are held high, and the AI button
// (active low) wakes the board, which then starts afresh.
#include "boards/board_select.h"

#ifdef STICKY_PIN_POWER_HOLD

#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_sleep.h>

namespace {

constexpr uint32_t kDebounceMs = 30;
constexpr uint32_t kSleepHoldMs = 2000;        // hold the AI button this long to sleep

struct Button {
    uint8_t  pin;
    bool     down = false;                     // debounced
    bool     raw = false;
    uint32_t raw_at = 0, down_at = 0;
    bool     armed = false;                    // seen released since boot
    bool     long_fired = false;
};
Button ai{STICKY_PIN_POWER_BTN}, up{STICKY_PIN_BTN_UP}, dn{STICKY_PIN_BTN_DOWN};

void begin_button(Button& b)
{
    pinMode(b.pin, INPUT_PULLUP);
    b.raw = b.down = digitalRead(b.pin) == LOW;
    b.armed = !b.down;                         // a press still held from waking doesn't count
}

// true = the debounced state changed
bool update(Button& b, uint32_t now)
{
    const bool r = digitalRead(b.pin) == LOW;
    if (r != b.raw) { b.raw = r; b.raw_at = now; }
    if (b.raw == b.down || now - b.raw_at < kDebounceMs) return false;
    b.down = b.raw;
    if (b.down) { b.down_at = now; b.long_fired = false; }
    else if (!b.armed) { b.armed = true; return false; }
    return true;
}

void hold_output(gpio_num_t pin, int level)
{
    gpio_hold_dis(pin);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    gpio_set_level(pin, level);
    gpio_hold_en(pin);
}

} // namespace

void sticky_power_begin()
{
    const gpio_num_t hold = gpio_num_t(STICKY_PIN_POWER_HOLD);
    const gpio_num_t lock = gpio_num_t(STICKY_PIN_POWER_LOCK);
    // After deep sleep the latch pins are still held high: set the output
    // levels first, then let go of the holds, so power never dips
    gpio_set_direction(hold, GPIO_MODE_OUTPUT);
    gpio_set_level(hold, 1);
    gpio_set_direction(lock, GPIO_MODE_OUTPUT);
    gpio_set_level(lock, 1);
    gpio_deep_sleep_hold_dis();
    const int held[] = {STICKY_PIN_POWER_HOLD, STICKY_PIN_POWER_LOCK, STICKY_PIN_POWER_BTN,
                        STICKY_PIN_EPD_EN, STICKY_PIN_TOUCH_EN, STICKY_PIN_TOUCH_RST,
                        STICKY_PIN_MIC_EN, STICKY_PIN_SD_EN, BOARD_PIN_SPEAKER};
    for (int p : held) gpio_hold_dis(gpio_num_t(p));
    gpio_set_level(hold, 1);
    gpio_set_level(lock, 1);
    delay(100);                                // rails settle (Seeed)

    // Quiet the extras: microphone off, buzzer low, SD off the bus
    pinMode(STICKY_PIN_MIC_EN, OUTPUT);
    digitalWrite(STICKY_PIN_MIC_EN, LOW);
    pinMode(BOARD_PIN_SPEAKER, OUTPUT);
    digitalWrite(BOARD_PIN_SPEAKER, LOW);
    pinMode(STICKY_PIN_SD_CS, OUTPUT);
    digitalWrite(STICKY_PIN_SD_CS, HIGH);

    begin_button(ai);
    begin_button(up);
    begin_button(dn);
    if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT1) Serial.println("[power] woke by the AI button");
}

StickyButton sticky_buttons_loop()
{
    const uint32_t now = millis();
    StickyButton out = StickyButton::None;
    if (update(ai, now) && !ai.down && !ai.long_fired) out = StickyButton::Clean;   // short press
    if (ai.down && ai.armed && !ai.long_fired && now - ai.down_at >= kSleepHoldMs) {
        ai.long_fired = true;
        out = StickyButton::Sleep;
    }
    // Up and Down have no job in the games yet; they are logged so a
    // board can be checked from the serial log
    if (update(up, now) && up.down) Serial.println("[buttons] Up");
    if (update(dn, now) && dn.down) Serial.println("[buttons] Down");
    return out;
}

[[noreturn]] void sticky_power_sleep()
{
    // Wait for the button to be let go, or it would wake the board at once
    while (digitalRead(STICKY_PIN_POWER_BTN) == LOW) delay(20);
    delay(60);

    hold_output(gpio_num_t(STICKY_PIN_POWER_HOLD), 1);
    hold_output(gpio_num_t(STICKY_PIN_POWER_LOCK), 1);
    hold_output(gpio_num_t(STICKY_PIN_EPD_EN), 1);   // the panel keeps its rail (Seeed)
    hold_output(gpio_num_t(STICKY_PIN_TOUCH_EN), 0);
    hold_output(gpio_num_t(STICKY_PIN_TOUCH_RST), 0);
    hold_output(gpio_num_t(STICKY_PIN_MIC_EN), 0);
    hold_output(gpio_num_t(STICKY_PIN_SD_EN), 0);
    hold_output(gpio_num_t(BOARD_PIN_SPEAKER), 0);

    const gpio_num_t wake = gpio_num_t(STICKY_PIN_POWER_BTN);
    gpio_hold_dis(wake);
    gpio_set_direction(wake, GPIO_MODE_INPUT);
    gpio_pullup_en(wake);
    gpio_pulldown_dis(wake);
    gpio_hold_en(wake);
    esp_sleep_enable_ext1_wakeup_io(1ULL << STICKY_PIN_POWER_BTN, ESP_EXT1_WAKEUP_ANY_LOW);
    gpio_deep_sleep_hold_en();
    Serial.println("[power] deep sleep; the AI button wakes the board");
    Serial.flush();
    delay(50);
    esp_deep_sleep_start();
}

#endif // STICKY_PIN_POWER_HOLD
