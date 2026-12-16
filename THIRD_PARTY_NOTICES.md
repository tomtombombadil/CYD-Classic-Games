# Third-party components and sources

CYD Classic Games is MIT licensed. Everything it builds on is listed here with
its license. **Rule: only MIT, BSD, Apache-2.0, zlib or public-domain code may
be copied into this repository.** GPL projects can be studied for UX ideas but
no code from them may be copied. Game data (word lists, questions, levels)
needs a license that sits with MIT (public domain, CC0, or permissive with
attribution); share-alike data needs Tom's OK first.

The repository was seeded from Tom's own
[CYD-Sudoku](https://github.com/tomtombombadil/CYD-Sudoku) v1.0.0 (MIT): board
support, display/touch glue, tools and the Sudoku game.

## In the firmware

| Component | Use | License |
|---|---|---|
| [LovyanGFX](https://github.com/lovyan03/LovyanGFX) | Display, touch, backlight drivers | MIT and BSD-2-Clause |
| [LVGL](https://github.com/lvgl/lvgl) 9.x | UI widgets and rendering | MIT |
| Montserrat font (bundled with LVGL) | All on-screen text | SIL Open Font License 1.1 |
| [QR Code generator library](https://www.nayuki.io/page/qr-code-generator-library) by Project Nayuki, bundled with LVGL (`src/libs/qrcode/qrcodegen.c`) | Send Log QR code | MIT |
| [DejaVu Sans](https://dejavu-fonts.github.io/) chess Knight and Rook symbols (U+2656, 2658, 265C, 265E), converted with [lv_font_conv](https://github.com/lvgl/lv_font_conv) (MIT) to `src/games/chess/chess_font_*.c` (King, Queen, Bishop and Pawn are this project's own, drawn by `tools/make_chess_font.py`, MIT) | Chess pieces | Bitstream Vera license (permissive; DejaVu changes public domain) |
| [DejaVu Sans](https://dejavu-fonts.github.io/) suit symbols U+2660/2663/2665/2666 and DejaVu Sans Bold ranks (0-9, A, J, K, Q), converted with [lv_font_conv](https://github.com/lvgl/lv_font_conv) (MIT) to `src/games/common/cards/card_font_*.c` | Playing cards | Bitstream Vera license (permissive; DejaVu changes public domain) |
| [DejaVu Serif Bold](https://dejavu-fonts.github.io/) letter "B", converted with lv_font_conv to `src/games/common/cards/card_b_font_*.c` | The Bombadil card back | Bitstream Vera license (permissive; DejaVu changes public domain) |
| Seeed Studio's `seeed_epaper` component and its `app_debug_log.h`, from [OSHW-reTerminal-Sticky](https://github.com/Seeed-Projects/OSHW-reTerminal-Sticky) (`examples/esp-idf/components/`, commit `53b67d8`), copied unchanged to `lib/seeed_epaper/` | reTerminal Sticky e-paper panel (SSD1677 / SSD2677) | MIT (Copyright (c) 2026 Seeed Studio; `lib/seeed_epaper/LICENSE`) |
| [Arduino-ESP32](https://github.com/espressif/arduino-esp32) via [pioarduino](https://github.com/pioarduino/platform-espressif32) | Framework / core | LGPL-2.1 (core), Apache-2.0 (ESP-IDF) |

The Arduino core is LGPL-2.1. Because this project's full source is public,
anyone can rebuild the firmware against a modified core, which satisfies the
LGPL for the binaries published in Releases.

## Game data

| Data | Use | License |
|---|---|---|
| [ENABLE2K](https://github.com/dolph/dictionary) word list (five-letter words, `assets/words/enable_5.txt`) | CYD-dle: accepted guesses | Public domain |
| [ESDB / SCOWL](https://github.com/en-wl/wordlist) by Kevin Atkinson, size 35 five-letter words (`assets/words/scowl35_5.txt`) | CYD-dle: answers (common words) | Permissive; notice below and in `assets/words/SCOWL-Copyright.txt` |
| [Open Trivia DB](https://opentdb.com) verified questions (`assets/trivia/opentdb_raw.json`, fetched by `tools/fetch_trivia.py`; packed into `src/games/common/trivia_data.cpp` by `tools/make_trivia.py`) | The trivia games (Who Wants To Be A CYD?, Jeopar-CYD!, Hollywood CYDs, Trivial CYD) | [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/) - see below |

CYD-dle never uses the words in `assets/words/blocklist.txt` and never
picks those in `assets/words/answers_exclude.txt` as answers.

**Trivia questions.** The questions are from Open Trivia DB (opentdb.com),
licensed under Creative Commons Attribution-ShareAlike 4.0 International
(CC BY-SA 4.0). Changed: screened - the questions listed in
`assets/trivia/drop.txt` are left out (subjects inappropriate for young
players; Tom, 2026-10-06: drop only those and stale answers, keep hard or
specialised questions) - and edited: text turned into plain ASCII for the
screen fonts, a few questions with characters the fonts can't show left
out. The screened and edited data (`assets/trivia/`, `trivia_data.cpp`) is
shared under CC BY-SA 4.0 too. It is a separate collection inside the
firmware: the code, including the code that reads the bank
(`trivia_bank.*`, `inflate.*`), stays MIT.

> Copyright 2000-2026 by Kevin Atkinson
>
> Permission to use, copy, modify, distribute, and sell any part of the English
> Speller Database (ESDB, previously known as SCOWLv2), or word lists created
> from it, is hereby granted without fee, provided that the above copyright
> notice appears in all copies and that both the above copyright notice and
> this notice appear in supporting documentation. Kevin Atkinson makes no
> representations about the suitability of this database for any purpose. It
> is provided "as is" without express or implied warranty.

## Art

| Item | Use | License |
|---|---|---|
| Splash screens (`assets/splash/`) | Title images shown at boot | Tom's own art for this project, MIT with the rest |

## On the web flasher page (loaded from CDNs, not copied into the repo)

| Component | Use | License |
|---|---|---|
| [ESP Web Tools](https://github.com/esphome/esp-web-tools) | Browser flashing | Apache-2.0 |
| [Barlow / Barlow Condensed](https://fonts.google.com/specimen/Barlow) (Google Fonts) | Page typography | SIL Open Font License 1.1 |

## Reference material (no code copied)

- Seeed Studio's reTerminal Sticky examples (same repository as above, MIT):
  the pin map, power latch and deep-sleep steps, GT911 reset and touch
  mapping, sensor registers and SD-on-the-shared-bus setup were followed
  when writing `src/boards/reterminal_sticky.hpp` and `src/hal/sticky_*.cpp`.

| Source | What we took | License |
|---|---|---|
| [witnessmenow/ESP32-Cheap-Yellow-Display](https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display) | 2.8" pinouts, panel settings | MIT |
| lcdwiki.com datasheets for the ESP32-32E display boards | 3.2"/3.5"/4.0" pinouts | Documentation |
| [Freenove/Freenove_ESP32_S3_Display](https://github.com/Freenove/Freenove_ESP32_S3_Display) (sketches, TFT_eSPI setup, schematic) | Freenove FNK0104S pinout, panel settings | CC BY-NC-SA 3.0 (documentation; pin facts only) |
| Espressif's `es8311` codec driver (Apache-2.0, in Freenove's examples) | The ES8311 register values in `src/hal/speaker_es8311.cpp` (our own code) | Apache-2.0 |

## Sudoku code

The solver, generator and game rules in `src/games/sudoku/` were written for
CYD-Sudoku; no third-party Sudoku code was copied in. These were considered and remain
options for later:

| Source | Possible use | License | OK to copy code? |
|---|---|---|---|
| Simon Tatham's Portable Puzzle Collection — `solo.c` | Difficulty grading by human solving techniques | MIT | Yes |
| [t-dillon/tdoku](https://github.com/t-dillon/tdoku) | Faster solver | BSD-2-Clause | Yes (keep notice) |
| [grantm/sudoku-exchange-puzzle-bank](https://github.com/grantm/sudoku-exchange-puzzle-bank) | Pre-rated puzzle packs on LittleFS | Public domain (Unlicense-style) | Yes |
| [stephenostermiller/qqwing](https://github.com/stephenostermiller/qqwing) | — | GPL-2.0 | **No** — reference only |
| OpenSudoku, [LibreSudoku](https://github.com/kaajjo/LibreSudoku) (Android) | UX ideas only | GPL-3.0 | **No** — reference only |

When code is copied in, keep its original copyright header in the file and
move its row to the "In the firmware" table.
