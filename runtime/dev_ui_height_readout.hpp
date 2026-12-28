#pragma once
// The height of the ground ("h 2.0") stands in the upper left corner of the battle. A window of the game that opens over it
// is no part of it.
//
// plan() takes what touches for one card. The Help of the command menu grows from its centre, and once it touched the
// readout, both went towards the left edge of the wide picture; when it was open, both stood in the middle, and the
// readout, away from its edge, showed only its upper rows above the box.
#include "dev_ui_card_window.hpp"
#include "dev_ui_windows.hpp"

#include <algorithm>
#include <array>

namespace dev_ui {

// "h 2.0" is 48 columns wide and 12 rows high, "Hauteur : 2,0" 79 and 13. The cell of a letter can begin outside.
constexpr Card readout_area{-16, -8, 127, 13};
constexpr int last_row_it_begins_in = 2;      // the first window below it begins in row 3

inline bool is_in_readout_area(const Card& piece) {
    const Card& area = readout_area;
    const bool is_inside = piece.x0 >= area.x0 && piece.x1 <= area.x1 && piece.y0 >= area.y0 && piece.y1 <= area.y1;
    return is_inside && !piece.pointer;
}

inline bool has_same_palette(const Card& one, const Card& other) {
    return ((one.texture ^ other.texture) & palette_and_format) == 0;
}

inline bool opens_over_readout(const Window& window) {
    const bool shares_rows = window.y > last_row_it_begins_in && window.y <= readout_area.y1;
    return shares_rows && window.x <= readout_area.x1 && window.x + window.w > 0;
}

// The pieces that plan() must not join with others. None unless such a window is there.
inline std::array<bool, max_cards> find_covered_readout(const Card* cards, int count, const Window* windows, int window_count) {
    std::array<bool, max_cards> result{};
    if (!std::any_of(windows, windows + window_count, opens_over_readout)) {
        return result;
    }
    count = std::min(count, max_cards);
    for (int k = 0; k < count; ++k) {
        if (!is_in_readout_area(cards[k]) || cards[k].y0 > last_row_it_begins_in) {
            continue;
        }
        for (int other = 0; other < count; ++other) { // also the point between the digits, which lies lower
            if (is_in_readout_area(cards[other]) && has_same_palette(cards[k], cards[other])) {
                result[static_cast<size_t>(other)] = true;
            }
        }
    }
    return result;
}

} // namespace dev_ui
