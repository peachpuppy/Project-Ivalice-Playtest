#pragma once
// Which rows of the screen belong to a line of text in one of the game's windows. A page that copies a line must take
// these rows: cut higher up, p, q, y, g and Q lose their lower end, and it shows as loose dashes over the next line.
// Used by the Bazaar's question (dev_bazaar_cards.hpp).
#include "dev_window_layout.hpp"

namespace viewer_text_rows {

// The lines of a window touch each other: the marks above capital letters begin 2 rows under a line's first row, and
// the shadow of a p ends on its last one.
constexpr int line_height = 16;

// Between the window's upper edge and the first row of its first line. The same in English, French and Spanish.
constexpr int first_line = 4;

// The first row of a line, counted from 0. `window` is the whole window as the game's memory gives it, with its frame.
inline int line_top(viewer_layout::Rect window, int line) {
    return window.y + first_line + line * line_height;
}

} // namespace viewer_text_rows
