#pragma once
// The coloured sign of an element that the game sets between two words about an item: "Blade (1-H) / * Lightning".
// Used where our cards take these words from the DS picture: Change Equipment (dev_party_equipment_cards.hpp) and the
// Item List (dev_item_cards.hpp). Spanish has no sign there.
#include <algorithm>
#include <array>
#include <cstdint>

namespace viewer_element_sign {

// The words stand on a dim glass. Nothing seen through it has colours as strong as a sign's.
inline bool is_sign(uint32_t pixel) {
    constexpr uint32_t red_line = 0x4d1c3c, black_line = 0x14140c;
    const int red = pixel >> 16 & 255, green = pixel >> 8 & 255, blue = pixel & 255;
    const int strongest = std::max({red, green, blue}), weakest = std::min({red, green, blue});
    return pixel == red_line || pixel == black_line || strongest - weakest >= 100 || weakest >= 0xc0;
}

// The exact colours of the eight signs, for a list whose ground has strong colours itself: the red one of the Fitting
// Room.
inline bool is_colour_of_a_sign(uint32_t pixel) {
    constexpr std::array<uint32_t, 22> colours{
        0x4d1c3c, 0x14140c, 0x1c343c,           // the lines round them
        0xff8665, 0xef2c24, 0x9e2424, 0xefd700, // fire
        0x34a61c, 0x6dd70c, 0x1c6500,           // air
        0xef8e00, 0xa64500,                     // earth and lightning
        0x24bee7, 0x0075ff, 0x1c45be,           // water
        0x86efdf, 0x6d9e86, 0x556d5d, 0xffffef, // ice
        0x9655ff, 0xbe96ff, 0x7d00f7,           // holy and dark
    };
    return std::find(colours.begin(), colours.end(), pixel & 0xffffff) != colours.end();
}

constexpr int widest_word_space = 8; // columns between two words; more than that holds a sign

} // namespace viewer_element_sign
