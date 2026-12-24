#pragma once
// The bar above every list of items: an arrow, the name of the chosen kind of item, one icon for each kind, an arrow.
// This file finds those parts on the DS's lower screen, so that a page can copy them without the bar's own ground.
// Used by the Item List (dev_item_cards.hpp) and by the list of Change Equipment (dev_party_equipment_cards.hpp).
#include "dev_picture_limits.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace viewer_kind_bar {

constexpr int ds_width = 256;

// The rows of the bar. The chosen icon stands up through the upper rim, over the first rows of the screen.
constexpr int upper_rim_row = 3;
constexpr int first_bar_row = 4;
constexpr int lower_rim_row = 20;

// The columns, measured in English, French and Spanish. Both arrows sway inside their columns.
constexpr int left_arrow_end = 21;
constexpr int name_begin = 22;
constexpr int name_end = 114; // the longest name ends on column 111
constexpr int icons_end = 235;
constexpr int right_arrow_begin = 235;

// No arrow, letter or icon ever reaches these places, so they show the bar's own two colours.
constexpr int always_ground_x = 114;
constexpr int always_ground_y = 10;
constexpr int always_rim_x = 254;

// Two pixels further apart than this in one colour channel are not the same material. The ground itself changes by 4
// from pixel to pixel; the icon colour nearest to the ground is 40 away, the black shadow 20 from the rim.
constexpr int largest_ground_difference = 12;

inline uint32_t pixel_at(const uint32_t* lower_screen, int x, int y) {
    return picture_limits::ds_pixel(lower_screen, x, y);
}

inline bool has_other_colour(uint32_t first, uint32_t second) {
    for (const int shift : {0, 8, 16}) {
        const int first_channel = static_cast<int>((first >> shift) & 255);
        const int second_channel = static_cast<int>((second >> shift) & 255);
        if (std::abs(first_channel - second_channel) > largest_ground_difference) {
            return true;
        }
    }
    return false;
}

class KindBar {
public:
    explicit KindBar(const uint32_t* lower_screen) : screen(lower_screen) {
        rim = pixel_at(screen, always_rim_x, lower_rim_row);
        ground = pixel_at(screen, always_ground_x, always_ground_y);
        if (!has_other_colour(rim, ground)) {
            return; // the bar is not on the screen
        }
        find_first_icon();
        find_chosen_icon();
        remember_background();
    }

    bool has_icons() const {
        return icons_begin < icons_end;
    }

    // The column of the first icon. The row always ends at the same place, and every kind of which the party owns
    // something adds an icon on its left side: with all eight kinds it begins 14 columns before the row of seven.
    int first_icon() const {
        return icons_begin;
    }

    // Does this pixel belong to an arrow, a letter or an icon, and not to the bar or to what lies behind it?
    bool is_part(int x, int y) const {
        const uint32_t pixel = pixel_at(screen, x, y);
        if (y >= upper_rim_row) {
            return has_other_colour(pixel, ground) && has_other_colour(pixel, rim);
        }
        if (y == 0 || x < chosen_begin || x >= chosen_end) {
            return false;
        }
        const std::vector<uint32_t>& colours = background[static_cast<size_t>(y - 1)];
        return std::find(colours.begin(), colours.end(), pixel) == colours.end();
    }

private:
    void find_first_icon() {
        for (int x = always_ground_x + 1; x < icons_end; ++x) {
            for (int y = first_bar_row; y < lower_rim_row; ++y) {
                if (is_part(x, y)) {
                    icons_begin = x;
                    return;
                }
            }
        }
    }

    // Only the chosen icon interrupts the upper rim.
    void find_chosen_icon() {
        for (int x = icons_begin; x < icons_end; ++x) {
            if (!is_part(x, upper_rim_row)) {
                continue;
            }
            if (chosen_end == 0) {
                chosen_begin = x;
            }
            chosen_end = x + 1;
        }
    }

    // Above the bar the room shows, in colours as warm as the icon's own. It is told apart by the rest of its row.
    void remember_background() {
        for (int y = 1; y < upper_rim_row; ++y) {
            std::vector<uint32_t>& colours = background[static_cast<size_t>(y - 1)];
            for (int x = 0; x < ds_width; ++x) {
                const uint32_t pixel = pixel_at(screen, x, y);
                const bool beside_icon = x < chosen_begin || x >= chosen_end;
                const bool is_new = std::find(colours.begin(), colours.end(), pixel) == colours.end();
                if (beside_icon && is_new) {
                    colours.push_back(pixel);
                }
            }
        }
    }

    const uint32_t* screen;
    uint32_t rim = 0;
    uint32_t ground = 0;
    int icons_begin = icons_end;
    int chosen_begin = 0;
    int chosen_end = 0;
    std::array<std::vector<uint32_t>, upper_rim_row - 1> background; // the colours of rows 1 and 2
};

} // namespace viewer_kind_bar
