// The shop's "!" before a row of its DS list, and a check that it stands whole on our page. Authored pixels only: a full
// block of the sign's colours as large as the sign, so that no pixel of it can be covered unseen.
#pragma once
#include "dev_shop_cards.hpp"
#include "item_list_picture.hpp"

#include <algorithm>
#include <array>
#include <optional>

namespace new_item_sign_picture {
using Sign = viewer_shop_cards::NewItemSign;
using item_info_picture::Canvas;
using item_info_picture::paint_area;

struct Place {
    int x;
    int y;
};

inline uint32_t sign_pixel(int column, int row) {
    constexpr std::array<uint32_t, 5> colours{0x14140c, 0xa62c24, 0xff7d34, 0xd7553c, 0xffbe3c};
    constexpr uint32_t yellow = colours.back();
    constexpr Place dot_the_row_is_known_by{4, 3};
    const bool is_the_dot = column == dot_the_row_is_known_by.x && row == dot_the_row_is_known_by.y;
    return is_the_dot ? yellow : colours[static_cast<size_t>((column + 3 * row) % 5)];
}

// A list row as full as it can be: the name's edge reaches the 14th row, as in the longest-reaching names of the game.
inline void paint_full_name(Canvas& list, int row_y, uint32_t letter) {
    paint_area(list, {30, row_y, 60, 14}, letter);
}
inline void paint_sign(Canvas& list, int row_y) {
    for (int row = 0; row < Sign::place.h; ++row) {
        for (int column = 0; column < Sign::place.w; ++column) {
            paint_area(list, {Sign::place.x + column, row_y + Sign::place.y + row, 1, 1}, sign_pixel(column, row));
        }
    }
}

template <class Check>
bool all_sign_pixels(const Canvas& page, Place at, int columns, Check check) {
    for (int row = 0; row < Sign::place.h; ++row) {
        for (int column = 0; column < columns; ++column) {
            const size_t place = static_cast<size_t>((at.y + row) * viewer_clan::width + at.x + column);
            if (!check(page[place], column, row)) {
                return false;
            }
        }
    }
    return true;
}

// Where every pixel of the sign is on the page.
inline std::optional<Place> whole_sign(const Canvas& page) {
    const auto is_sign = [](uint32_t pixel, int column, int row) { return pixel == sign_pixel(column, row); };
    for (int y = 0; y + Sign::place.h <= viewer_clan::height; ++y) {
        for (int x = 0; x + Sign::place.w <= viewer_clan::width; ++x) {
            if (all_sign_pixels(page, {x, y}, Sign::place.w, is_sign)) {
                return Place{x, y};
            }
        }
    }
    return std::nullopt;
}

// The page without the sign has only the panel there and in the column before it: no line of the panel, no name. The
// sign's last column is its shadow on the picture.
inline bool stands_on_bare_panel(const Canvas& page_without_sign, Place sign, uint32_t panel, uint32_t mark) {
    const auto is_bare = [&](uint32_t pixel, int, int) { return pixel == panel || pixel == mark; };
    constexpr int column_before = 1;
    return all_sign_pixels(page_without_sign, {sign.x - column_before, sign.y}, Sign::columns_before_picture + column_before,
                           is_bare);
}
} // namespace new_item_sign_picture
