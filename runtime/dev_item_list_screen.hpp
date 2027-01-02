#pragma once
// Reads the two DS screens of the Item List: where its panels stand, what is dimmed, moving or covered by a message
// box. Called by all files of the page (dev_item_cards.hpp) and by other pages with the same message box.
#include "dev_element_sign.hpp"
#include "dev_jobs_table.hpp"
#include "dev_picture_limits.hpp"
#include "dev_shop_cards.hpp"
#include "dev_window_clan.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace viewer_item_cards {

// Lower-screen columns here are the game's own DS columns in the corrected 16:9 picture (runtime/
// dev_wide_clip.hpp, tools/prepare_dev_soft3d_source.py). The Item List's 3D-drawn panels, text, icons and
// room floor right of the screen centre arrive one column further right than in the old picture these
// cards were first measured on (EQUIPPED numbers 162 -> 163, scroll bar 228 -> 229, tab strip 129 -> 130);
// everything left of the centre stays. A copy that spans the centre now shows the DS columns the old
// picture squeezed out.
using viewer_clan::Rect;
using viewer_clan::width;
using Canvas = std::vector<uint32_t>;
using Screen = const uint32_t*;

// Colours of the game's Item List page.
constexpr uint32_t light_letter = 0xcfe7df;
constexpr uint32_t dark_outline = 0x1c243c; // round the letters
constexpr uint32_t message_ground = 0x247d86;
constexpr uint32_t panel_outline = 0x0c0c24;
constexpr uint32_t bar_outline = 0x140c0c; // of the bar with the categories and of the description
constexpr uint32_t dimmed_bar_outline = 0x080404;

// Places on the lower DS screen, for English. Other languages differ by a row or two.
constexpr int ds_width = 256;
constexpr int ds_pixels = ds_width * 192;
constexpr int list_rows = 4;

constexpr int ds_row_y(int row) { return 39 + 18 * row; }

constexpr int bar_rest_y = 20; // the lower rim of the bar with the categories, at rest
constexpr int description_top = 112;
constexpr int buttons_top = 176;

inline uint32_t pixel_at(Screen screen, int x, int y) { return picture_limits::ds_pixel(screen, x, y); }

inline bool is_letter(uint32_t pixel) { return pixel == dark_outline || pixel == light_letter; }

// The name of an item that is being moved: A picks it up, Up and Down carry it along, A puts it down. Its icon and
// numbers keep their colours.
inline bool is_moved_name(uint32_t pixel) { return pixel == 0x1c1400 || pixel == 0xcf7900; }

inline bool is_letter_or_sign(uint32_t pixel) { return is_letter(pixel) || viewer_element_sign::is_sign(pixel); }

inline bool is_name_letter(uint32_t pixel) { return is_letter(pixel) || is_moved_name(pixel); }

inline bool is_pointer(uint32_t pixel) {
    return pixel == 0xff8600 || pixel == 0xdf4500 || pixel == 0xffcf55 || pixel == 0xffffa6;
}

inline bool has_pixel(Screen screen, Rect area, bool (*is_wanted)(uint32_t)) {
    for (int y = area.y; y < area.y + area.h; ++y) {
        for (int x = area.x; x < area.x + area.w; ++x) {
            if (is_wanted(pixel_at(screen, x, y))) {
                return true;
            }
        }
    }
    return false;
}

using viewer_jobs_table::job_palette;
using viewer_jobs_table::JobPalette;

inline bool is_roster_floor(Screen lower) {
    return pixel_at(lower, 117, 164) == 0x517155 && pixel_at(lower, 152, 169) == 0x597d61 &&
           pixel_at(lower, 217, 160) == 0x517155;
}

inline bool is_roster(Screen upper, Screen lower) {
    // A roster has equipment and learned abilities on the upper plane, and
    // the floor where the item list footer would otherwise appear below.
    return viewer_shop::close_to(pixel_at(upper, 226, 46), 0x2c65be) &&
           viewer_shop::close_to(pixel_at(upper, 241, 132), 0x089e9e) && is_roster_floor(lower);
}

inline int find_list_slide(Screen lower) {
    // The translucent face changes color over each roster tile during the
    // slide. Its opaque outline and deep blue heading retain their geometry.
    // The heading is a band of ten rows, from y+3 on in English, y+2 in Spanish; of six from y+4 in French.
    for (int y = 23; y < 187; ++y) {
        if (pixel_at(lower, 30, y - 1) != panel_outline || pixel_at(lower, 90, y - 1) != panel_outline ||
            pixel_at(lower, 230, y - 1) != panel_outline) {
            continue;
        }
        if (pixel_at(lower, 30, y + 5) != 0x0c1c86 || pixel_at(lower, 90, y + 5) != 0x0c1c86) {
            continue;
        }
        if (viewer_shop::close_to(pixel_at(lower, 30, y), 0x71baeb, 26) &&
            viewer_shop::close_to(pixel_at(lower, 230, y), 0x71baeb, 26)) {
            return y - 23;
        }
    }
    return -1;
}

// Item Info comes in from the right and goes back there. Its colours are right ten columns before it is in place; read
// then, the numbers are cut. At rest its rim is on column 103.
inline bool is_info_edge_in_place(Screen lower) {
    return pixel_at(lower, 103, 80) == panel_outline && viewer_shop::close_to(pixel_at(lower, 104, 80), 0x34beff);
}

inline bool is_info_in_place(Screen lower) { return viewer_shop::item_info(lower) && is_info_edge_in_place(lower); }

inline bool is_description_in_place(Screen lower, int drop = 0, uint32_t rim_colour = bar_outline) {
    return pixel_at(lower, 5, 113 + drop) == rim_colour && pixel_at(lower, 127, 113 + drop) == rim_colour &&
           pixel_at(lower, 249, 113 + drop) == rim_colour;
}

// The page with its description where English has it: where the list panel is `rows_taller` rows taller, everything
// from the panel's end down to the (B) button moves up by as much. The button stands on row 173 in every language. The
// readers below then need one set of places.
inline void move_to_english_places(Canvas& page, int rows_taller) {
    if (rows_taller <= 0) {
        return;
    }
    constexpr int button_y = 173;
    std::copy(page.begin() + (110 + rows_taller) * 256, page.begin() + button_y * 256, page.begin() + 110 * 256);
    std::fill(page.begin() + (button_y - rows_taller) * 256, page.begin() + button_y * 256, 0);
}

// The bar with the categories comes in from above and rests with its lower rim on row 20 (dimmed for the hint:
// 0x080404). The hint's box is open before it rests: the rim is found left and right of the box, and `is_free_of_box`
// says that the box does not cover its middle, so that the bar can be copied.
inline bool is_rim_free_of_box(Screen lower, int rim_row, uint32_t rim_colour) {
    constexpr uint32_t icon_shadow = 0x000000; // the chosen icon stands higher than the others and throws it on the rim
    for (const int x : {64, 110, 127}) {
        const uint32_t pixel = pixel_at(lower, x, rim_row);
        if (pixel != rim_colour && pixel != icon_shadow) {
            return false;
        }
    }
    return true;
}

inline int find_bar_rim(Screen lower, bool* is_free_of_box = nullptr) {
    for (int y = bar_rest_y; y >= 4; --y) {
        for (uint32_t rim_colour : {dimmed_bar_outline, bar_outline}) {
            bool is_rim = true;
            for (int x : {24, 30, 225, 232}) {
                is_rim &= pixel_at(lower, x, y) == rim_colour;
            }
            if (!is_rim) {
                continue;
            }
            if (is_free_of_box) {
                *is_free_of_box = is_rim_free_of_box(lower, y, rim_colour);
            }
            return y;
        }
    }
    return -1;
}

// Where the bar and the description's panel are while the page comes in: the row of the bar's lower rim (20 at rest)
// and how many rows the panel is under its place (it rests up to two rows lower in some languages); -1: not there.
struct WayIn {
    int bar_rim_y = -1;
    int panel_rows_down = -1;
    bool is_dimmed = false;

    int words_rows_down() const { return std::max(0, panel_rows_down - 2); }

    bool is_moving() const { return bar_rim_y >= 0 && (bar_rim_y < bar_rest_y || words_rows_down() > 0); }
};

inline WayIn read_way_in(Screen lower) {
    WayIn way_in;
    way_in.bar_rim_y = find_bar_rim(lower);
    way_in.is_dimmed = way_in.bar_rim_y >= 0 && pixel_at(lower, 24, way_in.bar_rim_y) == dimmed_bar_outline;
    for (int y = 113; y < 176 && way_in.panel_rows_down < 0; ++y) {
        if (is_description_in_place(lower, y - 113, way_in.is_dimmed ? dimmed_bar_outline : bar_outline)) {
            way_in.panel_rows_down = y - 113;
        }
    }
    return way_in;
}

// How many rows lower the list's panel ends than in English, or -1. The panel is see-through: behind some units the
// roster shines through its last row in another shade (0x344582 where 0x203886 is expected). The outline under
// that row is opaque and stands still while the description still comes up from below.
inline int find_panel_growth(Screen lower, bool is_dimmed = false) {
    if (const int rows_taller = viewer_shop::item_list_drop(lower, is_dimmed ? 0x0c183c : 0x203886); rows_taller >= 0) {
        return rows_taller;
    }
    for (int rows_taller = 0; rows_taller <= 4; ++rows_taller) {
        bool is_outline = true;
        for (int x : {20, 64, 127, 230}) {
            is_outline &= pixel_at(lower, x, 111 + rows_taller) == (is_dimmed ? 0x040410u : 0x0c0c24u);
        }
        if (is_outline) {
            return rows_taller;
        }
    }
    return -1;
}

// The Item List at rest, for a page that memory says is its own: from the opaque outlines only, never from the face.
// No message box covers its heading.
inline bool is_list_at_rest(Screen lower) {
    const auto is_message_box = [&](int x, int y) {
        return pixel_at(lower, x, y) == message_ground;
    };
    const int rows_taller = find_panel_growth(lower);
    return find_list_slide(lower) == 0 && find_bar_rim(lower) == bar_rest_y && rows_taller >= 0 &&
           is_description_in_place(lower, rows_taller) && !is_message_box(70, 39) && !is_message_box(128, 30) &&
           viewer_shop::close_to(pixel_at(lower, 251, 12), 0xe7a634) &&
           viewer_shop::close_to(pixel_at(lower, 8, 12), 0) && viewer_shop::close_to(pixel_at(lower, 247, 12), 0);
}

inline bool is_row_uncovered(Screen lower, int row_y) {
    // The footer slides horizontally over the incoming list at native y=176.
    // Wait for the entire row (including its icon) to clear that foreground.
    return row_y >= 0 && row_y + 16 <= 176 && has_pixel(lower, {46, row_y, 109, 16}, is_name_letter) &&
           has_pixel(lower, {163, row_y, 65, 16}, [](uint32_t pixel) { return pixel == 0xcff7f7; });
}

inline int find_chosen_row(Screen lower) {
    for (int row = 0; row < list_rows; ++row) {
        if (has_pixel(lower, {19, ds_row_y(row), 11, 16}, is_pointer)) {
            return row;
        }
    }
    return -1;
}

inline Rect message_box(Screen lower) {
    // Hint, sort and ability help share the same message backing. Find its
    // extent instead of assuming that all localized messages have one width.
    bool has_box = false;
    for (int y = 8; y < 42 && !has_box; y += 4) {
        for (int x = 8; x < 252 && !has_box; x += 12) {
            has_box = pixel_at(lower, x, y) == message_ground;
        }
    }
    if (!has_box) {
        return {};
    }
    int left = 256, right = -1, top = 112, bottom = -1, box_pixels = 0;
    for (int y = 3; y < 112; ++y) {
        for (int x = 2; x < 254; ++x) {
            if (pixel_at(lower, x, y) == message_ground) {
                left = std::min(left, x);
                right = std::max(right, x);
                top = std::min(top, y);
                bottom = std::max(bottom, y);
                ++box_pixels;
            }
        }
    }
    return box_pixels > 500 && right - left > 50 && bottom - top > 12
               ? Rect{left, top, right - left + 1, bottom - top + 1}
               : Rect{};
}

inline bool has_message_text(Screen lower, Rect box) {
    int letter_pixels = 0, first_x = 256, last_x = -1;
    for (int y = box.y + 1; y < box.y + box.h - 1; ++y) {
        for (int x = box.x + 2; x < box.x + box.w - 2; ++x) {
            if (pixel_at(lower, x, y) == light_letter) {
                ++letter_pixels;
                first_x = std::min(first_x, x);
                last_x = std::max(last_x, x);
            }
        }
    }
    return letter_pixels >= 12 && last_x - first_x >= 12;
}

inline uint32_t undimmed(uint32_t pixel) {
    // The first native hint precedes every undimmed list. Only recover its
    // backing. The dialog itself always uses the original, untouched plane.
    switch (pixel & 0xffffffu) {
    case 0x0c101c: return 0x1c243c;
    case 0x5d6965: return 0xcfe7df;
    case 0x000c14: return 0x001c2c;
    case 0x5d7171: return 0xcff7f7;
    case 0x753c00: return 0xff8600;
    case 0x651c00: return 0xdf4500;
    case 0x755d24: return 0xffcf55;
    case 0x694d18: return 0xe7a634;
    case 0x2c1404: return 0x652c0c;
    case 0x1c3441: return 0x45758e;
    case 0x0c2430: return 0x1c556d;
    case 0x001820: return 0x00344d;
    case 0x75756d: return 0xffffef;
    case 0x1c5169: return 0x3caee7;
    case 0x081c24: return 0x143c55; // the scroll bar's track
    }
    auto undimmed_part = [](uint32_t value) {
        return std::min(255u, ((value & 255) * 255 + 58) / 117);
    };
    return (undimmed_part(pixel >> 16) << 16) | (undimmed_part(pixel >> 8) << 8) | undimmed_part(pixel);
}

} // namespace viewer_item_cards
