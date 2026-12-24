#pragma once
// The round mark that the game draws beside every row of a list and every answer to a question: a dark square, a
// glowing dot where the cursor is, and a wide ring around either of them on a chosen row.
// Used by the Bazaar (dev_bazaar_cards.hpp). A mark is copied whole and told from the ground by its own colours; they
// are the same in all lists and do not blink.
#include "dev_window_layout.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

namespace viewer_round_marks {

constexpr std::array<uint32_t, 8> colours{
    0x652c24, 0x4d1c1c, 0x5d2c2c,           // the dark square: corners, edge, middle
    0xff4d0c, 0xff9e34, 0xffcf55, 0xffffa6, // the dot, from its edge to the middle
    0xffbe3c,                               // the ring
};

inline bool is_mark(uint32_t pixel) {
    return std::find(colours.begin(), colours.end(), pixel & 0xffffff) != colours.end();
}

// The ring in a row of a list, counted from the list's left edge and the row's first row. The dot and the square have
// their middle in the same place. Its last row lies on the first row of the next line.
constexpr viewer_layout::Rect in_list_row{6, 1, 16, 16};

} // namespace viewer_round_marks
