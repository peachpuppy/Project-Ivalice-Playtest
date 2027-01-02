#pragma once
// Which page of an item list is up, read from the game's memory: the list, Item Info (R), or neither while the game
// changes from one to the other. The cards ask this and never guess it from the colours of a DS picture; colours are
// only for copying art and for how bright it is.
// One shape for the Item List, the Shop and the Fitting Room. Used by dev_item_list_on_screen.hpp.
#include "dev_unit_pages.hpp"

namespace viewer_item_pages {
using Ram = viewer_shop::Ram;

struct PartState {
    bool is_up = false;      // on the screen or on its way
    bool is_at_rest = false; // in its place
};

struct ItemPages {
    bool is_open = false; // the page belongs to this menu
    PartState list, info;
    bool has_jobs_table = false; // L was pressed: the table is up or on its way
    bool is_leaving = false;     // B: the whole page goes, not only one part of it
};

// Both are 1 from the press of L until the table has gone again.
constexpr uint32_t jobs_table_asked = 0x0213265cu;
constexpr uint32_t jobs_table_shown = 0x021326d0u;

inline bool has_jobs_table(const Ram& ram) {
    return ram.u32(jobs_table_asked) == 1 && ram.u32(jobs_table_shown) == 1;
}

inline ItemPages of_item_list(const Ram& ram) {
    namespace unit_pages = viewer_unit_pages;
    const auto parts = unit_pages::read_item_list(ram);
    const auto menu = unit_pages::items(ram, parts);
    ItemPages pages;
    if (!menu.open) {
        return pages;
    }
    pages.is_open = true;
    // The panel, its heading and the description come one after the other. The page can be copied when all three stand.
    pages.list.is_up = menu.list;
    pages.list.is_at_rest = parts.rests(unit_pages::item_list) && parts.rests(unit_pages::item_heading) &&
        parts.rests(unit_pages::item_text);
    pages.info.is_up = menu.info;
    pages.info.is_at_rest = parts.rests(unit_pages::item_info);
    pages.has_jobs_table = has_jobs_table(ram);
    pages.is_leaving = menu.leaving;
    return pages;
}

} // namespace viewer_item_pages
