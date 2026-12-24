#pragma once
// The coloured sign of an element that the game sets between two words about an item: "Blade (1-H) / * Lightning".
// Used where our cards take these words from the DS picture: Change Equipment (dev_party_equipment_cards.hpp) and the
// Item List (dev_item_cards.hpp). Spanish has no sign there.
#include <algorithm>
#include <cstdint>

namespace viewer_element_sign {

// The words stand on a dim glass. Nothing seen through it has colours as strong as a sign's.
inline bool is_sign(uint32_t pixel) {
    constexpr uint32_t red_line = 0x4d1c3c, black_line = 0x14140c;
    const int red = pixel >> 16 & 255, green = pixel >> 8 & 255, blue = pixel & 255;
    const int strongest = std::max({red, green, blue}), weakest = std::min({red, green, blue});
    return pixel == red_line || pixel == black_line || strongest - weakest >= 100 || weakest >= 0xc0;
}

constexpr int widest_word_space = 8; // columns between two words; more than that holds a sign

} // namespace viewer_element_sign
