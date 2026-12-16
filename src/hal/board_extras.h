// What a board has beyond a screen, touch and a speaker: power latches,
// buttons, sensors. main.cpp calls these on every board; most boards have
// nothing here (src/hal/board_extras.cpp).
#pragma once

#include <cstddef>

// First thing in setup(), before the screen (a board that must latch its
// own power does it here).
void board_begin();

// From loop(), once the app is up: buttons, panel refreshes.
void board_loop();

// While the splash waits for its tap (the app isn't up yet): only what the
// screen needs to show the splash.
void board_idle();

// Extra lines for Settings > About (battery, sensors...). nullptr = none.
extern void (*const board_info)(char* out, size_t cap);
