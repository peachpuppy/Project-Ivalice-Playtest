#pragma once
// Tests on the DS screens for the game's blue page about a unit or an item: is it there, how bright is it, is it
// another page with the same colours. Used by the tracker and by our pages.
#include "dev_window_shop.hpp"
#include <algorithm>
#include <cstdint>

namespace viewer_fitting_room {

// Three points of the blue page about a unit or an item, in full light. The first is in the top row, above the unit's
// name: a long name covers the places farther down.
struct ScreenPoint {
    int x, y;
    uint32_t colour;
};

constexpr ScreenPoint page_points[3] = {{60, 0, 0x0082a2}, {200, 4, 0x00598a}, {128, 20, 0x002830}};
constexpr int full_page_light = 256;

inline uint32_t with_light(uint32_t colour, int light) {
    uint32_t darker = 0;
    for (int shift = 0; shift < 24; shift += 8) {
        darker |= ((colour >> shift) & 255) * static_cast<uint32_t>(light) / full_page_light << shift;
    }
    return darker;
}

inline int matching_page_points(const uint32_t* upper, int light, int tolerance) {
    int count = 0;
    for (const ScreenPoint& point : page_points) {
        const uint32_t pixel = viewer_shop::px(upper, point.x, point.y);
        count += viewer_shop::close_to(pixel, with_light(point.colour, light), tolerance);
    }
    return count;
}

// The game darkens every colour alike, so the light of the page follows from the blue of one point.
inline int light_at(const uint32_t* upper, const ScreenPoint& point) {
    const int blue = static_cast<int>(viewer_shop::px(upper, point.x, point.y) & 255);
    const int full_blue = static_cast<int>(point.colour & 255);
    return std::min(full_page_light, (blue * full_page_light + full_blue / 2) / full_blue);
}

inline bool info_top(const uint32_t* upper) { return upper && matching_page_points(upper, full_page_light, 12) == 3; }

// The light of the page while the game fades it in or out, 0 to 256; 0 = not this page.
inline int info_level(const uint32_t* upper) {
    constexpr int darkest_level = 16;
    if (!upper) {
        return 0;
    }
    const int light = light_at(upper, page_points[0]);
    return light >= darkest_level && matching_page_points(upper, light, 14) == 3 ? light : 0;
}

// The same where the page is already known to be this one. The game lets a gleam run along the title bar, and for a
// picture it covers one of the three points: two that agree are enough here, where info_level would say "no page".
// Almost black, the jobs table has the same colours, so the last few levels do not count.
inline int info_light(const uint32_t* upper) {
    constexpr int darkest_sure_level = 32;
    if (!upper) {
        return 0;
    }
    for (int i = 0; i < 2; ++i) {
        const int light = light_at(upper, page_points[i]);
        if (light >= darkest_sure_level && matching_page_points(upper, light, 8) >= 2) {
            return light;
        }
    }
    return 0;
}

// Set Abilities has the same blue page, but with a list of abilities. Tested are the arrows of the category, the frame
// of the list and the line under ABILITIES; no names and no marks.
inline bool abilities_top(const uint32_t* upper) {
    using viewer_shop::close_to;
    using viewer_shop::px;
    return upper && close_to(px(upper, 223, 55), 0x101008) && close_to(px(upper, 247, 56), 0x101008) &&
           close_to(px(upper, 24, 75), 0x182038) && close_to(px(upper, 52, 75), 0x08b2b2) &&
           close_to(px(upper, 75, 77), 0x08b2b2) && close_to(px(upper, 29, 98), 0x182038);
}

// The black between two pages.
inline bool dark(const uint32_t* screen) {
    if (!screen) {
        return false;
    }
    for (int y = 8; y < 192; y += 16) {
        for (int x = 8; x < 256; x += 16) {
            const uint32_t pixel = viewer_shop::px(screen, x, y);
            if (((pixel >> 16) & 255) > 24 || ((pixel >> 8) & 255) > 24 || (pixel & 255) > 24) {
                return false;
            }
        }
    }
    return true;
}

// The game's orange tabs at the right edge of the lower screen.
constexpr uint32_t c_tab_edge = 0x652c0c, c_tab_light = 0xffcf55, c_tab_body = 0xe7a634, c_tab_shade = 0xae5d14,
                   c_tab_black = 0x000000;

// The tab "(X) Item List" is at the bottom. Three columns are tested near its right end, and its middle only at the
// very end: a long word (Spanish) reaches almost that far.
inline bool x_tab_at_bottom(const uint32_t* lower) {
    using viewer_shop::close_to;
    using viewer_shop::px;
    if (!lower) {
        return false;
    }
    for (int x : {236, 246, 254}) {
        if (!close_to(px(lower, x, 177), c_tab_edge, 8) || !close_to(px(lower, x, 178), c_tab_light, 8) ||
            !close_to(px(lower, x, 189), c_tab_shade, 8) || !close_to(px(lower, x, 190), c_tab_black, 8)) {
            return false;
        }
    }
    return close_to(px(lower, 254, 182), c_tab_body, 8);
}

} // namespace viewer_fitting_room
