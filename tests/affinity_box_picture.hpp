#pragma once
// The DS upper screen with the box "Weak / Half Damage / Immune / Absorb", authored for tests. The colours and the places
// of the box, its words and its elements are those of the game. Bars stand for words, coloured blocks for elements.
#include "dev_window_affinity_reader.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace affinity_box_picture {

using Screen = std::vector<uint32_t>;

inline void paint_block(Screen& screen, int x, int y, int columns, int rows, uint32_t colour) {
    for (int row = y; row < y + rows; ++row) {
        for (int column = x; column < x + columns; ++column) {
            screen[static_cast<size_t>(row * 256 + column)] = colour;
        }
    }
}

// The elements in the order of their colours. The last one is nearly black, as the element of darkness is.
inline uint32_t element_colour(int element) {
    constexpr std::array<uint32_t, 8> colours{0xe04020, 0x40b0f0, 0xf0e020, 0xa05010, 0x2060f0, 0x30d060, 0xf0f0ff, 0x101008};
    return colours[static_cast<size_t>(element)];
}

constexpr uint32_t element_outline = 0x591c49;

struct Word {
    int left;
    int columns;
};

// Measured in recordings of the game.
struct Language {
    std::array<Word, 4> words; // Weak, Half Damage, Immune, Absorb
    int left_elements;         // where the elements of the first two lines begin
    int right_elements;
};

constexpr Language english{{{{33, 25}, {12, 46}, {136, 33}, {137, 32}}}, 61, 171};
constexpr Language french{{{{7, 48}, {13, 42}, {139, 38}, {134, 43}}}, 58, 180};
constexpr Language spanish{{{{8, 45}, {15, 38}, {133, 40}, {136, 37}}}, 57, 177};

struct Unit {
    std::array<std::vector<int>, 4> elements; // of Weak, Half Damage, Immune and Absorb
};

inline const Unit zombie{{{{6}, {}, {}, {7}}}};
inline const Unit jelly{{{{1}, {}, {}, {2}}}};
inline const Unit nobody{};

// The box with its frame. The corners are round, and two of them reach into the first row of the words and elements.
inline void paint_box(Screen& screen, uint32_t ground, bool is_teal) {
    constexpr int left = 3;
    constexpr int right = 252;
    constexpr int top = 68;
    const uint32_t frame = is_teal ? 0x181828 : 0x382810;
    const uint32_t round = is_teal ? 0x415969 : 0x8a6941;
    paint_block(screen, left, top, right - left + 1, 31, frame);
    paint_block(screen, left + 1, top + 1, right - left - 1, 29, ground);
    paint_block(screen, left + 1, top + 1, 3, 1, round);
    paint_block(screen, left + 1, top + 2, 1, 2, round);
    paint_block(screen, right - 3, top + 1, 3, 1, round);
    paint_block(screen, right - 1, top + 2, 1, 2, round);
}

// The DS upper screen. A unit without any element has no box at all.
inline Screen page(const Unit& unit, const Language& language = english, bool is_teal = false) {
    Screen screen(256 * 192, is_teal ? 0x206971 : 0xebd38a);
    const bool has_box = std::any_of(unit.elements.begin(), unit.elements.end(), [](const auto& list) { return !list.empty(); });
    if (!has_box) {
        return screen;
    }
    const viewer_affinity::Colours& colours = is_teal ? viewer_affinity::teal_colours : viewer_affinity::usual_colours;
    paint_box(screen, colours.ground, is_teal);
    for (size_t i = 0; i < 4; ++i) {
        const int top = i % 2 ? 84 : 70;
        const Word& word = language.words[i];
        paint_block(screen, word.left, top + 2, word.columns - 3, 7, colours.letter);
        paint_block(screen, word.left + word.columns - 1, top + 4, 1, 4, colours.letter); // the colon
        int left = i < 2 ? language.left_elements : language.right_elements;
        for (const int element : unit.elements[i]) {
            paint_block(screen, left, top + 1, 8, 11, element_outline);
            paint_block(screen, left + 1, top + 2, 6, 9, element_colour(element));
            left += 9;
        }
    }
    return screen;
}

} // namespace affinity_box_picture
