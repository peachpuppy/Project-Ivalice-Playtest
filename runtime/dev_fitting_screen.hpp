#pragma once
// What the DS screens and the game's memory say about the Fitting Room: which page is up, whether its panels are in
// their places, and where the cursor and the buttons stand. Called by all files of the page (dev_fitting_cards.hpp).
#include "dev_fitting_slots.hpp"
#include "dev_item_cards.hpp"
#include "dev_shop_cards.hpp"
#include "dev_window_fitting.hpp"
#include <algorithm>
#include <cstdint>
#include <unordered_map>

namespace viewer_fitting_cards {

// Lower-screen columns here are the game's own DS columns in the corrected 16:9 picture (runtime/
// dev_wide_clip.hpp, tools/prepare_dev_soft3d_source.py). The room's 3D-drawn panels, text and sprites right
// of the screen centre arrive one column further right than in the old picture these cards were first
// measured on (TOTAL bar edge 239 -> 240, slot names 158 -> 159); everything left of the centre stays.
// A copy that spans the centre now shows the DS columns the old picture had squeezed out.
using viewer_clan::DrawData;
using viewer_clan::Layout;
using viewer_fitting_room::Step;
using viewer_fitting_room::Tracker;
using viewer_fitting_slots::SlotsPanel;
using viewer_layout::Rect;
using viewer_shop::px;
using viewer_shop_cards::Canvas;
constexpr int width = viewer_clan::width, height = viewer_clan::height;
constexpr int buttons_y = 184;
// Our card.
constexpr uint32_t panel_colour = 0xa55d3f, heading_band_colour = 0x75412f, chosen_row_colour = 0xcd7446;
constexpr uint32_t rule_colour = 0xc39f66;
// The DS screens. The keys of the buttons have the white face, "Item Info" and Back have the yellow rim.
constexpr uint32_t light_letter = 0xcfe7df, letter_outline = 0x1c243c;
constexpr uint32_t slots_blue = 0x3c6dd7; // the panel with the unit's items
constexpr uint32_t key_face = 0xffffef, button_rim = 0xffcf55;

inline bool is_letter(uint32_t pixel) {
    return pixel == light_letter || pixel == letter_outline || viewer_shop_cards::lettering(pixel);
}

inline bool is_dimmed_letter(uint32_t pixel) {
    return pixel == 0x65716d || pixel == 0x0c101c || pixel == 0x6d6965 || pixel == 0x1c0c0c;
}

// Also while the help covers the upper rows.
inline bool has_edge_of_slots(const SlotsPanel& panel) {
    return panel.pixel(131, 81) == 0x0c0c24 && panel.pixel(132, 81) == 0x34beff;
}

inline bool is_slots_page(const SlotsPanel& panel) {
    const uint32_t* lower = panel.screen();
    // Panel edge at its DS columns 131/132 (130/131 in the 16:9 picture before the
    // centre-column fix); the interior samples are clear of the edge.
    return has_edge_of_slots(panel) && panel.pixel(133, 28) == slots_blue && px(lower, 235, 10) == slots_blue &&
           !viewer_fitting_slots::is_letter(
               px(lower, 252, 97)); // in the row of the last slot: the cursor's bar may lie there
}

inline bool has_item_sheet(const uint32_t* upper) {
    return px(upper, 220, 46) == 0x000830 && px(upper, 132, 137) == 0x69bafb && px(upper, 135, 137) == 0x41389a;
}

// The inventory chooser and roster have identical blue header colours. These
// are the two stationary panel rims on the roster, plus its settled Back pill.
inline bool is_roster_at_rest(const uint32_t* upper, const uint32_t* lower) {
    return px(upper, 220, 6) == 0x000830 && px(upper, 135, 46) == 0x69bafb && px(upper, 220, 94) == 0x000830 &&
           px(upper, 220, 95) == 0x38f3fb && px(lower, 250, 0) == 0x652c0c && px(lower, 250, 1) == button_rim &&
           px(lower, 230, 8) == 0;
}

// The DS master fade rounds each six-bit colour component to one of 16
// brightness steps before expanding it into the host frame.
inline uint32_t native_fade(uint32_t pixel, int light) {
    uint32_t faded = 0;
    for (int shift : {0, 8, 16}) {
        const uint32_t part = ((((pixel >> shift) & 255u) >> 2) * light + 8) >> 4;
        faded |= ((part << 2) | (part >> 4)) << shift;
    }
    return faded;
}

struct RosterLight {
    int upper = 0, lower = 0;
};

inline RosterLight read_roster_light(const uint32_t* upper, const uint32_t* lower) {
    if (is_roster_at_rest(upper, lower)) {
        return {16, 16};
    }
    RosterLight light;
    const auto upper_rim = px(upper, 135, 46), lower_rim = px(lower, 250, 1);
    for (int level = 1; level <= 16; ++level) {
        if (upper_rim == native_fade(0x69bafb, level) && px(upper, 220, 6) == native_fade(0x000830, level) &&
            px(upper, 220, 94) == native_fade(0x000830, level) && px(upper, 220, 95) == native_fade(0x38f3fb, level)) {
            light.upper = level;
        }
        if (lower_rim == native_fade(button_rim, level) && px(lower, 250, 0) == native_fade(0x652c0c, level) &&
            px(lower, 230, 8) == 0) {
            light.lower = level;
        }
    }
    // The Back pill enters from the right *after* the room begins lighting up.
    // Until it settles, measure the two-tone floor, which stays put behind it.
    if (light.upper && !light.lower) {
        for (int level = 1; level < 16; ++level) {
            if (px(lower, 4, 4) == native_fade(0xaeb67d, level) && px(lower, 20, 4) == native_fade(0x929a69, level) &&
                px(lower, 4, 34) == native_fade(0x869265, level) && px(lower, 20, 84) == native_fade(0x718661, level)) {
                light.lower = level;
                break;
            }
        }
    }
    return light;
}

inline const uint32_t* undimmed_roster(const uint32_t* screen, int light, Canvas& undimmed) {
    if (light == 16) {
        return screen;
    }
    // Draw the card at full strength once; avoid dimming the player's glyph
    // or sprite twice. Restore the known roster UI inks exactly where possible.
    std::unordered_map<uint32_t, uint32_t> colours;
    for (uint32_t part : {0x0u,      0xcbe3dbu, 0x182038u, 0x3071dbu, 0x1859bau, 0x61fbfbu, 0x652c0cu, 0xffcf55u,
                          0xc75d24u, 0x551400u, 0xcf6d55u, 0x9e3424u, 0xffe7a6u, 0xffefbeu, 0xffffe7u, 0xffffefu,
                          0x6d6d5du, 0xaeae96u, 0xae5d14u, 0x7d2c14u, 0xdf7d14u, 0xbe6514u, 0x247d86u, 0x75dfd7u}) {
        colours.try_emplace(native_fade(part, light), part);
    }
    undimmed.resize(256 * 192);
    for (size_t place = 0; place < undimmed.size(); ++place) {
        const uint32_t pixel = screen[place] & 0xffffffu;
        auto [found, inserted] = colours.try_emplace(pixel, 0);
        if (inserted) {
            for (int shift : {0, 8, 16}) {
                const uint32_t part = std::min(63u, (((pixel >> shift) & 255u) / 4 * 16 + light / 2) / light);
                found->second |= ((part << 2) | (part >> 4)) << shift;
            }
        }
        undimmed[place] = found->second;
    }
    return undimmed.data();
}

inline bool has_rest_of_message(const uint32_t* lower) {
    // Remnants of the retracting welcome can be only a few pixels tall,
    // below the threshold for a real message. It overlaps the room crop.
    for (int y = 4; y < 100; ++y) {
        for (int x = 100; x < 248; x += 4) {
            const uint32_t pixel = px(lower, x, y);
            if ((pixel == 0x247d86 || pixel == 0x75dfd7) && px(lower, x + 1, y) == pixel &&
                px(lower, x + 2, y) == pixel) {
                return true;
            }
        }
    }
    return false;
}

inline bool screen_black(const uint32_t* screen) {
    return std::all_of(screen, screen + 256 * 192, [](uint32_t pixel) { return (pixel & 0xffffffu) == 0; });
}

// No sample of the screen is lighter than `light`.
inline bool is_darker_than(const uint32_t* screen, int light) {
    for (int y = 4; y < 192; y += 8) {
        for (int x = 4; x < 256; x += 8) {
            const uint32_t pixel = px(screen, x, y);
            if (static_cast<int>(std::max({pixel >> 16, (pixel >> 8) & 255, pixel & 255})) > light) {
                return false;
            }
        }
    }
    return true;
}

// The French list stands two rows lower than the English and the Spanish one. Told by the small square before an item:
// its first row is 25+16*i, or two more. The row under the cursor has the cursor there instead and tells nothing.
inline int find_slots_drop(const SlotsPanel& panel) {
    for (int slot = 0; slot < 5; ++slot) {
        for (const int drop : {0, 2}) {
            if (panel.pixel(138, 25 + 16 * slot + drop) != slots_blue &&
                panel.pixel(138, 24 + 16 * slot + drop) == slots_blue) {
                return drop;
            }
        }
    }
    return 0;
}

inline int find_slot_cursor(const SlotsPanel& panel) {
    const int drop = find_slots_drop(panel);
    for (int slot = 0; slot < 6; slot++) {
        const int y = 17 + 16 * slot + drop;
        for (int row = 0; row < 17; row++) {
            for (int x = 132; x < 145; x++) {
                auto pixel = panel.pixel(x, y + row);
                if (pixel == button_rim || pixel == 0xffdb71) {
                    return slot;
                }
            }
        }
    }
    return -1;
}

// The upper sheet with the item's abilities is still on its way: their icons and AP gauges come from it.
inline bool is_item_sheet_coming(const uint32_t* upper, int slot, const Tracker& tracker) {
    return tracker.shown.ok && tracker.shown.ability_count && !has_item_sheet(upper) &&
           viewer_fitting_slots::has_item(tracker.unit, slot);
}

// The game draws an AP gauge (frame and fill) on rows 14..16 under an ability it is teaching this job;
// otherwise those rows are the sheet's plain teal.
inline bool has_gauge(const uint32_t* upper, int name_y) {
    int ink = 0;
    for (int y = name_y + 14; y < name_y + 17; ++y) {
        for (int x = 150; x < 220; ++x) {
            const uint32_t pixel = px(upper, x, y);
            ink += pixel != 0x08b2b2 && pixel != 0x30c39a;
        }
    }
    return ink >= 40;
}

// The unit has mastered the ability: "* MASTER" stands under the name, in the place of the gauge but ten rows high.
inline bool has_master_mark(const uint32_t* upper, int name_y) {
    constexpr uint32_t gold = 0xfbaa28; // no gauge has it
    constexpr int fewest_pixels = 20;
    int count = 0;
    for (int y = name_y + 14; y < name_y + 24; ++y) {
        for (int x = 150; x < 220; ++x) {
            count += px(upper, x, y) == gold;
        }
    }
    return count >= fewest_pixels;
}

// The first column of a native button's round key at row y, from column `from` on; -1: none there.
inline int find_button_key(const uint32_t* lower, int from, int last_x, int y) {
    for (int x = from; x <= last_x && x + 16 < 256; ++x) {
        const uint32_t face = px(lower, x + 2, y + 5);
        if (px(lower, x, y + 5) == 0 && px(lower, x + 11, y + 5) == 0 && px(lower, x + 5, y) == 0 && face &&
            px(lower, x + 9, y + 5) == face && px(lower, x + 6, y + 1) == face) {
            return x;
        }
    }
    return -1;
}

// A native button's picture: from its round key to its word's last letter. `english`: the fixed place the English page
// is copied from. Other words begin elsewhere and have other lengths.
inline Rect find_button(const uint32_t* lower, Rect english, bool measure) {
    if (!measure) {
        return english;
    }
    const int x = find_button_key(lower, english.x, english.x + 40, english.y);
    if (x < 0) {
        return english;
    }
    const int word_width = viewer_shop_cards::word_width(lower, x + 12, english.y, english.h, [](uint32_t pixel) {
        return is_letter(pixel) || is_dimmed_letter(pixel);
    });
    return word_width > 3 ? Rect{x, english.y, 12 + word_width, english.h} : english;
}

// The two buttons over the unit's items slide in from the right, on entry and after the help text. The upper one's key
// comes to rest at column 157 in English and 167 in French and Spanish.
inline bool are_slot_buttons_moving(const uint32_t* lower, bool english) {
    const int rest = english ? 157 : 167;
    return find_button_key(lower, rest, 239, 129) > rest;
}

inline bool has_stock_name(const uint32_t* lower, int ds_y) {
    for (int row = 0; row < 15; ++row) {
        for (int x = 29; x < 92; ++x) {
            if (is_letter(px(lower, x, ds_y + row)) || is_dimmed_letter(px(lower, x, ds_y + row))) {
                return true;
            }
        }
    }
    return false;
}

// The descriptor can move down to make room for up to six complete native rows.
// A card with room for four always follows the native highlighted row.
struct StockWindow {
    int native = 0, count = 0, first = 0, selected = -1;

    StockWindow(const uint32_t* lower, int total, int capacity = 4) {
        native = std::clamp((total - viewer_shop::list_icon_y) / viewer_shop::list_row_h, 0, viewer_shop::list_rows);
        count = std::min(capacity, native);
        for (int n = 0; n < native; ++n) {
            if (viewer_shop_cards::row_selected(lower, 37 + 17 * n)) {
                selected = n;
            }
        }
        first = std::clamp(selected - count + 1, 0, native - count);
    }

    int source(int j) const { return viewer_shop::list_icon_y + (j + first) * viewer_shop::list_row_h; }
};

inline bool is_row_letter(uint32_t pixel) { return is_letter(pixel) || is_dimmed_letter(pixel); }

inline int find_total_y(const uint32_t* lower) {
    for (int y = 90; y < 156; ++y) {
        if (px(lower, 240, y) == 0xc75d24 && viewer_shop_cards::currency_at(lower, y + 2, y + 7)) {
            return y;
        }
    }
    return -1;
}

// When a list opens, the game slides its panel up into place, and the panel with the description on its own, for about
// six pictures; the TOTAL bar stands still. Copied from moving panels, rows and words would be cut. Both are in place
// when the band with the headings begins at row 25 and the description's panel six rows below TOTAL.
inline bool is_list_in_place(const uint32_t* lower, int total) {
    return total >= 0 && px(lower, 60, 24) != 0x4d1c1c && px(lower, 60, 25) == 0x4d1c1c &&
           px(lower, 201, 25) == 0x4d1c1c && px(lower, 4, total + 6) == 0x24241c &&
           px(lower, 4, total + 8) == 0x000000 && px(lower, 4, total + 9) == 0x965134;
}

// Does the Fitting Room have the screens? `visiting`: it had them in the picture before, or in the saved one.
inline bool guest_owner(const uint8_t* ram, bool visiting = false, const uint32_t* upper = nullptr,
                        const uint32_t* lower = nullptr) {
    const viewer_shop::Ram memory{ram};
    const uint32_t step = memory.u32(viewer_fitting_room::fitting_room_step_addr);
    if (!ram || memory.u32(viewer_fitting_room::fitting_room_flag_addr) != 1 || step > 2) {
        return false;
    }
    const uint32_t unit = memory.u32(viewer_fitting_room::unit_ptr_addr);
    // The eligible-jobs widget deliberately clears the unit pointer for its
    // whole lifetime. The room and the stock chooser still own this visit.
    if (!unit && step == 1) {
        // A state from before v0.4.10 does not say that it was saved here; then the list and the table tell. The list's
        // frame does not: the room shines through it, and it has other colours in every town.
        return visiting || (upper && lower && is_list_in_place(lower, find_total_y(lower)) &&
                            viewer_item_cards::job_palette(upper).light > 0);
    }
    return viewer_fitting_room::record_ok(memory, unit) && viewer_fitting_room::read_unit(memory, unit).ok;
}

} // namespace viewer_fitting_cards
