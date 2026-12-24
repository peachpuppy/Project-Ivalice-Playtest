#pragma once
// The bar beside a list that is longer than its box: an arrow up, a track with a thumb, an arrow down.
// Our lists are lower than the DS's, so their bars are shorter. The rows for that are left out of the track only, and
// both arrows are copied whole. Used by the list of Change Equipment (dev_party_equipment_cards.hpp), the Item List
// (dev_item_cards.hpp), the Quest List (dev_window_clan_quests.hpp), the Pub's list of quests (dev_pub_noticeboard.hpp),
// Set Abilities (dev_ability_cards.hpp) and the choices for a reaction or passive ability (dev_ability_pages.hpp). In the
// narrow list of the Shop and beside the table of jobs (dev_list_with_jobs.hpp) it is smaller.
#include "dev_window_shop.hpp"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace viewer_scroll_bar {
using viewer_layout::Rect;

constexpr int canvas_width = 384;

constexpr uint32_t arrow_colour = 0xf7961c;
constexpr int arrow_columns = 12, arrow_rows = 7;

// The column the bar begins on. In Spanish it stands one column further left than in English and French.
// `wide_row` is a row on which the upper arrow has all its columns, `near_x` the bar's column in English.
inline int left_column(const uint32_t* lower_screen, int wide_row, int near_x) {
    constexpr int brightened_again = 12; // a page the game had dimmed does not get its exact colours back
    for (int x = near_x - 3; x <= near_x + 3; ++x) {
        if (viewer_shop::close_to(viewer_shop::px(lower_screen, x, wide_row), arrow_colour, brightened_again)) {
            return x;
        }
    }
    return near_x;
}

// The arrows have one colour everywhere, the thumb and the track have two.
struct Colours {
    uint32_t thumb, track;

    // The arrows, the thumb and the track, not the list's ground around them.
    constexpr bool has(uint32_t pixel) const {
        return pixel == arrow_colour || pixel == thumb || pixel == track;
    }
};
constexpr Colours blue{0x00ffff, 0x143c55};  // the unit pages
constexpr Colours brown{0xffae24, 0x552424}; // the Clan Menu and the Pub

inline bool is_bar_pixel(uint32_t pixel) {
    return blue.has(pixel);
}

// Which row of the DS's bar stands on row `row` of our bar. `end_rows` are the rows for each arrow with the free row
// between it and the track. With fewer than the DS has, an arrow is smaller: it keeps its tip and loses rows at its base.
inline int source_row(int row, int ds_rows, int our_rows, int end_rows = arrow_rows + 1) {
    constexpr int free_row = arrow_rows;
    const int rows_from_end = our_rows - 1 - row;
    if (row < end_rows) {
        return row == end_rows - 1 ? free_row : row;
    }
    if (rows_from_end < end_rows) {
        return ds_rows - 1 - (rows_from_end == end_rows - 1 ? free_row : rows_from_end);
    }
    constexpr int ds_end_rows = arrow_rows + 1;
    return ds_end_rows + (row - end_rows) * (ds_rows - 2 * ds_end_rows) / (our_rows - 2 * end_rows);
}

// The game draws a bar only beside a list that is longer than its box. `ds_bar` is the bar's whole place on the DS screen,
// `pixel_at(x, y)` reads that screen.
template <class PixelAt>
inline bool has_bar(PixelAt pixel_at, Rect ds_bar) {
    const int widest_row = ds_bar.y + arrow_rows - 1;
    return pixel_at(ds_bar.x, widest_row) == arrow_colour;
}

// Copies the game's bar to column `x` and the `our_rows` rows from `y` on. What lies outside of our picture is left out.
template <class PixelAt>
inline void draw(PixelAt pixel_at, Rect ds_bar, std::vector<uint32_t>& canvas, int x, int y, int our_rows, Colours colours) {
    const int canvas_height = static_cast<int>(canvas.size()) / canvas_width;
    for (int row = std::max(0, -y); row < std::min(our_rows, canvas_height - y); ++row) {
        const int ds_y = ds_bar.y + source_row(row, ds_bar.h, our_rows);
        for (int column = std::max(0, -x); column < std::min(ds_bar.w, canvas_width - x); ++column) {
            const uint32_t pixel = pixel_at(ds_bar.x + column, ds_y);
            if (colours.has(pixel)) {
                canvas[static_cast<size_t>((y + row) * canvas_width + x + column)] = pixel;
            }
        }
    }
}

} // namespace viewer_scroll_bar
