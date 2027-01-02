#pragma once
// Copies of the game's lower screen that the Item List keeps while the game covers or moves its own page. All of them
// have their parts on the places of English. Called by dev_item_cards.hpp.
#include "dev_item_list_screen.hpp"

#include <algorithm>

namespace viewer_item_cards {

constexpr uint32_t empty_bar = 0x385d6d; // the ground of the bar with the categories

inline Canvas undimmed_picture(Screen lower) {
    Canvas picture(ds_pixels);
    std::transform(lower, lower + ds_pixels, picture.begin(), undimmed);
    return picture;
}

inline void clear_description(Canvas& picture) {
    std::fill(picture.begin() + description_top * ds_width, picture.begin() + buttons_top * ds_width, 0);
}

// The rows of the list, with their accents and tails.
inline void copy_list_row(Screen from, int from_y, Canvas& to, int to_y) {
    constexpr int accent_rows = 2, rows = 18;
    std::copy_n(from + (from_y - accent_rows) * ds_width, rows * ds_width,
                to.begin() + (to_y - accent_rows) * ds_width);
}

// The rows of a list that still has to come up by rows_below. Each is taken once nothing covers it.
inline Canvas copy_rows_coming_up(Screen lower, int rows_below) {
    Canvas picture(ds_pixels, 0);
    for (int row = 0; row < list_rows; ++row) {
        const int from_y = ds_row_y(row) + rows_below;
        if (is_row_uncovered(lower, from_y)) {
            copy_list_row(lower, from_y, picture, ds_row_y(row));
        }
    }
    return picture;
}

// No arrow, letter or icon of the bar uses the first row of the screen (viewer_kind_bar::KindBar::is_part). So nothing is
// missing one row above its place, where the bar still is for two pictures.
inline bool is_bar_whole(int rim_y) { return rim_y >= bar_rest_y - 1; }

// The bar with the categories as it stands at rest, from a picture where its lower rim is on rim_y.
inline Canvas copy_bar(Screen lower, int rim_y) {
    Canvas bar((bar_rest_y + 1) * ds_width, empty_bar);
    const bool is_dimmed = pixel_at(lower, 24, rim_y) == dimmed_bar_outline;
    const auto to = bar.begin() + (bar_rest_y - rim_y) * ds_width;
    const int pixels = (rim_y + 1) * ds_width;
    if (is_dimmed) {
        std::transform(lower, lower + pixels, to, undimmed);
    } else {
        std::copy_n(lower, pixels, to);
    }
    return bar;
}

// Under the box, its rim and its shadow only: beside it the arrows move, and there they are whole on the screen.
inline void restore_bar_under_box(Canvas& picture, const Rect& box, const Canvas& bar) {
    const int left = std::clamp(box.x - 3, 0, ds_width);
    const int right = std::clamp(box.x + box.w + 4, 0, ds_width);
    for (int y = std::max(0, box.y - 2); y <= bar_rest_y; ++y) {
        const auto row = picture.begin() + y * ds_width;
        if (bar.empty()) {
            std::fill(row + left, row + right, empty_bar);
        } else {
            std::copy(bar.begin() + y * ds_width + left, bar.begin() + y * ds_width + right, row + left);
        }
    }
}

// The list under the first hint, without the dimming and without the box. A hint of two lines covers the first rows:
// they come from rows_on_way_in.
inline Canvas copy_list_under_hint(Screen lower, const Rect& box, const Canvas& bar, const Canvas& rows_on_way_in) {
    Canvas picture = undimmed_picture(lower);
    const int rows_taller = std::max(0, find_panel_growth(lower, true));
    move_to_english_places(picture, rows_taller);
    restore_bar_under_box(picture, box, bar);
    if (!is_description_in_place(lower, rows_taller, dimmed_bar_outline)) {
        clear_description(picture); // it is still sliding in
    }
    const int box_end = box.y + box.h + 2;
    for (int row = 0; row < list_rows && !rows_on_way_in.empty(); ++row) {
        const int row_y = ds_row_y(row);
        if (row_y < box_end && is_row_uncovered(rows_on_way_in.data(), row_y)) {
            copy_list_row(rows_on_way_in.data(), row_y, picture, row_y);
        }
    }
    return picture;
}

} // namespace viewer_item_cards
