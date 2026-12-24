#pragma once
// The pages Laws and Clan Privileges of the Clan Menu, as the game has them in memory: whether the page stands, how many
// entries its list has, and where the list is on the DS screen.
//
// With more than six entries the game adds a scroll bar, and the whole list is ten columns wider and begins five columns
// further left. So nothing on this page has a fixed place; everything is counted from the list's window.
// Read by viewer_clan_transition::State, drawn by draw_ledger() (dev_window_clan_ledger.hpp).
#include "dev_part_window.hpp"
#include "dev_picture_limits.hpp"

namespace viewer_law_list {
using Ram = viewer_parts::Ram;
using Rect = viewer_layout::Rect;

// The kinds of the two parts: the page itself, and a list as the Clan Menu's own.
constexpr uint32_t page_part_kind = 0x02135bf0u;
constexpr uint32_t list_part_kind = 0x020e21d8u;

// In the page's part.
constexpr uint32_t page_step = 0x80;
constexpr uint32_t entry_count = 0x85;
constexpr uint32_t page_stands = 1; // 0 while its windows open, 5 after B

constexpr int rows_in_view = 6;
constexpr int most_entries = 100;

// The bar beside the list, from the upper to the lower arrow.
constexpr int bar_columns = 12, bar_rows = 97;
inline bool is_bar_pixel(uint32_t pixel) {
    constexpr uint32_t arrow = 0xf7961c, thumb = 0xffae24, track = 0x552424;
    return pixel == arrow || pixel == thumb || pixel == track;
}

struct LawList {
    bool open = false;
    int entries = 0;
    Rect box{}; // of the list, on the DS screen

    bool has_bar() const { return entries > rows_in_view; }
};

// A window that lies on the DS screen and has room for the mark, some letters of a name and the bar. The page is drawn
// from this place, so a number that is still being written must not count as a list.
inline bool is_possible_list(const Rect& box) {
    constexpr int least_columns = 64;
    constexpr int least_rows = 16; // one entry
    const bool starts_on_screen = box.x >= 0 && box.y >= 0;
    const bool ends_on_screen = box.x + box.w <= picture_limits::ds_width && box.y + box.h <= picture_limits::ds_height;
    return starts_on_screen && ends_on_screen && box.w >= least_columns && box.h >= least_rows;
}

inline LawList read(const Ram& ram) {
    const viewer_parts::Part page = viewer_parts::find(ram, page_part_kind);
    if (!page.up || !ram.ok(page.object, entry_count + 1) || ram.u32(page.object + page_step) != page_stands) return {};

    const viewer_parts::PartWindow list = viewer_parts::window_of(ram, viewer_parts::find(ram, list_part_kind).object);
    const int entries = static_cast<int>(ram.u16(page.object + entry_count - 1) >> 8);
    if (!list.exists || !is_possible_list(list.place) || entries < 1 || entries > most_entries) return {};
    return {true, entries, list.place};
}

// Laws or Clan Privileges is there, but its windows are still growing or already closing.
inline bool is_opening_or_closing(const Ram& ram) {
    const viewer_parts::Part page = viewer_parts::find(ram, page_part_kind);
    return page.up && ram.ok(page.object, page_step + 4) && ram.u32(page.object + page_step) != page_stands;
}

} // namespace viewer_law_list
