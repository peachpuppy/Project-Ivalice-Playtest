#pragma once
/* What the clan page consists of (dev_window_clan_page.hpp): the strip with the date and the Gil, the button and the
 * whole page. Where each of them stands and how it is drawn, in card pixels (384 x 216) from the DS clan sheet. */
#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>
#include "dev_window_clan.hpp"
#include "dev_window_game_fade.hpp"

namespace viewer_clan_page {

using viewer_clan::badge_h;
using viewer_clan::badge_width;
using viewer_clan::crest;
using viewer_clan::crest_ink;
using viewer_clan::disc_blue;
using viewer_clan::disc_r;
using viewer_clan::disc_x;
using viewer_clan::disc_y;
using viewer_clan::draw_badge;
using viewer_clan::DrawData;
using viewer_clan::height;
using viewer_clan::in_disc;
using viewer_clan::text_ink;
using viewer_clan::width;
using viewer_layout::Rect;
using Canvas = std::vector<uint32_t>;
constexpr uint32_t clear = 0xffffffffu; // see-through

// ---- where the strip and the button stand -------------------------------------------------------------------------
constexpr Rect page_rect{104, 21, 272, 190}; // below the game's X Main Menu tag, which ends in row 19
constexpr int edge_right = 372;              // the right edge of strip and button
constexpr int button_w = 46;
constexpr int button_h = 55;
constexpr int button_home_y = 40;
constexpr int button_min_y = 21; // under the Main Menu tag
constexpr int strip_h = 17;
constexpr int strip_two_h = 31; // with two lines

// The upper edge of the area map's location panel in card rows. It is rounded down the screen, so that no map shows
// between the panel and the strip.
inline int panel_row(int ds_top) {
    return (ds_top * height + 191) / 192;
}

inline int strip_y(int ds_top) {
    return panel_row(ds_top) - strip_h;
}

// The button keeps its place, but a tall location text pushes it up. Without room for it: -1.
inline int button_y(int ds_top) {
    const int y = std::min(button_home_y, strip_y(ds_top) - 2 - button_h);
    return y < button_min_y ? -1 : y;
}

struct Place {
    // The first rows, or -1: not there.
    int strip = -1;
    int button = -1;
    bool two_lines = false;        // the date over the Gil
    int button_right = edge_right; // the first column to the right of the button
};

inline Rect button_at(const Place& place) {
    return place.button < 0 ? Rect{} : Rect{place.button_right - button_w, place.button, button_w, button_h};
}

inline Place area_place(int ds_top) {
    return {strip_y(ds_top), button_y(ds_top), false};
}

// On the big world map the strip hangs under the Main Menu tag. In one line a long date with 9,999,999 Gil would reach
// column 187 and hide the player's hand there; in two lines it ends at 272. The button stands at the bottom right, one
// column beside the box with the region's description (columns 51 to 332). It keeps that place without the box and
// under the Main Menu: under the date it would cover the land in the far east.
constexpr int world_button = 157;
constexpr int world_button_right = 380;
constexpr Place world_place{20, world_button, true, world_button_right};
constexpr Place world_menu_place{-1, world_button, false, world_button_right};
// On other pages the button stands at the bottom right, above the Pub's Gil bar, whose first row is 201.
constexpr Place menu_place{-1, 142, false};

// The pages with the clan sheet on the DS upper screen. dev_window_clan_spots.hpp tells which one is on screen.
enum class Spot {
    none,
    area,
    world,
    menu,
    key,        // no free room for a button: L3 and J only
    world_menu, // the Main Menu over the big world map
};

constexpr bool is_map(Spot spot) {
    return spot == Spot::area || spot == Spot::world;
}

inline Place place_of(Spot spot, int panel_top) {
    switch (spot) {
    case Spot::area:
        return area_place(panel_top);
    case Spot::world:
        return world_place;
    case Spot::menu:
        return menu_place;
    case Spot::world_menu:
        return world_menu_place;
    default:
        return {};
    }
}

// Whether the X Main Menu tag stands in the upper right corner of the DS lower screen. We look at the right end of the
// free row over the label, the one under it, the tag's lower edge and the black line below. Every row between them can
// hold letters: the Spanish label ends in an l from row 1 down, the French one in a p down to row 13.
inline bool menu_tag(const uint32_t* lower, int light) {
    if (!lower) {
        return false;
    }
    for (const auto& [y, colour] :
         {std::pair<int, uint32_t>{0, 0xff961c}, {14, 0xff961c}, {15, 0xae5d14}, {16, 0x000000}}) {
        for (int x = 240; x < 256; ++x) {
            if (!viewer_hud::close_to(lower[y * 256 + x], lit(colour, light), 12)) {
                return false;
            }
        }
    }
    return true;
}

// ---- the strip ----------------------------------------------------------------------------------------------------
// The rows of the DS sheet with the Gil.
// The first row holds only the outline over "i" and "l" of the French and Spanish mark ("gils", "guiles").
constexpr int gil_top = 155;
constexpr int gil_rows = 12;

// The columns of the Gil on the DS sheet, with their "Gil" mark.
struct Gil {
    int x0 = 256;
    int x1 = -1;

    int width() const { return x1 - x0 + 1; }
};

inline bool gil_ink(uint32_t pixel) {
    const uint32_t colour = pixel & 0xffffffu;
    return colour == 0x491810u || colour == 0x188259u; // the digits, the mark
}

inline Gil gil_bounds(const uint32_t* upper) {
    Gil gil;
    for (int y = gil_top; y < gil_top + gil_rows; ++y) {
        for (int x = 160; x < 256; ++x) {
            if (gil_ink(upper[y * 256 + x])) {
                gil.x0 = std::min(gil.x0, x);
                gil.x1 = std::max(gil.x1, x);
            }
        }
    }
    return gil;
}

struct Strip {
    Rect box{};
    Rect date{}; // on the DS sheet
    Gil gil;
    bool two_lines = false;
};

// Without a box if the date or the Gil cannot be read for sure.
inline Strip strip_layout(const uint32_t* upper, Place place) {
    constexpr int border = 8;
    constexpr int gap = 12;
    Strip strip;
    if (place.strip < 0) {
        return strip;
    }
    strip.date = viewer_clan::calendar_ink(upper, viewer_clan::calendar_date_area, false);
    strip.gil = gil_bounds(upper);
    if (!strip.date.w || strip.gil.x1 < strip.gil.x0) {
        return strip;
    }
    const int text_w =
        place.two_lines ? std::max(strip.date.w, strip.gil.width()) : strip.date.w + gap + strip.gil.width();
    const int box_w = border + text_w + border;
    strip.box = {edge_right - box_w, place.strip, box_w, place.two_lines ? strip_two_h : strip_h};
    strip.two_lines = place.two_lines;
    return strip;
}

inline void paper_plate(Canvas& canvas, Rect rect, int radius) {
    using viewer_clan::rounded;
    rounded(canvas, rect.x, rect.y, rect.w, rect.h, radius, 0x91623e);
    rounded(canvas, rect.x + 1, rect.y + 1, rect.w - 2, rect.h - 2, radius - 1, 0xf2d394);
    rounded(canvas, rect.x + 2, rect.y + 2, rect.w - 4, rect.h - 4, radius - 1, 0xe8cc90);
}

inline void draw_gil(const uint32_t* upper, Canvas& canvas, const Gil& gil, int left, int top) {
    constexpr uint32_t mark_light = 0xc3d392u; // inside the "Gil" mark
    for (int row = 0; row < gil_rows; ++row) {
        for (int x = gil.x0; x <= gil.x1; ++x) {
            const uint32_t pixel = upper[(gil_top + row) * 256 + x] & 0xffffffu;
            if (gil_ink(pixel) || pixel == mark_light) {
                canvas[static_cast<size_t>(top + row) * width + left + x - gil.x0] = pixel;
            }
        }
    }
}

// The strip has a lower rim as the button has, but only from row `rim_from` on: on the area map it stands on the panel.
inline void draw_strip(const uint32_t* upper, Canvas& canvas, const Strip& strip, int rim_from = 0) {
    const Rect& box = strip.box;
    for (int y = 2; y > 0; --y) {
        if (box.y + box.h + y <= rim_from) {
            viewer_clan::rounded(canvas, box.x, box.y + y, box.w, box.h, 4, 0x795637);
        }
    }
    paper_plate(canvas, box, 4);
    if (strip.two_lines) {
        // Both lines end in the same column.
        const int right = box.x + box.w - 8;
        viewer_clan::calendar_line(upper, canvas, strip.date, right - strip.date.w, box.y + 4, false);
        draw_gil(upper, canvas, strip.gil, right - strip.gil.width(), box.y + 16);
        return;
    }
    const int gil_x = box.x + 8 + strip.date.w + 12;
    viewer_clan::calendar_line(upper, canvas, strip.date, box.x + 8, box.y + 3, false);
    viewer_clan::band(canvas, gil_x - 7, box.y + 7, 2, 2, 0xb98e53);
    draw_gil(upper, canvas, strip.gil, gil_x, box.y + 2);
}

inline void draw_button(const uint32_t* upper, Canvas& canvas, const Rect& rect) {
    if (!rect.w) {
        return;
    }
    viewer_clan::rounded(canvas, rect.x, rect.y + 2, rect.w, rect.h, 5, 0x795637);
    paper_plate(canvas, rect, 5);
    crest(upper, canvas, rect.x + 5, rect.y + 4);
}

// ---- the page -----------------------------------------------------------------------------------------------------
// How to close the page, on the page itself: "L3 Close". It is the cards' orange pill with the key on a white cap
// (dev_shop_cards.hpp, action), at the foot of the statistics.
constexpr const char* hint_key = "L3";
constexpr int hint_right = page_rect.x + 158;
constexpr int hint_y = page_rect.y + 153;
constexpr int hint_h = 16;

inline int text_width(const DrawData& data, const char* text) {
    if (!data.assets || !data.assets->font.ok()) {
        return 0;
    }
    const auto& font = data.assets->font;
    int columns = 0;
    while (*text) {
        columns += font.advance(font.index(viewer_law::codepoint(*text)));
        ++text;
    }
    return columns;
}

// `left`: the first free column. If a date stands there (clan_dates), only the key may have room.
inline Rect hint_rect(const DrawData& data, int left) {
    const int word_w = text_width(data, data.word(viewer_words::back, "Close"));
    if (!text_ink(data, hint_key).w) {
        return {};
    }
    const int key_only = badge_width(data, hint_key) + 10;
    const int with_word = key_only + word_w + 2;
    const int hint_w = hint_right - with_word >= left ? with_word : key_only;
    return {hint_right - hint_w, hint_y, hint_w, hint_h};
}

inline void draw_hint(Canvas& canvas, const DrawData& data, int left) {
    using viewer_clan::rounded;
    constexpr uint32_t fill = 0xe7a634;
    const Rect rect = hint_rect(data, left);
    if (!rect.w) {
        return;
    }
    rounded(canvas, rect.x, rect.y, rect.w, 16, 6, 0x652c0c);
    rounded(canvas, rect.x + 1, rect.y + 1, rect.w - 2, 14, 5, 0xffcf55);
    rounded(canvas, rect.x + 2, rect.y + 2, rect.w - 4, 12, 4, fill);
    const int key_w = badge_width(data, hint_key);
    draw_badge(canvas, data, rect.x + 5, rect.y + 2, hint_key);
    const bool has_word = rect.w > key_w + 10;
    if (has_word) {
        viewer_clan::label(canvas, data, rect.x + 5 + key_w + 3, rect.y, data.word(viewer_words::back, "Close"), fill,
                           0xcf8e3c, 0x382818);
    }
}

inline void draw_page(const uint32_t* upper, Canvas& canvas, const DrawData& data) {
    using namespace viewer_clan;
    const Rect rect = page_rect;
    const int bottom = rect.y + rect.h;
    // The parts keep their distances from Clan Home, where the sheet starts at column 98 and row 17.
    const int from_home_x = rect.x - 98;
    const int from_home_y = rect.y - 17;
    rounded(canvas, rect.x, rect.y + 2, rect.w, rect.h, 7, 0x795637);
    card(canvas, rect.x, rect.y, rect.w, rect.h);
    rounded(canvas, rect.x + 4, rect.y + 4, rect.w - 8, 24, 5, 0x813e2c);
    band(canvas, rect.x + 9, rect.y + 26, rect.w - 18, 1, 0xb77b48);
    band(canvas, rect.x + 10, bottom - 21, rect.w - 20, 1, 0xc39f66);
    band(canvas, rect.x + 10, bottom - 20, rect.w - 20, 1, 0xf2dca1);
    band(canvas, 259 + from_home_x, rect.y + 31, 1, 130, 0xb98e53);
    clan_block(upper, canvas, from_home_x, from_home_y);
    crest(upper, canvas, 104 + from_home_x, 15 + from_home_y);
    const Rect date = calendar_ink(upper, calendar_date_area, false);
    const int left = rect.x + 10;
    const bool is_date_moved_up = clan_dates(upper, canvas, data, left, rect.x + rect.w - 10, bottom);
    draw_hint(canvas, data, is_date_moved_up ? left + date.w + 3 : left);
}

} // namespace viewer_clan_page
