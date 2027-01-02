#pragma once
/* Reads the box "Weak / Half Damage / Immune / Absorb" on the DS upper screen: the words and the element pictures, just
 * as the game has drawn them. Three places show them in 16:9: the box while units are placed (dev_window_roster.hpp),
 * the box during a battle (dev_window_battle_affinity.hpp) and the band beside the attack preview (dev_window_weak.hpp).
 *
 * The words are different in every language and begin at other columns: "Weak:" at 32, "Vulnerable a:" at 8. So nothing
 * is read at fixed columns. A word has two colours only, and the first other colour begins the elements. */
#include <algorithm>
#include <array>
#include <cstdint>
#include "dev_window_cutout.hpp"
#include "dev_window_hud.hpp"

namespace viewer_affinity {

using viewer_strip::Bits;
using viewer_strip::near_rgb;

struct Colours {
    uint32_t ground;
    uint32_t letter;
    uint32_t letter_edge;
};

constexpr Colours usual_colours{viewer_hud::weak_ground, 0x793818, 0xa26941};
// After a broken law the whole page is teal, and so is the box.
constexpr Colours teal_colours{viewer_hud::weak_ground_teal, 0x283049, 0x000000};

enum class Ink { none, letter, letter_edge, element };

inline Ink ink_of(uint32_t pixel, const Colours& colours) {
    if (near_rgb(pixel, colours.letter, 14)) {
        return Ink::letter;
    }
    if (near_rgb(pixel, colours.letter_edge, 14)) {
        return Ink::letter_edge;
    }
    return near_rgb(pixel, colours.ground, 10) ? Ink::none : Ink::element;
}

struct Line {
    Bits label;
    Bits icons; // all elements of the line in one piece

    bool operator==(const Line&) const = default;
};

struct Affinity {
    bool is_teal = false;
    // Weak, Half Damage, Immune, Absorb. Lines that name no element are empty.
    std::array<Line, 4> lines;

    const Colours& colours() const { return is_teal ? teal_colours : usual_colours; }

    bool names_something() const {
        return std::any_of(lines.begin(), lines.end(), [](const Line& line) { return !line.icons.empty(); });
    }

    bool operator==(const Affinity&) const = default;
};

// Where a line stands on the DS screen: its word begins and its first element stands in these columns. The box's own frame
// is inside them, left of the longest words.
struct LinePlace {
    int left;
    int right;
    int top;
};

constexpr std::array<LinePlace, 4> line_places{{{2, 128, 69}, {2, 128, 83}, {128, 244, 69}, {128, 244, 83}}};
constexpr int line_rows = 13;
constexpr int shortest_word = 4;
constexpr int longest_word = 64; // French "Vulnerabilite :" has 48 columns
// Every element has the same room, eight columns and a free one. A line can name all eight (a Tonberry halves them all), and then the left lines end
// two columns before the words of the right ones.
constexpr int element_step = 9;
constexpr int most_elements = 8;

inline Line read_line(const uint32_t* upper, const Colours& colours, const LinePlace& place) {
    const auto column_has = [&](int x, auto is_wanted) {
        for (int y = place.top; y < place.top + line_rows; ++y) {
            if (is_wanted(ink_of(viewer_strip::at(upper, x, y), colours))) {
                return true;
            }
        }
        return false;
    };
    const auto is_blank = [&](int x) { return !column_has(x, [](Ink ink) { return ink != Ink::none; }); };
    const auto has_letter = [&](int x) {
        return column_has(x, [](Ink ink) { return ink == Ink::letter || ink == Ink::letter_edge; });
    };
    const auto has_element = [&](int x) { return column_has(x, [](Ink ink) { return ink == Ink::element; }); };

    const auto any_column = [](int left, int right, auto is_wanted) {
        while (left < right && !is_wanted(left)) {
            ++left;
        }
        return left < right;
    };

    int word_left = place.left;
    while (word_left < place.right && !has_letter(word_left)) {
        ++word_left;
    }
    int icons_left = word_left + 1;
    while (icons_left < place.right && !has_element(icons_left)) {
        ++icons_left;
    }
    if (icons_left >= place.right) {
        return {};
    }
    // The dark outline of an element can have the colour of a letter's edge. It belongs to the element.
    while (icons_left > word_left && !is_blank(icons_left - 1)) {
        --icons_left;
    }
    // The round corners of the box's frame reach into the lines. At the left one lies above the first letter of the longest
    // words, which are told by their colours.
    const auto is_word = [&](uint32_t pixel, int, int) {
        const Ink ink = ink_of(pixel, colours);
        return ink == Ink::letter || ink == Ink::letter_edge;
    };
    const int bottom = place.top + line_rows;
    Line line;
    line.label = viewer_strip::cut(upper, word_left, place.top, icons_left, bottom, is_word);
    if (line.label.w < shortest_word || line.label.w > longest_word) {
        return {};
    }
    int icons_right = icons_left;
    for (int i = 0; i < most_elements && any_column(icons_right, icons_right + element_step, has_element); ++i) {
        icons_right += element_step;
    }
    // At the right a corner lies beside the last of eight elements: in the line's first row, which no element reaches, and
    // in the free column after the element.
    const auto is_element = [&](uint32_t pixel, int x, int y) {
        return y > place.top && x < icons_right - 1 && ink_of(pixel, colours) != Ink::none;
    };
    line.icons = viewer_strip::cut(upper, icons_left, place.top, icons_right, bottom, is_element);
    return line;
}

inline Affinity read(const uint32_t* upper) {
    Affinity affinity;
    const uint32_t ground = viewer_hud::weak_colour(upper);
    if (ground == 0) {
        return affinity;
    }
    affinity.is_teal = ground == viewer_hud::weak_ground_teal;
    for (size_t i = 0; i < line_places.size(); ++i) {
        affinity.lines[i] = read_line(upper, affinity.colours(), line_places[i]);
    }
    return affinity;
}

} // namespace viewer_affinity
