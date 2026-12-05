// Pyramid solitaire: registry entry, save file and screen. Rules in
// pyramid_core.*; cards and the win show in common/cards.*.
//
// Screen: top bar (clock, cards left and pass, ☰); the table: the pyramid,
// then the stock and the waste (bigger cards); Undo | Hint. Tap an
// uncovered card to pick it (amber), then its partner that makes 13; a
// King goes as soon as you tap it. Tap the stock to turn a card.
// The stock sits on the stylus hand's side, the waste inside it (Settings ->
// Right Hand / Left Hand).
//
// Sounds: none while playing (card games are quiet) except a soft "aww"
// (Error) for a pair that doesn't make 13; Fanfare when won.
#include <cstdio>
#include <new>
#include "games/common/cards.h"
#include "games/common/game_kit.h"
#include "games/common/puzzle_stats.h"
#include "games/registry.h"
#include "pyramid_core.h"
#include "ui/shell.h"
#include "ui/sound.h"
#include "ui/theme.h"
#include "ui/widgets.h"

namespace {

using namespace pyramid;
using namespace ui;

constexpr const char* kId = "pyramid";
const char* const kLevels[3] = {"Pyramid", "", ""};

struct State {
    Game     g;
    uint8_t  recorded = 0;
    uint32_t seconds = 0;
};
State* S = nullptr;
constexpr size_t kSaveBytes = Game::kSaveBytes + 5;

kit::TopBar bar;
kit::Clock  clock_;
lv_obj_t*   table = nullptr;
lv_obj_t*   undo_k = nullptr;
lv_obj_t*   hint_k = nullptr;
lv_obj_t*   again_k = nullptr;
int cw = 0, ch = 0, gap = 0, step = 0, top_y = 0;
int bw = 0, bh = 0, stock_x = 0, waste_x = 0, low_y = 0;
int sel = -1, hint_a = -1, hint_b = -1;
uint32_t last_save_ms = 0;

void build();
void open_menu();

// ---- Save ----------------------------------------------------------------------------------
void save()
{
    if (!S || !shell().save_game) return;
    uint8_t* buf = new (std::nothrow) uint8_t[kSaveBytes];
    if (!buf) return;
    const size_t n = S->g.serialize(buf, kSaveBytes);
    buf[n] = S->recorded;
    for (int k = 0; k < 4; ++k) buf[n + 1 + k] = uint8_t(S->seconds >> (8 * k));
    shell().save_game(kId, buf, kSaveBytes);
    delete[] buf;
}

bool load(State& st)
{
    uint8_t* buf = new (std::nothrow) uint8_t[kSaveBytes];
    if (!buf) return false;
    const size_t n = shell().load_game ? shell().load_game(kId, buf, kSaveBytes) : 0;
    const bool ok = n == kSaveBytes && st.g.deserialize(buf, n);
    if (ok) {
        st.recorded = buf[Game::kSaveBytes];
        st.seconds = 0;
        for (int k = 0; k < 4; ++k) st.seconds |= uint32_t(buf[Game::kSaveBytes + 1 + k]) << (8 * k);
    }
    delete[] buf;
    return ok;
}

// ---- Geometry ---------------------------------------------------------------------------------
void card_xy(int i, int* x, int* y)
{
    const int r = row_of(i), k = i - r * (r + 1) / 2;
    const int row_w = (r + 1) * cw + r * gap;
    const int tw = lv_display_get_horizontal_resolution(nullptr);
    *x = (tw - row_w) / 2 + k * (cw + gap);
    *y = top_y + r * step;
}

bool marked(int slot) { return slot == sel || slot == hint_a || slot == hint_b; }

void draw_cb(lv_event_t* e)
{
    if (!S) return;
    const Game& g = S->g;
    lv_area_t a;
    lv_obj_get_coords(table, &a);
    lv_layer_t* layer = lv_event_get_layer(e);
    kit::fill_rect(layer, a.x1, a.y1, a.x2, a.y2, cards::felt(), 0);
    for (int i = 0; i < kPyr; ++i) {
        if (!g.present(i)) continue;
        int x, y;
        card_xy(i, &x, &y);
        cards::draw_face(layer, a.x1 + x, a.y1 + y, cw, ch, g.pyr[i], marked(i));
    }
    // covered cards are dimmed a little? No: their index stays readable, and
    // only uncovered ones respond. Stock (count under it) and waste:
    if (g.stock_n) cards::draw_back(layer, a.x1 + stock_x, a.y1 + low_y, bw, bh);
    else {
        cards::draw_slot(layer, a.x1 + stock_x, a.y1 + low_y, bw, bh);
        if (g.can_draw()) kit::text(layer, LV_SYMBOL_REFRESH, &lv_font_montserrat_20, pal().stone_light,
                                    a.x1 + stock_x, a.y1 + low_y, bw, bh);
    }
    if (hint_a == -2) kit::fill_rect(layer, a.x1 + stock_x, a.y1 + low_y + bh - 4, a.x1 + stock_x + bw - 1, a.y1 + low_y + bh - 1, pal().target, 2);
    char n[24];
    snprintf(n, sizeof n, "%d  (pass %d of %d)", g.stock_n, g.passes, kPasses);
    kit::text(layer, n, &lv_font_montserrat_14, pal().stone_light, a.x1, a.y1 + low_y + bh + 2, lv_area_get_width(&a), 18);
    if (g.waste_n) cards::draw_face(layer, a.x1 + waste_x, a.y1 + low_y, bw, bh, g.waste[g.waste_n - 1], marked(kWasteSlot));
    else           cards::draw_slot(layer, a.x1 + waste_x, a.y1 + low_y, bw, bh);
}

// Topmost uncovered card under a point (rows below cover rows above)
int slot_at(int x, int y)
{
    if (y >= low_y && x >= waste_x && x < waste_x + bw && y < low_y + bh) return kWasteSlot;
    if (y >= low_y && x >= stock_x && x < stock_x + bw && y < low_y + bh) return -2;
    for (int i = kPyr - 1; i >= 0; --i) {
        if (!S->g.present(i)) continue;
        int cx, cy;
        card_xy(i, &cx, &cy);
        if (x >= cx && x < cx + cw && y >= cy && y < cy + ch) return i;
    }
    return -1;
}

// ---- Flow -----------------------------------------------------------------------------------------
bool over() { return S->g.won() || S->g.stuck(); }

// Clock ticks only change the top bar: the board isn't redrawn for them
// (a full card table redraw every second slowed taps down - Tom).
bool ticking = false;

void update_status()
{
    if (!bar.center || !S) return;
    const Game& g = S->g;
    char t[16], s[40];
    twoplayer::format_time(t, sizeof t, S->seconds);
    lv_label_set_text(bar.left, t);
    if (g.won())            snprintf(s, sizeof s, "Pyramid cleared!");
    else if (g.stuck())     snprintf(s, sizeof s, "No moves: %d left", kPyr - g.removed());
    else if (clock_.paused) snprintf(s, sizeof s, "Paused");
    else                    snprintf(s, sizeof s, "Cards left %d", kPyr - g.removed());
    kit::top_bar_status(bar, s);
    lv_obj_set_hidden(again_k, !over());
    lv_obj_set_hidden(undo_k, g.won());
    lv_obj_set_hidden(hint_k, over());
    set_dim(undo_k, g.log_n == 0);
    const Metrics& m = metrics();
    const int pad = m.large ? 8 : 4, kgap = m.large ? 8 : 6, half = (m.w - 2 * pad - kgap) / 2;
    lv_obj_set_width(again_k, g.won() ? m.w - 2 * pad : half);
    lv_obj_set_x(again_k, g.won() ? pad : m.w - pad - half);
    if (!ticking) lv_obj_invalidate(table);
}

void record(bool won)
{
    puzzle::Record r;
    r.level = 0;
    r.solved = won;
    r.lost = !won;
    r.moves = S->g.moves;
    r.par = uint16_t(kPyr - S->g.removed());
    r.seconds = S->seconds;
    kit::record_solo(kId, r, kLevels);
}

void clear_marks() { sel = hint_a = hint_b = -1; }

void deal(bool same)
{
    cards::celebrate_stop();
    kit::flash_stop();
    if (!S->recorded && S->g.moves > 0) record(false);
    const uint32_t seed = same ? S->g.seed : (shell().random_seed ? shell().random_seed() : lv_tick_get());
    S->g.deal(seed);
    S->recorded = 0;
    S->seconds = 0;
    clear_marks();
    save();
    build();
}

void show_done() { update_status(); }

void after_change()
{
    clear_marks();
    Game& g = S->g;
    if (g.won() && !S->recorded) {
        S->recorded = 1;
        record(true);
        sound(Sound::Fanfare);
        save();
        update_status();
        // the show: the cards still on the stock and waste, then the pyramid's
        // from their places, top first
        lv_area_t a;
        lv_obj_get_coords(table, &a);
        cards::Launch list[52];
        int n = 0;
        for (int i = 0; i < kPyr; ++i) {
            int x, y;
            card_xy(i, &x, &y);
            list[n++] = cards::Launch{int16_t(a.x1 + x), int16_t(a.y1 + y), g.pyr[i], 0xFE};
        }
        cards::celebrate(list, n, cw, ch, show_done);
        return;
    }
    save();
    update_status();
}

void table_cb(lv_event_t*)
{
    if (!S || overlay_open() || S->g.won()) return;
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    lv_area_t a;
    lv_obj_get_coords(table, &a);
    Game& g = S->g;
    const int s = slot_at(p.x - a.x1, p.y - a.y1);
    hint_a = hint_b = -1;
    if (s == -2) {
        sel = -1;
        if (g.draw()) after_change();
        else sound(Sound::Error);
        return;
    }
    if (s < 0 || !g.free(s)) { sel = -1; update_status(); return; }
    if (g.can_pair(s, -1)) { g.pair(s, -1);after_change(); return; }   // a King
    if (sel >= 0 && sel != s) {
        if (g.pair(sel, s)) { after_change(); return; }
        sound(Sound::Error);                               // they don't make 13
        sel = s;
        update_status();
        return;
    }
    sel = sel == s ? -1 : s;
    update_status();
}

void undo_cb(lv_event_t*)
{
    if (!S || S->g.won() || !S->g.undo()) return;
    clear_marks();

    save();
    update_status();
}

void hint_cb(lv_event_t*)
{
    if (!S) return;
    sel = -1;
    if (!S->g.hint(&hint_a, &hint_b)) { hint_a = hint_b = -1;}
    update_status();
}

void again_cb(lv_event_t*) { deal(false); }

void build()
{
    kit::screen_begin();
    bar = kit::top_bar([](lv_event_t*) { open_menu(); });
    const Metrics& m = metrics();
    lv_obj_t* scr = lv_screen_active();
    const int pad = m.large ? 8 : 4, kh = menu_btn_h(), kgap = m.large ? 8 : 6;
    const int ky = m.h - pad - kh, half = (m.w - 2 * pad - kgap) / 2;
    table = lv_obj_create(scr);
    lv_obj_remove_style_all(table);
    lv_obj_set_size(table, m.w, ky - kgap / 2 - bar.h);
    lv_obj_set_pos(table, 0, bar.h);
    lv_obj_set_clickable(table, true);
    lv_obj_add_event_cb(table, draw_cb, LV_EVENT_DRAW_MAIN, nullptr);
    lv_obj_add_event_cb(table, table_cb, LV_EVENT_PRESSED, nullptr);
    undo_k = make_key(scr, half, kh, undo_cb, 0);
    key_label(undo_k, "Undo", menu_font());
    lv_obj_set_pos(undo_k, pad, ky);
    hint_k = make_key(scr, half, kh, hint_cb, 0);
    key_label(hint_k, "Hint", menu_font());
    lv_obj_set_pos(hint_k, m.w - pad - half, ky);
    again_k = make_key(scr, half, kh, again_cb, 0);
    lv_obj_add_state(again_k, LV_STATE_CHECKED);
    key_label(again_k, "Play Again", menu_font());
    lv_obj_set_pos(again_k, m.w - pad - half, ky);

    gap = m.large ? 3 : 2;
    cw = (m.w - 2 * pad - 6 * gap) / 7;
    ch = cw * 7 / 5;
    step = cards::index_h(cw, ch) + (m.large ? 10 : 6);   // each row shows its cards' index
    top_y = m.large ? 8 : 5;
    const int table_h = ky - kgap / 2 - bar.h;
    low_y = top_y + 6 * step + ch + (m.large ? 16 : 10);
    bh = table_h - low_y - (m.large ? 26 : 20);
    bw = bh * 5 / 7;
    if (bw > cw * 2) { bw = cw * 2; bh = bw * 7 / 5; }
    // The stock on the stylus hand's side, the waste inside it (Settings)
    const int off = m.large ? 24 : 14;
    const bool rh = right_handed();
    stock_x = rh ? m.w / 2 + off : m.w / 2 - bw - off;
    waste_x = rh ? m.w / 2 - bw - off : m.w / 2 + off;
    clock_ = kit::Clock{};
    update_status();
}

// ---- Menu -------------------------------------------------------------------------------------
void menu_pick(int id)
{
    if (id == kit::kLevel0) deal(false);
    else if (id == kit::kRestart) deal(true);
    else if (id == kit::kOptions) cards::back_screen(open_menu);
}
void menu_stats() { kit::stats_solo(kId, kLevels, open_menu, true, 1); }
void menu_back()  { clear_marks(); update_status(); }

void open_menu()
{
    kit::MenuHandlers h{menu_pick, menu_stats, menu_back, open_menu};
    kit::menu_solo("Pyramid", nullptr, h, true, "Card Back");
}

// ---- Registry entry --------------------------------------------------------------------------
void open()
{
    S = new (std::nothrow) State();
    if (!S) { app_go_home(); return; }
    if (!load(*S)) { *S = State{}; S->g.deal(shell().random_seed ? shell().random_seed() : lv_tick_get()); }
    clear_marks();
    build();
}

void close()
{
    if (!S) return;
    cards::celebrate_stop();
    kit::flash_stop();
    save();
    bar = kit::TopBar{};
    table = undo_k = hint_k = again_k = nullptr;
    delete S;
    S = nullptr;
}

void tick(uint32_t now)
{
    if (!S) return;
    if (clock_.tick(now, !over() && S->g.moves > 0, S->seconds) && !cards::celebrating()) { ticking = true; update_status(); ticking = false; }
    if (kit::save_due(now, last_save_ms, S->seconds) && !cards::celebrating()) { last_save_ms = now; save(); }
}

void restyle() { if (S) { cards::celebrate_stop(); build(); } }

bool summary(char* buf, size_t cap)
{
    State* tmp = nullptr;
    const State* st = S;
    if (!st) {
        tmp = new (std::nothrow) State();
        if (!tmp || !load(*tmp)) { delete tmp; return false; }
        st = tmp;
    }
    if (st->g.won()) snprintf(buf, cap, "Cleared");
    else             snprintf(buf, cap, "%d cards left, pass %d of %d", kPyr - st->g.removed(), st->g.passes, kPasses);
    delete tmp;
    return true;
}

void save_now() { save(); }

// Exit Game: ends the deal in play like New Game (an unfinished deal counts as Lost)
void quit()
{
    if (!S) return;
    deal(false);
    save();
}

// Icon: a little pyramid of three cards
void icon_draw_cb(lv_event_t* e)
{
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    lv_layer_t* layer = lv_event_get_layer(e);
    const int size = lv_area_get_width(&a), w = size * 48 / 100, h = size * 62 / 100;
    cards::draw_face(layer, a.x1 + (size - w) / 2, a.y1, w, h, cards::make(6, cards::Spades));
    cards::draw_face(layer, a.x1, a.y1 + size - h, w, h, cards::make(7, cards::Hearts));
    cards::draw_face(layer, a.x1 + size - w, a.y1 + size - h, w, h, cards::make(13, cards::Clubs));
}

void icon(lv_obj_t* parent, int size)
{
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, size, size);
    lv_obj_center(o);
    lv_obj_set_clickable(o, false);
    lv_obj_add_event_cb(o, icon_draw_cb, LV_EVENT_DRAW_MAIN, nullptr);
}

} // namespace

namespace games {
extern const GameOps pyramid_ops;
const GameOps pyramid_ops = {open, close, save_now, tick, restyle, summary, icon, quit};
} // namespace games
