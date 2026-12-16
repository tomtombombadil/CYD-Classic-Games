# seeed_epaper (vendored)

Seeed Studio's own e-paper driver for the reTerminal Sticky, copied without
changes from
[Seeed-Projects/OSHW-reTerminal-Sticky](https://github.com/Seeed-Projects/OSHW-reTerminal-Sticky)
at commit `53b67d8` (2026-11-25):

- `src/epaper_panel.*`, `src/epaper_panel_priv.h`, `src/driver/*.c` from
  `examples/esp-idf/components/seeed_epaper/`
- `src/app_debug_log.h` from `examples/esp-idf/components/debug_logging/include/`
  (its debug logging is off unless `CONFIG_APP_DEBUG_EPAPER_TOUCH_LOG_ENABLED`)

MIT license, Copyright (c) 2026 Seeed Studio - see `LICENSE`. It is plain
ESP-IDF C, which Arduino-ESP32 3.x builds as it is. Used only by the Sticky
build (`src/hal/sticky_display.cpp`); to update, copy the same files again.
