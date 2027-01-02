#pragma once
// Reads the numbers that the game drew on its page about a unit. Used by the tracker for values that the memory does
// not have, and by the page that asks before a change of job.
#include "dev_window_shop.hpp"
#include <array>
#include <cstdint>
#include <optional>

namespace viewer_fitting_room {

// A sum that is almost surely another one when any of the added numbers is another one.
struct Checksum {
    uint64_t value = 1469598103934665603ull;

    void add(uint64_t number) {
        value ^= number;
        value *= 1099511628211ull;
    }
};

// The shapes of the digits come from the game's own pictures (seed). Without them they are learned from the rows whose
// values are known from the memory (learn). A number is read only when every digit is known.
struct PageDigits {
    static constexpr uint32_t ink = 0x61fbfb; // the page's value colour
    static constexpr int row_y[8] = {80,  93,  106, 119,
                                     136, 149, 162, 175}; // Move Jump Evasion Speed Attack Defense Magick Resistance
    static constexpr int cell_right = 91, cell_w = 7, cells = 3, glyph_h = 8;
    using Glyph = std::array<uint8_t, glyph_h>;
    std::array<Glyph, 10> glyph{};
    std::array<bool, 10> known{};

    // Where the game's picture of a digit begins. The shape has the colour digit_ink and starts in the second row.
    static constexpr int digit_tile(int d) { return d == 9 ? 0 : 159 + 2 * d; }

    static constexpr int digit_ink = 10;

    void seed(const viewer_shop::PageArt& art) {
        if (!art.ok()) {
            return;
        }
        for (int digit = 0; digit < 10; ++digit) {
            Glyph shape{};
            for (int y = 0; y < glyph_h; ++y) {
                for (int x = 0; x < cell_w; ++x) {
                    if (art.at(digit_tile(digit), 8, x, y + 1) == digit_ink) {
                        shape[y] |= static_cast<uint8_t>(1u << x);
                    }
                }
            }
            if (empty(shape)) {
                continue;
            }
            bool unique = true;
            for (int other = 0; other < digit; ++other) {
                unique &= !(known[other] && glyph[other] == shape);
            }
            if (unique) {
                glyph[digit] = shape;
                known[digit] = true;
            }
        }
    }

    static Glyph cell(const uint32_t* screen, int row, int column) {
        return cell(screen, row, cell_right - cell_w * column, ink);
    }

    // `right`: the last column of the cell.
    static Glyph cell(const uint32_t* screen, int row, int right, uint32_t colour) {
        Glyph shape{};
        const int left = right - cell_w + 1;
        for (int y = 0; y < glyph_h; ++y) {
            for (int x = 0; x < cell_w; ++x) {
                if ((viewer_shop::px(screen, left + x, row_y[row] + y) & 0xffffffu) == colour) {
                    shape[y] |= static_cast<uint8_t>(1u << x);
                }
            }
        }
        return shape;
    }

    // Of all numbers on the page, with one more place to their left.
    static uint64_t checksum(const uint32_t* screen) {
        Checksum sum;
        for (int row = 0; row < 8; ++row) {
            for (int column = 0; column < cells + 1; ++column) {
                for (uint8_t bits : cell(screen, row, column)) {
                    sum.add(bits);
                }
            }
        }
        return sum.value;
    }

    static bool empty(const Glyph& shape) {
        for (uint8_t bits : shape) {
            if (bits) {
                return false;
            }
        }
        return true;
    }

    // The value in row `row`, or -1 (an unknown or unmatched digit, nothing drawn, ink left of the cells).
    int read(const uint32_t* screen, int row) const {
        int value = 0, place = 1, count = 0;
        for (int column = 0; column < cells; ++column) {
            const Glyph shape = cell(screen, row, column);
            if (empty(shape)) {
                break;
            }
            const int digit = digit_of(shape);
            if (digit < 0) {
                return -1;
            }
            value += digit * place;
            place *= 10;
            ++count;
        }
        if (!count) {
            return -1;
        }
        for (int column = count; column < cells; ++column) {
            if (!empty(cell(screen, row, column))) {
                return -1;
            }
        }
        for (int y = 0; y < glyph_h; ++y) {
            for (int x = cell_right - cell_w * (cells + 1) + 1; x <= cell_right - cell_w * cells; ++x) {
                if ((viewer_shop::px(screen, x, row_y[row] + y) & 0xffffffu) == ink) {
                    return -1;
                }
            }
        }
        return value;
    }

    // What the page writes beside the value while an item is tried on: "+28" or "-4", each sign in a colour of its own.
    // 0: nothing is written there. No value: it cannot be read, as long as one of its digits is not known.
    std::optional<int> read_change(const uint32_t* screen, int row) const {
        constexpr uint32_t gain = 0x28d3e3, loss = 0xeb8271;
        constexpr int right = 119;
        // As the game draws them, five columns wide.
        constexpr Glyph plus{0, 0x08, 0x08, 0x3e, 0x08, 0x08, 0, 0};
        constexpr Glyph minus{0, 0, 0, 0x3e, 0, 0, 0, 0};
        for (const uint32_t colour : {gain, loss}) {
            const Glyph& sign = colour == gain ? plus : minus;
            int value = 0, place = 1;
            for (int column = 0; column <= cells; ++column, place *= 10) {
                const Glyph shape = cell(screen, row, right - cell_w * column, colour);
                if (empty(shape) && !column) {
                    break; // the other colour
                }
                const int digit = digit_of(shape);
                if (digit < 0) { // the sign, which stands before at least one digit
                    return column && shape == sign ? std::optional(colour == gain ? value : -value) : std::nullopt;
                }
                value += digit * place;
            }
            if (place > 1) {
                return std::nullopt;
            }
        }
        return 0;
    }

    // -1: this is no digit, or one whose shape is not known.
    int digit_of(const Glyph& shape) const {
        for (int digit = 0; digit < 10; ++digit) {
            if (known[digit] && glyph[digit] == shape) {
                return digit;
            }
        }
        return -1;
    }

    // False, and nothing learned: the rows do not agree with each other or with what is known.
    bool learn(const uint32_t* screen, const int* rows, const int* values, int count) {
        std::array<Glyph, 10> new_glyph = glyph;
        std::array<bool, 10> new_known = known;
        for (int i = 0; i < count; ++i) {
            int rest = values[i];
            if (rest < 0 || rest > 999) {
                return false;
            }
            int column = 0;
            do {
                const Glyph shape = cell(screen, rows[i], column);
                const int digit = rest % 10;
                if (empty(shape)) {
                    return false;
                }
                if (new_known[digit]) {
                    if (new_glyph[digit] != shape) {
                        return false;
                    }
                } else {
                    for (int other = 0; other < 10; ++other) {
                        if (new_known[other] && new_glyph[other] == shape) {
                            return false; // one shape, one digit
                        }
                    }
                    new_glyph[digit] = shape;
                    new_known[digit] = true;
                }
                rest /= 10;
                ++column;
            } while (rest && column < cells);
            if (rest) {
                return false;
            }
            for (; column < cells; ++column) {
                if (!empty(cell(screen, rows[i], column))) {
                    return false;
                }
            }
        }
        glyph = new_glyph;
        known = new_known;
        return true;
    }
};

} // namespace viewer_fitting_room
