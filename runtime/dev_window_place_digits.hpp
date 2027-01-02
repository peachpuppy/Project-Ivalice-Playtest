#pragma once
/* The number beside the name label: the place of a unit in the turn order. We draw it with the game's own figures 0 to
 * 9. They are learned from numbers whose value the marks of the strip tell. */
#include <algorithm>
#include <array>
#include <cstdint>
#include "dev_window_roster_canvas.hpp"
#include "dev_window_strip.hpp"

namespace viewer_names {

class PlaceDigits {
public:
    using Number = std::array<viewer_strip::Bits, 2>; // its two figures, empty if they cannot be seen

    // Learns from the strip's number, which shows this place.
    void learn(const viewer_strip::Strip& strip, int place) {
        const viewer_strip::Bits& number = strip.number;
        if (number.empty() || number.h != digit_h || place > 99 || is_covered(strip)) {
            return;
        }
        for (int position = 0; position < 2; ++position) {
            viewer_strip::Bits& digit = digits[static_cast<size_t>(position == 0 ? place / 10 : place % 10)];
            if (digit.empty()) {
                digit = cut_digit(number, position);
            }
        }
    }

    // The value of a number without the help of the marks, which end at the page's edge. `last` is the place that was
    // there before: it stays if there is no number, and a number with an unknown figure is at least behind the marks.
    int read(const viewer_strip::Bits& number, int last) const {
        if (number.empty() || number.h != digit_h) {
            return last;
        }
        int value = 0;
        for (int position = 0; position < 2; ++position) {
            const int digit = find_digit(number, position);
            if (digit < 0) {
                return std::max(last, viewer_strip::marks_left_max + 1);
            }
            value = value * 10 + digit;
        }
        return value;
    }

    // The number of a place that the marks tell. A figure that was not learned yet is taken as the strip shows it now. That
    // can last: some units stand with a foot in the number's cells, and nothing is learned from such a strip.
    Number find_number(int place, const viewer_strip::Strip& strip) const {
        if (place < 1 || place > 99) {
            return {};
        }
        Number found = cut_number(strip);
        const std::array<int, 2> values{place / 10, place % 10};
        for (size_t position = 0; position < values.size(); ++position) {
            const viewer_strip::Bits& known = digits[static_cast<size_t>(values[position])];
            if (!known.empty()) {
                found[position] = known;
            }
        }
        return found;
    }

    // The number just as the strip shows it.
    static Number cut_number(const viewer_strip::Strip& strip) {
        return {cut_digit(strip.number, 0), cut_digit(strip.number, 1)};
    }

    // Only the figures' shapes count: after a broken law the same figures have another colour.
    static void draw(viewer_roster::Canvas& canvas, int x, int y, const Number& shown, uint32_t colour) {
        constexpr uint32_t outline = 0x182038; // the game's own dark colour
        if (shown[0].empty() || shown[1].empty()) {
            return;
        }
        const auto visit_pixels = [&](auto&& draw_pixel) {
            for (int position = 0; position < 2; ++position) {
                for (int row = 0; row < digit_h; ++row) {
                    for (int column = 0; column < digit_w; ++column) {
                        if (shown[static_cast<size_t>(position)].get(column, row)) {
                            draw_pixel(x + digit_w * position + column, y + row);
                        }
                    }
                }
            }
        };
        visit_pixels([&](int at_x, int at_y) { canvas.rect(at_x - 1, at_y - 1, 3, 3, outline); });
        visit_pixels([&](int at_x, int at_y) { canvas.put(at_x, at_y, colour); });
    }

private:
    // The first figure's cell on the DS page. The second one follows it directly.
    static constexpr int digit_w = 8;
    static constexpr int digit_h = 8;
    static constexpr int digit_x = 120;
    static constexpr int digit_y = 176;

    std::array<viewer_strip::Bits, 10> digits;

    // Whether a big figure stands over the number.
    static bool is_covered(const viewer_strip::Strip& strip) {
        for (int y = digit_y; y < digit_y + digit_h; ++y) {
            for (int x = digit_x; x < digit_x + 2 * digit_w; ++x) {
                if (strip.art[static_cast<size_t>((y - viewer_strip::art_y0) * viewer_strip::screen_w + x)]) {
                    return true;
                }
            }
        }
        return false;
    }

    // One pixel of the first or second cell. The cut-out number is narrower than its two cells, and lower if a foot hides
    // its first row.
    static uint32_t pixel_in_cell(const viewer_strip::Bits& number, int position, int column, int row) {
        const int x = digit_x + digit_w * position + column - number.x;
        const int y = digit_y + row - number.y;
        const bool is_inside = x >= 0 && x < number.w && y >= 0 && y < number.h;
        return is_inside ? number.get(x, y) : 0u;
    }

    // Empty if there is no whole figure.
    static viewer_strip::Bits cut_digit(const viewer_strip::Bits& number, int position) {
        constexpr int least_pixels = 7; // fewer are not a whole figure
        viewer_strip::Bits seen;
        seen.resize(digit_w, digit_h);
        int pixels = 0;
        for (int row = 0; row < digit_h; ++row) {
            for (int column = 0; column < digit_w; ++column) {
                if (const uint32_t pixel = pixel_in_cell(number, position, column, row)) {
                    seen.set(column, row, pixel);
                    ++pixels;
                }
            }
        }
        return pixels >= least_pixels ? seen : viewer_strip::Bits{};
    }

    static bool has_same_shape(const viewer_strip::Bits& digit, const viewer_strip::Bits& number, int position) {
        for (int row = 0; row < digit_h; ++row) {
            for (int column = 0; column < digit_w; ++column) {
                if ((digit.get(column, row) != 0) != (pixel_in_cell(number, position, column, row) != 0)) {
                    return false;
                }
            }
        }
        return true;
    }

    int find_digit(const viewer_strip::Bits& number, int position) const {
        for (int value = 0; value < 10; ++value) {
            const viewer_strip::Bits& digit = digits[static_cast<size_t>(value)];
            if (!digit.empty() && has_same_shape(digit, number, position)) {
                return value;
            }
        }
        return -1;
    }
};

} // namespace viewer_names
