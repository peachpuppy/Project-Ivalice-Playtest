#pragma once
// Authored pictures of the lists of items for the tests of the pages with the jobs table: the shop's list (Buy and Sell),
// the Item List, and the page of an item on the upper screen. Places and colours are the game's, the words are bars.
#include "dev_window_shop.hpp"
#include "item_info_picture.hpp"
#include "kind_bar_picture.hpp"

#include <algorithm>
#include <cstdint>

namespace item_list_picture {

using item_info_picture::Canvas;
using item_info_picture::paint_area;

constexpr int pictures_of_a_change = 40; // more than the card needs to grow or to shrink

// The upper screen with the page of the chosen item.
inline Canvas item_page() {
    Canvas screen(256 * 192, 0x102030);
    paint_area(screen, {60, 4, 1, 1}, 0x0082a2);
    paint_area(screen, {200, 4, 1, 1}, 0x00598a);
    paint_area(screen, {20, 68, 1, 1}, 0x00ebdb);
    paint_area(screen, {44, 70, 1, 1}, 0x3028aa);
    return screen;
}

// The same screen while the game fades it: `light` of 256 is left.
inline Canvas faded(Canvas screen, int light) {
    for (uint32_t& pixel : screen) {
        uint32_t dark = 0;
        for (const int shift : {0, 8, 16}) {
            dark |= ((pixel >> shift & 255) * static_cast<uint32_t>(light) / 256) << shift;
        }
        pixel = dark;
    }
    return screen;
}

// No colour of the picture changes by more than one step of the dissolve.
inline bool is_soft_step(const Canvas& before, const Canvas& after) {
    constexpr int largest_step = 256 / 8;
    for (size_t place = 0; place < after.size(); ++place) {
        for (const int channel : {0, 8, 16}) {
            const int old_value = before[place] >> channel & 255;
            const int new_value = after[place] >> channel & 255;
            if (old_value - new_value > largest_step || new_value - old_value > largest_step) {
                return false;
            }
        }
    }
    return true;
}

// The lower screen with the shop's list.
inline Canvas shop_list(int chosen_row = 1) {
    using item_info_picture::shop_letter;
    Canvas screen(256 * 192, 0xa24938);
    for (const int x : {12, 240}) {
        paint_area(screen, {x, 24, 1, 1}, 0xb66141);
    }
    for (const int x : {24, 60, 128}) {
        paint_area(screen, {x, 30, 1, 1}, 0x4d1c1c);
    }
    paint_area(screen, {201, 106, 1, 1}, 0xcf6d55);
    paint_area(screen, {255, 106, 1, 1}, 0xcf6d55);
    paint_area(screen, {254, 107, 1, 1}, 0x9e3424);
    paint_area(screen, {167, 111, 1, 1}, 0xffcf55);
    paint_area(screen, {251, 111, 1, 1}, 0x551400);
    for (int row = 0; row < 4; ++row) {
        paint_area(screen, {32, 41 + 17 * row, 1, 1}, shop_letter);
    }
    paint_area(screen, {110, 41 + 17 * chosen_row, 1, 1}, 0xff7d4d);
    return screen;
}

// The lower screen with the Item List.
inline Canvas item_list(int chosen_row = 0) {
    using item_info_picture::letter;
    Canvas screen(256 * 192, 0x3c65ba);
    const kind_bar_picture::Picture bar(kind_bar_picture::Bar{});
    std::copy_n(bar.pixels.begin(), 22 * 256, screen.begin());
    paint_area(screen, {0, 27, 256, 10}, 0x3865ba);
    paint_area(screen, {60, 39, 160, 1}, 0x3865ba);
    paint_area(screen, {23, 43 + 18 * chosen_row, 4, 4}, item_info_picture::cursor);
    paint_area(screen, {50, 44, 40, 6}, letter);
    paint_area(screen, {0, 110, 256, 1}, 0x203886);
    paint_area(screen, {0, 111, 256, 1}, 0x0c0c24);
    paint_area(screen, {0, 113, 256, 1}, 0x140c0c);
    screen[12 * 256 + 251] = 0xe7a634;
    screen[12 * 256 + 8] = 0;
    screen[12 * 256 + 247] = 0;
    return screen;
}

} // namespace item_list_picture
