#pragma once
// The B button of the Save and Load pages.
#include <algorithm>
#include <cstdint>

#include "dev_slot_page_state.hpp"
#include "dev_window_clan.hpp"

namespace viewer_system_slots {

// The B button is a pill: how far each of its rows stands in from the button's sides.
constexpr int back_button_inset[] = {7, 5, 4, 3, 2, 1, 1, 0, 0, 0, 0, 0, 0, 1, 1, 2, 3, 4, 5, 7};
constexpr int back_button_x = 331;
constexpr int back_button_y = 174;
constexpr int back_button_width = 39;
constexpr int back_button_rows = 20;

// The game's B button at the right edge of the 16:9 picture, in the columns of that picture's right 256.
struct NativeBackButton {
    const uint32_t* right_part; // its column 0
    int stride;
    int left = 0;
    int top = 0;

    uint32_t at(int x, int y) const { return right_part[y * stride + x]; }

    // False: no button there.
    bool find() {
        constexpr uint32_t outline = 0x652c0c;
        const auto is_outline = [&](int x, int y) { return (at(x, y) & 0xffffffu) == outline; };
        top = 168;
        while (top < 192 && !is_outline(250, top)) {
            ++top;
        }
        if (top == 192) {
            return false;
        }
        int first = 250;
        while (first > 216 && is_outline(first - 1, top)) {
            --first;
        }
        left = first - 7;
        return first >= 228 && first <= 233;
    }

    // One pixel of the whole button. The game's one runs over the edges of the screen: its right end is the left one
    // mirrored, and its missing rows are drawn.
    uint32_t colour(int column, int row) const {
        const int inset = back_button_inset[row];
        const int from_side = std::min(column, back_button_width - 1 - column);
        if (top + row < 192) {
            const bool is_right_end = column >= back_button_width - 1 - inset - 3;
            return at(is_right_end ? left + from_side : std::min(left + column, 255), top + row);
        }
        constexpr int last_row = back_button_rows - 1;
        if (from_side == inset || row == last_row || (row == last_row - 1 && from_side == inset + 1)) {
            return 0;
        }
        return row == last_row - 1 || from_side == inset + 1 ? 0xae5d14 : 0xe7a634;
    }
};

inline void draw_back_button(const uint32_t* wide, int stride, Canvas& canvas, Layout& hits) {
    // The native B control is moved to the true bottom-right in the game's wide
    // buffer. Recover its rightmost 40 columns and reuse the Clan rim builder.
    if (!wide || stride < 256) {
        return;
    }
    NativeBackButton button{wide + stride - 256, stride};
    if (!button.find()) {
        return;
    }
    for (int row = 0; row < back_button_rows; ++row) {
        const int inset = back_button_inset[row];
        const int end = back_button_width - inset;
        for (int column = inset; column < end; ++column) {
            canvas[(back_button_y + row) * viewer_clan::width + back_button_x + column] = button.colour(column, row);
        }
        // A touch goes to the same place of the game's button; the part beyond the screen to its last columns.
        const int native_y = std::min(button.top + row, 191);
        const int count = std::min(end, 256 - button.left) - inset;
        hits.map({button.left + inset, native_y, count, 1}, back_button_x + inset, back_button_y + row);
        if (const int beyond = end - inset - count; beyond > 0) {
            hits.map({256 - beyond, native_y, beyond, 1}, back_button_x + inset + count, back_button_y + row);
        }
    }
}

} // namespace viewer_system_slots
