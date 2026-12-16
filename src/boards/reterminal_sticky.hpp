// Seeed Studio reTerminal Sticky: ESP32-S3 with a 3.97" 800x480 black and
// white e-paper panel and GT911 capacitive touch.
//
// Pins and power rules from Seeed's own repo, the source of truth
// (github.com/Seeed-Projects/OSHW-reTerminal-Sticky, MIT:
// examples/esp-idf/*/main/pin_config.h, the schematic, board_init()):
//   ESP32-S3R8 (8 MB octal PSRAM) + 32 MB QSPI flash; USB-C through a
//   CH343P USB-UART bridge (GPIO 43/44, auto reset) - not native USB
//   Power latch    : HOLD 45 + LOCK 46, driven high at once and kept high
//                    (held through deep sleep); the AI button wakes it
//   E-paper on SPI2: MOSI 14, SCK 13, MISO 12, CS 15, DC 16, RST 17,
//                    BUSY 18, panel power EN 47. Controller SSD1677 or
//                    SSD2677, found at start (Seeed's seeed_epaper
//                    component, lib/seeed_epaper). 3-wire: ID and
//                    temperature come back over MOSI.
//   microSD        : same SPI2 bus, CS 8, power SD_EN 10 (high = on),
//                    card detect 11 (low = card in)
//   Touch GT911    : I2C SCL 2, SDA 3, INT 21, RST 41, power EN 42
//   Sensors I2C    : SCL 0, SDA 1 - SHT40 0x44, LSM6DS3TR-C 0x6A,
//                    PCF8563 RTC 0x51, BQ27220 fuel gauge 0x55
//   Buttons        : AI / power 4, Up 5, Down 6 (all low = pressed)
//   Buzzer         : GPIO 48, PWM (LEDC)
//   Charger        : BQ25616, EN_BAT_CHGn 39 (low = charging allowed);
//                    USB power detect 9 (high = USB)
//   PDM mic        : CLK 19, DATA 20, EN 38 (unused)
//
// The games' screen: LVGL draws a 240x400 portrait picture (the 2.8"
// CYD's width, so every layout already fits) into a canvas in PSRAM, and
// each picture pixel becomes 2x2 panel pixels (480x800 = the panel turned
// to portrait). Colors become black and white by ordered dithering at
// the panel's full resolution. src/hal/sticky_display.cpp does that and
// the refreshes; it runs them on its own task so touch never waits.
//
// Do not include directly - include boards/board_select.h.
#pragma once

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#define BOARD_EPAPER            1    // slow refresh, black and white, no backlight
#define BOARD_STICKY_NAMES      1    // "Sticky" where other boards say "CYD" (Tom)
#define BOARD_TOUCH_RESISTIVE   0
#define BOARD_PIN_BOOT_BTN      4    // the AI / power button
#define BOARD_SD_USABLE         1
#define BOARD_SD_SHARED_SPI     1    // SD shares SPI2 with the panel (ESP-IDF sdspi)
#define BOARD_PIN_SPEAKER       48   // passive buzzer, no amplifier

#define STICKY_PIN_POWER_BTN    4
#define STICKY_PIN_POWER_HOLD   45
#define STICKY_PIN_POWER_LOCK   46
#define STICKY_PIN_BTN_UP       5
#define STICKY_PIN_BTN_DOWN     6
#define STICKY_PIN_EXT_POWER    9
#define STICKY_PIN_CHARGE_EN    39
#define STICKY_PIN_EPD_MOSI     14
#define STICKY_PIN_EPD_SCK      13
#define STICKY_PIN_EPD_MISO     12
#define STICKY_PIN_EPD_CS       15
#define STICKY_PIN_EPD_DC       16
#define STICKY_PIN_EPD_RST      17
#define STICKY_PIN_EPD_BUSY     18
#define STICKY_PIN_EPD_EN       47
#define STICKY_PIN_SD_CS        8
#define STICKY_PIN_SD_EN        10
#define STICKY_PIN_SD_DETECT    11
#define STICKY_PIN_TOUCH_SCL    2
#define STICKY_PIN_TOUCH_SDA    3
#define STICKY_PIN_TOUCH_INT    21
#define STICKY_PIN_TOUCH_RST    41
#define STICKY_PIN_TOUCH_EN     42
#define STICKY_PIN_SENSOR_SCL   0
#define STICKY_PIN_SENSOR_SDA   1
#define STICKY_PIN_MIC_EN       38
#define STICKY_TOUCH_I2C_PORT   0
#define STICKY_SENSOR_I2C_PORT  1

// The picture LVGL draws, and how much bigger each of its pixels is on the
// panel (800x480 landscape, used as 480x800 portrait).
#define STICKY_CANVAS_W         240
#define STICKY_CANVAS_H         400
#define STICKY_SCALE            2

// The display for the rest of the firmware. It is a LovyanGFX sprite (a
// canvas in PSRAM) so the splash's JPEG decoder and the drawing calls work
// unchanged; the calls below that a real panel answers are replaced.
// After drawing outside LVGL, call display() to show the canvas.
class LGFX : public lgfx::LGFX_Sprite
{
public:
    bool init();                               // panel, touch, canvas
    void initDMA() {}
    void setBrightness(uint8_t) {}             // e-paper: no light
    void invertDisplay(bool invert);           // white on black, at the next refresh
    uint_fast8_t getTouch(lgfx::touch_point_t* tp, uint_fast8_t count = 1);
    void setTouchCalibrate(uint16_t*) {}       // capacitive: no calibration
    void calibrateTouch(uint16_t*, uint32_t, uint32_t, uint8_t) {}
    void display();                            // show the canvas (refresh soon)
};

// Board services in src/hal/sticky_*.cpp (main.cpp calls them).
void sticky_power_begin();                     // first thing at boot: hold the power latch
void sticky_display_loop();                    // from loop(): starts the next refresh when due
void sticky_display_clean();                   // next refresh is a full one (clears ghosting)
// The splash: a ready four-grey panel frame (tools/make_sticky_splash.py),
// sent with the Gray4 refresh instead of the canvas. False = not sent.
bool sticky_display_gray4(const uint8_t* picture);
void sticky_display_sleep();                   // finish refreshing, then the panel's sleep mode
const char* sticky_display_controller();       // "SSD1677" / "SSD2677" / "none"
// Buttons, from loop(). Returns what happened since the last call.
enum class StickyButton : uint8_t { None, Clean, Sleep };
StickyButton sticky_buttons_loop();
// Deep sleep until the AI button is pressed (the picture stays on the
// panel). Starting again is a fresh boot. Never returns.
[[noreturn]] void sticky_power_sleep();
// Sensors: one line each for About (battery, charging, temperature,
// humidity, clock, tilt). Writes at most `cap` bytes.
void sticky_sensors_begin();
void sticky_sensors_info(char* out, size_t cap);
bool sticky_sensors_temperature(float* celsius);
