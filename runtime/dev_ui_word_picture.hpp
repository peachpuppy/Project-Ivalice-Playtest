#pragma once
// A word that the game draws as one picture as wide as the DS screen, with nothing left and right of its letters
// ("VIOLATION!"). It grows and swings, and its box then passes both edges of the DS screen like a band's. A band is
// drawn out to the edges of the 16:9 picture; a word would only become wider than it is drawn. What tells them apart
// is the picture itself: a band has colour at its ends, a word has none.
// Pure logic (tests/dev_ui_word_picture_test.cpp).
#include <cstdint>

namespace dev_ui {

constexpr int empty_end_columns = 4; // so many see-through columns at each end make a word

// `texels`: one byte each, `width` in a row. `alpha_shift`: where their opacity starts (A3I5: 5, A5I3: 3).
inline bool has_empty_ends(const uint8_t* texels, int width, int rows, int alpha_shift) {
    if (width < 2 * empty_end_columns || rows <= 0) {
        return false;
    }
    for (int y = 0; y < rows; ++y) {
        const uint8_t* row = texels + y * width;
        for (int x = 0; x < empty_end_columns; ++x) {
            if ((row[x] >> alpha_shift) || (row[width - 1 - x] >> alpha_shift)) {
                return false;
            }
        }
    }
    return true;
}

} // namespace dev_ui
