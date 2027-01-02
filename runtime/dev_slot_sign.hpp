#pragma once
// The gold sign of a finished game on a slot card of the DS page: where it is and which pixels belong to it.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "dev_slot_page_state.hpp"

namespace viewer_system_slots {

// The two colours on a page at this light (16: full); a dark page keeps only a few steps of each.
inline bool same(uint32_t a, uint32_t b, int light) {
    if (light >= 16) {
        return a == b;
    }
    for (int shift = 2; shift < 24; shift += 8) {
        if ((((a >> shift) & 63) * light + 8) / 16 != (((b >> shift) & 63) * light + 8) / 16) {
            return false;
        }
    }
    return true;
}

// How many rows lower than in English a slot card stands: Spanish slot 1 one row lower, French slot 2 one row higher.
// Measured at the top of its heading's tab, which is one row taller on the chosen card.
inline int card_drop(const uint32_t* src, int slot, bool selected, int light = 16) {
    // The light line under the card's upper edge, right of the tab: a finished game's sign covers the tab's own top.
    for (int drop : {0, -1, 1, -2, 2}) {
        const auto line = pixel(src, 160, 38 + 70 * slot + drop);
        const auto above = pixel(src, 160, 37 + 70 * slot + drop);
        if (same(line, 0xc78655, light) && (same(above, 0x141414, light) || same(above, 0x864534, light))) {
            return drop;
        }
    }
    const int top = 38 + 70 * slot - (selected ? 1 : 0);
    for (int drop = -2; drop <= 2; ++drop) {
        const auto colour = pixel(src, 18, top + drop);
        if (colour == 0x864534 || colour == 0x6d5d45) {
            return drop;
        }
    }
    return 0;
}

// The gold sign of a finished game, over the upper left corner of its card: "GAME COMPLETE!", in Spanish
// "TERMINADO!", in French a star. Its letters and their dark outline, by DS column and by row below 70*n+drop.
struct Sign {
    static constexpr int columns = 120;
    static constexpr int top = 26;
    static constexpr int rows = 20;
    static constexpr uint8_t letter = 1;
    static constexpr uint8_t outline = 2;
    std::array<uint8_t, columns * rows> part{}; // letter, outline, or 0 for the page around them
    // the sign's own box
    int x0 = columns;
    int x1 = -1;
    int y0 = top + rows;
    int y1 = -1;
    bool found = false;

    uint8_t& at(int x, int y) { return part[(y - top) * columns + x]; }

    uint8_t at(int x, int y) const {
        return x < 0 || x >= columns || y < top || y >= top + rows ? 0 : part[(y - top) * columns + x];
    }
};

// Finds the letters and the outline of the sign on one card of the page.
struct SignFinder {
    static constexpr uint32_t outline_colour = 0x141414;
    static constexpr int right = Sign::columns - 1;
    static constexpr int bottom = Sign::top + Sign::rows - 1;

    const uint32_t* page;
    int card_y;
    int light;
    Sign sign{};
    std::vector<std::pair<int, int>> todo{}; // pixels to look at, or to take next
    // the columns of the letters
    int first_letter_x = Sign::columns;
    int last_letter_x = -1;

    bool is_colour(int x, int y, uint32_t colour) const { return same(pixel(page, x, card_y + y), colour, light); }

    bool is_gold(int x, int y) const {
        for (uint32_t colour : {0xffefbeu, 0xffc765u, 0xff9e0cu, 0x7d3c1cu, 0x864534u, 0xbe5d24u}) {
            if (is_colour(x, y, colour)) {
                return true;
            }
        }
        return false;
    }

    // Every letter begins above the card, where nothing else has this gold; its outline closes it off everywhere.
    // False: too little gold for a sign.
    bool find_letters() {
        for (int y = 28; y < 36; ++y) {
            for (int x = 4; x < right; ++x) {
                if (is_colour(x, y, 0xffc765)) {
                    todo.push_back({x, y});
                }
            }
        }
        int count = 0;
        while (!todo.empty()) {
            const auto [x, y] = todo.back();
            todo.pop_back();
            if (x < 1 || x >= right || y <= Sign::top || y >= bottom || sign.at(x, y) || !is_gold(x, y)) {
                continue;
            }
            sign.at(x, y) = Sign::letter;
            ++count;
            for (auto next : {std::pair{x + 1, y}, std::pair{x - 1, y}, std::pair{x, y + 1}, std::pair{x, y - 1}}) {
                todo.push_back(next);
            }
        }
        return count >= 40;
    }

    // The dark pixels round this one go into `todo`. `corners`: also those that only touch its corners.
    void note_outline_beside(int x, int y, bool corners) {
        for (int down = -1; down < 2; ++down) {
            for (int across = -1; across < 2; ++across) {
                const int next_x = x + across;
                const int next_y = y + down;
                const bool is_neighbour = corners || across == 0 || down == 0;
                const bool is_inside = next_x >= 0 && next_x <= right && next_y >= Sign::top && next_y <= bottom;
                if (is_neighbour && is_inside && !sign.at(next_x, next_y) &&
                    is_colour(next_x, next_y, outline_colour)) {
                    todo.push_back({next_x, next_y});
                }
            }
        }
    }

    // What was noted belongs to the outline, as far as the column `last_x`.
    void take_outline(int last_x) {
        for (auto [x, y] : todo) {
            if (x <= last_x) {
                sign.at(x, y) = Sign::outline;
            }
        }
        todo.clear();
    }

    void find_outline() {
        for (int y = Sign::top; y <= bottom; ++y) {
            for (int x = 0; x <= right; ++x) {
                if (sign.at(x, y) == Sign::letter) {
                    first_letter_x = std::min(first_letter_x, x);
                    last_letter_x = std::max(last_letter_x, x);
                    note_outline_beside(x, y, true);
                }
            }
        }
        take_outline(right);
    }

    // The star stands on a thicker outline. The card's own dark edge touches it on the right:
    // take that side from the left one, the star is the same on both.
    void find_thick_outline_of_star() {
        const int both_sides = first_letter_x + last_letter_x;
        const int middle_x = both_sides / 2;
        for (int step = 0; step < 4; ++step) {
            for (int y = Sign::top; y <= bottom; ++y) {
                for (int x = std::max(0, first_letter_x - 3); x <= middle_x; ++x) {
                    if (sign.at(x, y) == Sign::outline) {
                        note_outline_beside(x, y, false);
                    }
                }
            }
            take_outline(middle_x);
        }
        for (int y = Sign::top; y <= bottom; ++y) {
            for (int x = 0; x <= middle_x; ++x) {
                const int mirrored_x = both_sides - x;
                if (mirrored_x <= right && sign.at(x, y) == Sign::outline && !sign.at(mirrored_x, y) &&
                    is_colour(mirrored_x, y, outline_colour)) {
                    sign.at(mirrored_x, y) = Sign::outline;
                }
            }
        }
    }

    void measure() {
        for (int y = Sign::top; y <= bottom; ++y) {
            for (int x = 0; x <= right; ++x) {
                if (sign.at(x, y)) {
                    sign.x0 = std::min(sign.x0, x);
                    sign.x1 = std::max(sign.x1, x);
                    sign.y0 = std::min(sign.y0, y);
                    sign.y1 = std::max(sign.y1, y);
                }
            }
        }
    }
};

inline Sign find_sign(const uint32_t* src, int slot, int drop, int light = 16) {
    SignFinder finder{src, 70 * slot + drop, light};
    if (!finder.find_letters()) {
        return finder.sign;
    }
    finder.find_outline();
    const bool is_star = finder.last_letter_x - finder.first_letter_x < 20;
    if (is_star) {
        finder.find_thick_outline_of_star();
    }
    finder.measure();
    finder.sign.found = true;
    return finder.sign;
}

} // namespace viewer_system_slots
