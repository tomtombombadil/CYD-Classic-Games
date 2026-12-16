// The app shell: the platform services every game uses (saves, stats,
// panel and touch functions), the boot screen (game picker), the shared
// Settings screen, and switching between games.
//
// Hardware actions come in through `Shell` function pointers set by
// main.cpp, so all of this also builds in the PC preview (tools/preview).
#pragma once

#include <cstddef>
#include <cstdint>
#include "theme.h"

namespace ui {

struct Tone {
    uint16_t hz;                               // 0 = rest
    uint16_t ms;
};

struct Shell {
    uint32_t (*random_seed)();                 // fresh seed (new puzzle, AI)

    // Per-game save file. load returns the byte count read, 0 = no save.
    size_t (*load_game)(const char* id, uint8_t* buf, size_t cap);
    void   (*save_game)(const char* id, const uint8_t* buf, size_t len);
    void   (*save_settings)(const UiSettings&);
    void   (*save_themes)(const CustomThemes&);

    // Sound (nullptr = no speaker). Replaces whatever is playing.
    void (*play_tones)(const Tone* tones, int n);

    void (*toggle_invert)();                   // panel color fixes
    void (*toggle_swap_rb)();                  // nullptr = no colors to swap (e-paper)
    void (*flash_invert)(bool on);             // win flash: invert panel briefly
    void (*set_brightness)(uint8_t level);     // backlight (nullptr = none, e.g. e-paper)
    void (*set_flip)(bool flipped);            // turn the screen 180 degrees (nullptr = can't)
    void (*recalibrate_touch)();               // may not return (device restarts)
    // Unfiltered touch reading for the touch test (nullptr = not available)
    bool (*raw_touch)(int16_t* x, int16_t* y);

    // Per-game play history, CSV (nullptr = no stats). The store numbers the
    // lines: `body` is a record without its "seq," prefix, ending in "\n";
    // stats_read hands over whole lines ("seq,body"), header included.
    bool (*stats_append)(const char* id, const char* header, const char* body);
    bool (*stats_read)(const char* id, void (*line)(const char* text, void* ctx), void* ctx);
    bool (*stats_delete_last)(const char* id);
    bool (*stats_clear)(const char* id);
    const char* (*stats_location)();           // "SD card" / "board memory"

    // Device log (nullptr = none). log: one line; to_file = false only
    // prints it and marks it as the last step a crash report names.
    // log_copy_sd is nullptr on boards without a usable SD slot.
    void (*log)(const char* text, bool to_file);
    bool (*log_read)(void (*line)(const char* text, void* ctx), void* ctx);
    void (*log_clear)();
    bool (*log_copy_sd)();
    void (*memory)(uint32_t* free_bytes, uint32_t* largest_block);

    // Wireless play, CYD to CYD (nullptr = no radio): ESP-NOW broadcasts on
    // one channel (src/hal/radio.*, protocol in src/net/wireless.*). The
    // radio is off except in Play Nearby and wireless games.
    bool   (*radio_on)();                      // false = couldn't start (memory)
    void   (*radio_off)();
    bool   (*radio_send)(const uint8_t* data, size_t len);
    // 0 = nothing came; rssi (may be nullptr) = its signal strength, dBm
    size_t (*radio_recv)(uint8_t mac[6], uint8_t* buf, size_t cap, int8_t* rssi);
    void   (*radio_mac)(uint8_t mac[6]);
    // Battery: doze = asleep but for short wake windows (nullptr = always awake)
    void   (*radio_doze)(bool doze);
    uint32_t (*radio_start_ms)();              // how long turning the radio on took (log)
    // Since boot: sent, failed to send (+ last error), received, dropped (log)
    void   (*radio_counts)(uint32_t* sent, uint32_t* failed, uint32_t* received, uint32_t* dropped, int* error);

    const char* firmware_version;              // "v1.2.3" (VERSION file)
    const char* firmware_build;                // git commit of the build, may be empty
    const char* board_name;
    // Extra lines for About: battery, sensors... (nullptr = the board has none)
    void (*board_info)(char* out, size_t cap);
    // A slow black-and-white screen (e-paper): the Light and Dark themes
    // become four greys, animations jump to their end, clocks show whole
    // minutes, no win flash. See epaper() below.
    bool epaper;
    // The Seeed reTerminal Sticky's game names (games::set_sticky_names):
    // "Sticky" where other boards say "CYD" (Tom, 2026-12-16).
    bool sticky_names;
};

// Device log lines (printf style). log_event goes to the log file; log_step is for
// frequent events: serial only, and kept as the "last step" for a crash.
void log_event(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void log_step(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

// Start the app: applies theme and brightness and shows the game picker.
void app_begin(const Shell& shell, const UiSettings& settings, const CustomThemes& themes);
// Call often from loop(): runs the open game's clock, autosave, tasks.
void app_tick(uint32_t now_ms);

const Shell& shell();
// The board has an e-paper screen (Shell::epaper): games skip what only
// works on a fast screen - moving shows, per-second clocks, the win flash.
inline bool  epaper();
UiSettings&  settings();
void         save_settings();
// Layouts put what's tapped most on the stylus hand's side (Settings)
inline bool  right_handed() { return !settings().left_handed; }

// Switching (deferred to the next LVGL cycle, so these are safe to call
// from a click handler of an object they delete).
void app_open_game(int index);                 // registry index
void app_go_home();                            // close the open game -> picker (it stays as Continue)
void app_exit_game();                          // Exit Game: end the open game (GameOps::quit), close it,
                                               // and clear the picker's Continue card
void app_forget_last_game();                   // clear the Continue card
int  app_current_game();                       // registry index, -1 = picker

void app_save_current();                       // save the open game now
void app_theme_changed();                      // rebuild whatever is on screen
// Switch theme everywhere: palette, styles, the screen underneath. Saves.
void app_set_theme(Theme t);

// Settings (shared). `back` runs on its Back button.
void settings_open(void (*back)());
void settings_open_touch_test();               // from Diagnostics
void diagnostics_open();                       // from Settings
void device_log_open(int page = -1);           // from Diagnostics; -1 = newest page
void send_log_open();                          // from Diagnostics: the log as a QR code
void settings_reopen();                        // Settings again, same Back
void settings_open_display();                  // Settings > Display (Themes come back here)
void settings_open_touch();                    // Settings > Touch
// Theme screens (src/ui/theme_screen.cpp), reached from Settings
void theme_open();
void theme_open_editor(int slot);
void theme_open_palette(int slot, Role role);

// ---- PC preview: stage screenshots without the deferred switch -------------
void app_open_game_now(int index);
void app_go_home_now();
void picker_open_menu();                       // = Settings (the header's gear)
// The open game's say on the header's back arrow: true = it handled it
// (a wireless game going forfeits); else the game is left. nullptr = none.
void set_game_back_hook(bool (*hook)());
void picker_open_category(int category);      // -1 = the category list
void picker_next_page();

inline bool epaper() { return shell().epaper; }

} // namespace ui
