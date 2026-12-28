#pragma once
// The row that a line of the game's text stands on, read from the DS picture. The game sets its lines 13 to 15 rows
// apart, so a card that joins the words of two DS lines into one line of its own must put them on the same row.
// Used by the Item List's description (dev_item_list_description.hpp).
#include "dev_picture_limits.hpp"

#include <cstdint>

namespace viewer_text_baseline {

constexpr uint32_t letter = 0xcfe7df;

inline int letters_in_row(const uint32_t* screen, int x, int y, int columns) {
    int count = 0;
    for (int i = 0; i < columns; ++i) {
        count += picture_limits::ds_pixel(screen, x + i, y) == letter;
    }
    return count;
}

// The row between `y` and `y + rows - 1` under which most letters end, or -1. Only p, g and commas go on below it.
inline int find(const uint32_t* screen, int x, int y, int columns, int rows) {
    int baseline = -1, most_ended = 0;
    for (int row = y; row < y + rows && row + 1 < 192; ++row) {
        const int ended = letters_in_row(screen, x, row, columns) - letters_in_row(screen, x, row + 1, columns);
        if (ended > most_ended) {
            most_ended = ended;
            baseline = row;
        }
    }
    return baseline;
}

} // namespace viewer_text_baseline
