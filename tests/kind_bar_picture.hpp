#pragma once
// A lower screen with the bar of item kinds on it, drawn from measured places and colours (no game art).
// Used by dev_item_kind_bar_test.cpp and dev_window_item_cards_test.cpp.
#include <cstdint>
#include <vector>

namespace kind_bar_picture {

constexpr int ds_width = 256;
constexpr int ds_height = 192;

constexpr uint32_t dark_floor = 0xa6a271;
constexpr uint32_t light_floor = 0xc7be86;
constexpr uint32_t dark_ground = 0x385d6d;
constexpr uint32_t light_ground = 0x3c616d;
constexpr uint32_t rim = 0x140c0c;
constexpr uint32_t letter = 0xcfe7df;
constexpr uint32_t letter_outline = 0x1c243c;
constexpr uint32_t icon_outline = 0x45758e;
constexpr uint32_t icon_body = 0x00344d;
constexpr uint32_t chosen_outline = 0xf7a614;
constexpr uint32_t chosen_edge = 0x5d2400;
constexpr uint32_t chosen_light = 0xfff7cf;
constexpr uint32_t arrow_gold = 0xffcf55;
constexpr uint32_t arrow_grey = 0x455545;
constexpr uint32_t shadow = 0x000000;

struct Bar {
    int icon_count = 8;
    int first_icon = 115;
    int chosen_icon = 0;
    int last_name_column = 111;
    bool arrows_swung_out = false;
};

inline bool is_background(uint32_t pixel) {
    return pixel == dark_floor || pixel == light_floor || pixel == dark_ground || pixel == light_ground || pixel == rim;
}

class Picture {
public:
    explicit Picture(const Bar& bar) : pixels(static_cast<size_t>(ds_width * ds_height), dark_floor) {
        draw_background();
        draw_arrows(bar.arrows_swung_out);
        draw_name(bar.last_name_column);
        for (int icon = 0; icon < bar.icon_count; ++icon) {
            const int x = bar.first_icon + (232 - bar.first_icon) * icon / bar.icon_count;
            if (icon == bar.chosen_icon) {
                draw_chosen_icon(x);
            } else {
                draw_icon(x);
            }
        }
    }

    uint32_t at(int x, int y) const {
        return pixels[static_cast<size_t>(y * ds_width + x)];
    }

    std::vector<uint32_t> pixels;

private:
    void fill(int left, int top, int box_width, int box_height, uint32_t colour) {
        for (int y = top; y < top + box_height; ++y) {
            for (int x = left; x < left + box_width; ++x) {
                pixels[static_cast<size_t>(y * ds_width + x)] = colour;
            }
        }
    }

    void draw_background() {
        for (int x = 0; x < ds_width; ++x) {
            for (int y = 0; y < 3; ++y) {
                fill(x, y, 1, 1, ((x + 7 * y) / 9) % 2 ? dark_floor : light_floor);
            }
            for (int y = 4; y < 20; ++y) {
                fill(x, y, 1, 1, (x / 5 + y) % 2 ? dark_ground : light_ground);
            }
        }
        fill(0, 3, ds_width, 1, rim);
        fill(0, 20, ds_width, 1, rim);
    }

    void draw_arrows(bool swung_out) {
        const int left = swung_out ? 0 : 1;
        fill(left, 9, 20, 3, arrow_gold);
        fill(left + 10, 10, 3, 1, arrow_grey);
        fill(left + 7, 18, 3, 2, shadow);
        const int right = swung_out ? 237 : 235;
        fill(right, 9, 19, 3, arrow_gold);
        fill(right + 8, 10, 3, 1, arrow_grey);
        fill(right + 10, 18, 3, 2, shadow);
    }

    void draw_name(int last_column) {
        for (int x = 25; x < last_column; x += 2) {
            fill(x, 8, 1, 8, letter);
        }
        fill(last_column, 8, 1, 8, letter_outline);
    }

    void draw_icon(int x) {
        fill(x, 6, 13, 9, icon_outline);
        fill(x + 2, 8, 8, 5, icon_body);
        fill(x + 4, 9, 2, 2, shadow);
    }

    // It stands up to row 1, and its shadow falls down to the lower rim.
    void draw_chosen_icon(int x) {
        fill(x, 1, 8, 13, chosen_outline);
        fill(x + 1, 2, 6, 11, chosen_edge);
        fill(x + 3, 3, 2, 6, chosen_light);
        fill(x + 6, 14, 7, 7, shadow);
    }
};

} // namespace kind_bar_picture
