#include "registry.h"

#include <cstring>

// The PC preview can point this at a longer test list (picker paging).
#ifndef CYD_GAMES_DEF
#define CYD_GAMES_DEF "games.def"
#endif

namespace games {

// Each game provides `const GameOps <id>_ops` and `const Help <id>_help`
// in its own folder.
#define GAME(id, title, cat, modes, blurb) extern const GameOps id##_ops; extern const Help id##_help;
#include CYD_GAMES_DEF
#undef GAME

namespace {

const GameInfo kGames[] = {
#define GAME(id, title, cat, modes, blurb) {#id, title, Category::cat, static_cast<uint8_t>(modes), blurb, &id##_ops, &id##_help},
#include CYD_GAMES_DEF
#undef GAME
};

constexpr int kCount = sizeof kGames / sizeof kGames[0];

// The Sticky's names (sticky_names.def), looked up while compiling, so the
// second table lives in flash like the first (static RAM is tight on CYDs)
struct Rename { const char* id; const char* title; const char* blurb; };
constexpr Rename kSticky[] = {
#define STICKY(id, title, blurb) {#id, title, blurb},
#include "sticky_names.def"
#undef STICKY
};

constexpr bool same(const char* a, const char* b)
{
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}
constexpr const char* sticky_title(const char* id, const char* title)
{
    for (const Rename& r : kSticky) if (same(r.id, id)) return r.title;
    return title;
}
constexpr const char* sticky_blurb(const char* id, const char* blurb)
{
    for (const Rename& r : kSticky) if (same(r.id, id) && r.blurb) return r.blurb;
    return blurb;
}

const GameInfo kGamesSticky[] = {
#define GAME(id, title, cat, modes, blurb) {#id, sticky_title(#id, title), Category::cat, static_cast<uint8_t>(modes), sticky_blurb(#id, blurb), &id##_ops, &id##_help},
#include CYD_GAMES_DEF
#undef GAME
};

bool g_sticky = false;

} // namespace

const char* category_title(Category c)
{
    switch (c) {
        case Category::Puzzles:  return "Puzzle Games";
        case Category::Strategy: return "Strategy Games";
        case Category::Cards:    return "Card Games";
        case Category::Word:     return "Word Games";
        case Category::Dice:     return "Dice Games";
        case Category::Shows:    return "Game Shows";
    }
    return "";
}

const char* category_short(Category c)
{
    switch (c) {
        case Category::Puzzles:  return "Puzzles";
        case Category::Strategy: return "Strategy";
        case Category::Cards:    return "Cards";
        case Category::Word:     return "Word";
        case Category::Dice:     return "Dice";
        case Category::Shows:    return "Game Shows";
    }
    return "";
}

int             count()          { return kCount; }
const GameInfo& get(int index)   { return g_sticky ? kGamesSticky[index] : kGames[index]; }

int find(const char* id)
{
    if (!id || !*id) return -1;
    for (int i = 0; i < kCount; ++i)
        if (strcmp(kGames[i].id, id) == 0) return i;
    return -1;
}

void set_sticky_names(bool on) { g_sticky = on; }

bool sticky_names() { return g_sticky; }

const char* title_of(const char* id)
{
    const int i = find(id);
    return i >= 0 ? get(i).title : id;
}

} // namespace games
