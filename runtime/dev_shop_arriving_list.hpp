#pragma once
// The list of the Shop's Buy and Sell pages while it comes up the DS's lower screen for the first time.
// The game's red strip with the party's money slides in over the numbers of the list. Our card shows the money in
// another place, so whatever the strip covers is kept from the pictures before. Used by State::update() in
// dev_shop_card_state.hpp.
#include "dev_window_shop.hpp"
#include <algorithm>
#include <cstdint>
#include <vector>

namespace viewer_shop_cards {

// Where the money strip is on the lower screen. Its upper rim reaches the screen's right edge from the first picture on.
struct MoneyStrip {
    static constexpr int rows = 12;
    int left = 256, top = -1;

    explicit MoneyStrip(const uint32_t* lower_screen) {
        constexpr uint32_t rim = 0xcf6d55, ground = 0x9e3424;
        for (int y = 89; y <= 158; ++y) {
            if (viewer_shop::px(lower_screen, 255, y) != rim || viewer_shop::px(lower_screen, 255, y + 1) != ground) {
                continue;
            }
            top = y;
            while (left > 0 && viewer_shop::px(lower_screen, left - 1, y) == rim) {
                --left;
            }
            return;
        }
    }

    bool covers(int x, int y) const { return top >= 0 && x >= left && y >= top && y < top + rows; }
};

// The list as it stands once it is in its place, filled with what the pictures so far have shown of it.
struct ArrivingList {
    static constexpr int first_y = 22, end_y = 105; // from the words over the list to its last row
    std::vector<uint32_t> screen;

    void clear() { screen.clear(); }

    // `distance`: how many rows the list still has to go.
    void add(const uint32_t* lower_screen, int distance) {
        screen.resize(256 * 192);
        const MoneyStrip strip(lower_screen);
        for (int y = first_y; y < end_y && y + distance < 192; ++y) {
            for (int x = 0; x < 256; ++x) {
                if (!strip.covers(x, y + distance)) {
                    screen[static_cast<size_t>(y * 256 + x)] = viewer_shop::px(lower_screen, x, y + distance);
                }
            }
        }
    }
};

} // namespace viewer_shop_cards
