#include "board_extras.h"

#include <Arduino.h>
#include "boards/board_select.h"

#ifdef STICKY_PIN_POWER_HOLD

// ---- Seeed reTerminal Sticky ----------------------------------------------------
#include "hal/lvgl_port.h"
#include "hal/speaker.h"
#include "ui/shell.h"

void board_begin() { sticky_power_begin(); }

void board_idle() { sticky_display_loop(); }

namespace {

// The picture stays on the e-paper while the board sleeps, so say so on it
void sleep_now()
{
    ui::log_event("Sleep (AI button held)");
    ui::app_save_current();
    speaker_stop();
    LGFX& gfx = lvgl_port_gfx();
    const int h = 44;
    gfx.fillRect(0, gfx.height() - h, gfx.width(), h, TFT_BLACK);
    gfx.setTextColor(TFT_WHITE, TFT_BLACK);
    gfx.setTextDatum(textdatum_t::middle_center);
    gfx.setFont(&fonts::Font2);
    gfx.drawString("Asleep - press the AI button", gfx.width() / 2, gfx.height() - h + 13);
    gfx.drawString("to wake the board", gfx.width() / 2, gfx.height() - h + 31);
    gfx.display();
    sticky_display_sleep();
    sticky_power_sleep();
}

} // namespace

void board_loop()
{
    sticky_display_loop();
    switch (sticky_buttons_loop()) {
    case StickyButton::Clean: sticky_display_clean(); break;   // AI button: a full refresh
    case StickyButton::Sleep: sleep_now(); break;               // AI button held 2 s
    case StickyButton::None:  break;
    }
}

void (*const board_info)(char*, size_t) = [](char* out, size_t cap) {
    const int n = snprintf(out, cap, "Display: %s e-paper\n", sticky_display_controller());
    if (n > 0 && size_t(n) < cap) sticky_sensors_info(out + n, cap - n);
};

#else

// ---- Every other board: nothing extra --------------------------------------------
void board_begin() {}
void board_loop() {}
void board_idle() {}
void (*const board_info)(char*, size_t) = nullptr;

#endif
