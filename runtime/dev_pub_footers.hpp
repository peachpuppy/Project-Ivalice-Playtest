#pragma once
// The game's own footer: the Sort button or the PAGE strip at the left and the B button at the right. They are copied
// from the DS lower screen to the lower corners of the 16:9 picture, at rest and on their way in and out.
#include <array>

#include "dev_pub_drawing.hpp"

namespace viewer_pub_cards {

// The game's own footer pieces (Y Sort and B pills, PAGE and PREVIOUS/NEXT strip).
inline bool is_footer_pixel(uint32_t pixel) {
    switch (pixel) {
    case 0xff8e0c:
    case 0xff9614:
    case 0xffbe4d:
    case 0x650c14:
    case 0x000000:
    case 0xffffef:
    case 0xf76524:
    case 0xe7e7df:
    case 0x2c1414:
    case 0x652c0c:
    case 0xffcf55:
    case 0xe7a634:
    case 0x201c18:
    case 0x6d6d5d:
    case 0xaeae96:
    case 0xae5d14:
    case 0x7d2c14:
    case 0xc75d24:
    case 0xdf7d14:
    case 0xbe6514:
        return true;
    default:
        return false;
    }
}

// The game's footer pieces, whole, at the 16:9 picture's lower corners. On the DS they lie on the lower screen's edges
// and slide in and out over them: Y Sort at the left and B at the right on the list, PAGE with PREVIOUS / NEXT at the
// left on a quest. So each row of a piece is one run of its colours from the edge inwards, at rest and on the way, and
// the two sides are copied to the canvas's own edges as they are. `lower` is the DS lower screen with the pieces in it.
constexpr int footer_first_row = 160;
constexpr int footer_max_columns[2] = {190, 60}; // the left piece is as long as its words
constexpr int footer_down_by = height - 192;

// The number of the page and the arrows before PAGE are taller than their strip. Copies what stands above the strip,
// whose first row is `strip_y`. The edge of a panel can end there too, but it is far longer than a sign or a number.
constexpr int longest_sign = 14;

// The first row of the signs, followed upwards from the strip that they stand on. How far they reach above it differs:
// three rows in English and French, four in Spanish, where the strip begins one row lower.
inline int first_row_of_signs(const uint32_t* lower, int strip_y, int strip_columns) {
    const auto is_sign_above = [&](int y) {
        const uint32_t* row = lower + y * 256;
        for (int x = 0; x < strip_columns;) {
            int end = x;
            bool stands_on_next_row = false;
            while (end < 256 && is_footer_pixel(row[end] & 0xffffffu)) {
                stands_on_next_row = stands_on_next_row || is_footer_pixel(row[end + 256] & 0xffffffu);
                ++end;
            }
            if (stands_on_next_row && end - x <= longest_sign) {
                return true;
            }
            x = std::max(end, x + 1);
        }
        return false;
    };
    int first = std::min(strip_y, 191);
    while (first > footer_first_row && is_sign_above(first - 1)) {
        --first;
    }
    return first;
}

inline void copy_signs_above_strip(const uint32_t* lower, Canvas& canvas, int strip_y, int strip_columns) {
    for (int y = first_row_of_signs(lower, strip_y, strip_columns); y < strip_y; ++y) {
        const uint32_t* row = lower + y * 256;
        for (int x = 0; x < strip_columns;) {
            int end = x;
            while (end < 256 && is_footer_pixel(row[end] & 0xffffffu)) {
                ++end;
            }
            if (end - x <= longest_sign) {
                for (int i = x; i < end; ++i) {
                    canvas[static_cast<size_t>((y + footer_down_by) * width + i)] = row[i] & 0xffffffu;
                }
            }
            x = std::max(end, x + 1);
        }
    }
}

// One of the footer's two pieces on the DS lower screen: how far each row reaches from the screen's edge.
struct FooterPiece {
    std::array<int, 192> reach{}; // 0: nothing in this row
    int first_row = 192;
    int last_row = -1;
    int max_reach = 0;
};

inline FooterPiece find_footer_piece(const uint32_t* lower, bool is_right) {
    const auto pixel_at = [&](int column, int y) {
        return lower[static_cast<size_t>(y) * 256 + (is_right ? 255 - column : column)] & 0xffffffu;
    };
    std::array<int, 192> reach{};
    std::array<bool, 192> lit{};
    for (int y = footer_first_row; y < 192; ++y) {
        // lettering joins a piece, but never ends one: a page's words may slide past beside it
        int last_seen = -1;
        int last_column = -1;
        for (int column = 0; column < footer_max_columns[is_right] && column - last_seen <= 3; ++column) {
            const uint32_t pixel = pixel_at(column, y);
            if (!is_footer_pixel(pixel) && !is_letter(pixel)) {
                continue;
            }
            last_seen = column;
            if (is_footer_pixel(pixel)) {
                last_column = column;
            }
            lit[static_cast<size_t>(y)] = lit[static_cast<size_t>(y)] || pixel == 0xffbe4d || pixel == 0xffcf55 ||
                                          pixel == 0xe7a634 || pixel == 0xff9614;
        }
        reach[static_cast<size_t>(y)] = last_column + 1;
    }
    // The dark outline above and below a piece has no lit pixel of its own: it counts beside a lit row only.
    FooterPiece piece;
    for (int y = footer_first_row; y < 192; ++y) {
        const auto is_lit_row = [&](int row) {
            return row >= footer_first_row && row < 192 && lit[static_cast<size_t>(row)];
        };
        const int columns = reach[static_cast<size_t>(y)];
        if (!columns || !(is_lit_row(y) || is_lit_row(y - 1) || is_lit_row(y + 1))) {
            continue;
        }
        piece.first_row = std::min(piece.first_row, y);
        piece.last_row = y;
        piece.max_reach = std::max(piece.max_reach, columns);
        piece.reach[static_cast<size_t>(y)] = columns;
    }
    return piece;
}

inline bool draw_footer_side(const uint32_t* lower, Canvas& canvas, Layout* hits, bool is_right) {
    const auto [reach, first_row, last_row, max_reach] = find_footer_piece(lower, is_right);
    for (int y = footer_first_row; y < 192; ++y) {
        for (int column = 0; column < reach[static_cast<size_t>(y)]; ++column) {
            canvas[static_cast<size_t>(y + footer_down_by) * width + (is_right ? width - 1 - column : column)] =
                lower[static_cast<size_t>(y) * 256 + (is_right ? 255 - column : column)] & 0xffffffu;
        }
    }
    if (max_reach && !is_right) {
        copy_signs_above_strip(lower, canvas, first_row, max_reach);
    }
    if (hits && max_reach) {
        hits->map({is_right ? 256 - max_reach : 0, first_row, max_reach, last_row - first_row + 1},
                  is_right ? width - max_reach : 0, first_row + footer_down_by);
    }
    return max_reach > 0;
}

inline bool draw_footers(const uint32_t* lower, Canvas& canvas, Layout* hits) { // false: none on the screen
    const bool has_left = draw_footer_side(lower, canvas, hits, false);
    const bool has_right = draw_footer_side(lower, canvas, hits, true);
    return has_left || has_right;
}

} // namespace viewer_pub_cards
