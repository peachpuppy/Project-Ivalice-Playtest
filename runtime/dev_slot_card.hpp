#pragma once
// One slot card of our page, made from the card of the DS page.
#include <algorithm>
#include <cstdint>

#include "dev_picture_limits.hpp"
#include "dev_slot_page_ink.hpp"
#include "dev_slot_page_state.hpp"
#include "dev_slot_sign.hpp"
#include "dev_window_clan.hpp"

namespace viewer_system_slots {

// Where the parts of a slot card stand on the DS screen. The labels have other widths in other languages.
struct Parts {
    int heading = 19; // SLOT 1
    int heading_w = 36;
    int difficulty = 62; // Normal
    int difficulty_w = 34;
    int icon[2]{30, 122}; // Clan Members / Quests Completed
};

// The difficulty follows the heading after a wide gap (10 columns or more; 7 at most inside the heading).
inline void find_heading(const uint32_t* src, int card_y, bool empty, Parts& found) {
    int first = -1;
    int last = -1;
    int next = -1;
    int end = -1;
    for (int x = 17; x < 164; ++x) {
        bool is_marked = false;
        for (int y = 39 + card_y; y < 50 + card_y && !is_marked; ++y) {
            const auto colour = pixel(src, x, y);
            is_marked = empty ? empty_heading_ink(colour) : header_ink(colour);
        }
        if (!is_marked) {
            continue;
        }
        if (first < 0) {
            first = x;
        }
        if (next < 0 && last >= 0 && x - last > 9) {
            next = x;
        }
        if (next < 0) {
            last = x;
        } else {
            end = x;
        }
    }
    if (first >= 0) {
        found.heading = std::max(17, first - 1);
        found.heading_w = last - found.heading + 2;
    }
    if (next >= 0) {
        found.difficulty = next - 1;
        found.difficulty_w = std::min(end - next + 3, 50);
    }
}

// Both icons have the cream fill; the second one is the sword.
inline void find_icons(const uint32_t* src, int card_y, Parts& found) {
    int icon_x[2]{-1, -1};
    for (int x = 30; x < 181 && icon_x[1] < 0; ++x) {
        for (int y = 74 + card_y; y < 89 + card_y; ++y) {
            if (pixel(src, x, y) == 0xe7e7ae) {
                if (icon_x[0] < 0) {
                    icon_x[0] = x;
                } else if (x > icon_x[0] + 40) {
                    icon_x[1] = x;
                }
                break;
            }
        }
    }
    if (icon_x[0] >= 0 && icon_x[1] >= 0) {
        found.icon[0] = icon_x[0] - 3;
        found.icon[1] = icon_x[1] - 4;
    }
}

inline Parts find_parts(const uint32_t* src, int card_y, bool empty) {
    Parts found;
    find_heading(src, card_y, empty, found);
    find_icons(src, card_y, found);
    return found;
}

// Our slot card, side by side with the other one.
constexpr int slot_card_y = 50;
constexpr int slot_card_width = 174;
constexpr int slot_card_height = 86;

// The DS page with the plain tab of the heading where the sign was.
inline Canvas page_without_sign(const Canvas& page, const Sign& sign, int card_y) {
    constexpr uint32_t tab_colour = 0x864534;
    Canvas plain = page;
    for (int y = sign.y0; y <= sign.y1; ++y) {
        for (int x = sign.x0; x <= sign.x1; ++x) {
            if (sign.at(x, y)) {
                plain[(card_y + y) * 256 + x] = tab_colour;
            }
        }
    }
    return plain;
}

inline void draw_card_ground(Canvas& canvas, int x, bool selected, bool empty) {
    using viewer_clan::rounded;
    constexpr int y = slot_card_y;
    constexpr int w = slot_card_width;
    constexpr int h = slot_card_height;
    rounded(canvas, x, y, w, h, 5, selected ? 0x693828 : 0xa47752);
    rounded(canvas, x + 1, y + 1, w - 2, h - 2, 4, selected ? 0xffb441 : 0xe0be85);
    rounded(canvas, x + 3, y + 3, w - 6, h - 6, 3, empty ? 0x4d3c34 : 0xbe653c);
    rounded(canvas, x + 4, y + 4, w - 8, 17, 2, empty ? 0x866d55 : 0xca8761);
}

// The dot of the chosen card at x, y on our page: how far each of its rows stands in from its sides.
constexpr int chosen_dot_size = 11;
constexpr int chosen_dot_inset[chosen_dot_size] = {3, 2, 1, 0, 0, 0, 0, 0, 1, 2, 3};

inline void copy_chosen_dot(const uint32_t* src, int card_y, Canvas& canvas, int x, int y) {
    for (int row = 0; row < chosen_dot_size; ++row) {
        const int inset = chosen_dot_inset[row];
        viewer_clan::copy(src, {{5 + inset, 35 + card_y + row, chosen_dot_size - 2 * inset, 1}, x + inset, y + row},
                          canvas);
    }
}

// The sign covers the game's dot. Ours: rings around its middle; on the right it runs into the card's gold edge.
inline void draw_chosen_dot(Canvas& canvas, int x, int y) {
    for (int row = 0; row < chosen_dot_size; ++row) {
        for (int column = chosen_dot_inset[row]; column < chosen_dot_size - chosen_dot_inset[row]; ++column) {
            const int across = 2 * column - 11;
            const int down = 2 * row - 9;
            const int distance_squared = across * across + down * down;
            if (distance_squared >= 146) {
                continue;
            }
            const bool is_rim = across > 0 && row < 10;
            canvas[(y + row) * viewer_clan::width + x + column] = distance_squared <= 10             ? 0xffefbe
                                                                  : distance_squared <= 18           ? 0xff9e0c
                                                                  : distance_squared <= 34           ? 0xff6500
                                                                  : is_rim || distance_squared <= 82 ? 0xff9e0c
                                                                  : distance_squared <= 98           ? 0xbe5d24
                                                                                                     : 0x141414;
        }
    }
}

// Over the card's upper edge, as on the DS: above the heading and clear of the dot, the star at the corner.
inline void draw_sign(const Canvas& page, const Sign& sign, int card_y, Canvas& canvas, int x) {
    const bool is_star = sign.x1 - sign.x0 < 24;
    const int left = is_star ? x - 6 : x + 23;
    const int top = slot_card_y - 4;
    for (int row = sign.y0; row <= sign.y1; ++row) {
        for (int column = sign.x0; column <= sign.x1; ++column) {
            if (sign.at(column, row)) {
                picture_limits::set_page_pixel(canvas, left + column - sign.x0, top + row - sign.y0,
                                               pixel(page.data(), column, card_y + row));
            }
        }
    }
}

inline void draw_empty_card(const uint32_t* src, const Parts& parts, int card_y, Canvas& canvas, int x) {
    copy_ink(src, canvas, {parts.heading, 39 + card_y, parts.heading_w, 11}, x + 23, slot_card_y + 7,
             empty_heading_ink);
    // Preserve the game's own centred "No data." glyphs at native size (107 wide in Spanish).
    copy_ink(src, canvas, {70, 58 + card_y, 117, 24}, x + (slot_card_width - 116) / 2, slot_card_y + 42,
             [](uint32_t colour) { return colour == 0x3c1c1c || colour == 0xdfd7cf; });
}

// Heading, difficulty, clan name and clock.
inline void draw_card_names(const uint32_t* src, const Parts& parts, int card_y, Canvas& canvas, int x) {
    constexpr int heading_y = slot_card_y + 7;
    constexpr int name_y = slot_card_y + 26;
    const int right = x + slot_card_width;
    copy_ink(src, canvas, {parts.heading, 39 + card_y, parts.heading_w, 11}, x + 23, heading_y, header_ink);
    // A long custom name may occupy the whole native name strip. Move the
    // clock into the header only when it would overlap the name.
    const bool has_long_name = find_ink(src, {95, 56 + card_y, 80, 15}, name_ink).w > 0;
    // Beside a longer heading there is no room for the difficulty and the clock: it then ends the name's row.
    const bool is_difficulty_below = has_long_name && parts.heading_w > 36;
    const int difficulty_x = is_difficulty_below ? right - 9 - parts.difficulty_w : has_long_name ? x + 60 : right - 46;
    copy_ink(src, canvas, {parts.difficulty, 38 + card_y, parts.difficulty_w, 12}, difficulty_x,
             is_difficulty_below ? name_y : heading_y, header_ink);
    copy_ink(src, canvas, {20, 56 + card_y, 155, 15}, x + 11, name_y, name_ink);
    copy_ink(src, canvas, {164, 38 + card_y, 75, 13}, right - 80, has_long_name ? heading_y : name_y, header_ink);
}

// Clan Members and Quests Completed, one below the other; on the DS they stand side by side.
inline void draw_card_numbers(const uint32_t* src, const Parts& parts, int card_y, Canvas& canvas, int x) {
    const auto number_ink = [](uint32_t colour) { return colour == 0xffffe7; };
    viewer_clan::rounded(canvas, x + 7, slot_card_y + 44, slot_card_width - 14, 38, 3, 0x8e342c);
    for (int row = 0; row < 2; ++row) {
        const bool is_quests = row == 1;
        const int left = parts.icon[row];
        const int native_y = 74 + card_y;
        const int y = slot_card_y + 47 + 17 * row;
        copy_ink(src, canvas, {left, native_y, is_quests ? 87 : 72, 15}, x + 13, y, stat_ink);
        const int start = is_quests ? 209 : left + 70;
        const int end = is_quests ? 238 : parts.icon[1] - 2;
        const Span number = find_ink(src, {start, native_y, end - start, 15}, number_ink);
        if (number.w) {
            const int width = number.x + number.w - start;
            copy_ink(src, canvas, {start, native_y, width, 15}, x + slot_card_width - 16 - width, y, number_ink);
        }
    }
}

inline void draw_slot(const State& state, Canvas& canvas, int slot, int x) {
    const bool selected = slot == state.selected;
    const bool empty = state.empty[slot];
    const int drop = card_drop(state.cards.data(), slot, selected, state.light);
    const int card_y = 70 * slot + drop;
    // Below a finished game's sign the heading's tab goes on: read every other part from a card without it.
    const Sign sign = find_sign(state.cards.data(), slot, drop, state.light);
    const Canvas plain = sign.found ? page_without_sign(state.cards, sign, card_y) : Canvas{};
    const uint32_t* src = sign.found ? plain.data() : state.cards.data();

    draw_card_ground(canvas, x, selected, empty);
    if (selected && sign.found) {
        draw_chosen_dot(canvas, x + 9, slot_card_y + 7);
    } else if (selected) {
        copy_chosen_dot(src, card_y, canvas, x + 9, slot_card_y + 7);
    }
    if (sign.found) {
        draw_sign(state.cards, sign, card_y, canvas, x);
    }
    const Parts parts = find_parts(src, card_y, empty);
    if (empty) {
        draw_empty_card(src, parts, card_y, canvas, x);
        return;
    }
    draw_card_names(src, parts, card_y, canvas, x);
    draw_card_numbers(src, parts, card_y, canvas, x);
}

inline void map_card_touches(Layout& hits, int slot, int x) {
    // Every point inside the rebuilt card maps into its original file row.
    for (int row = 0; row < 86; row += 40) {
        int rows = std::min(40, 86 - row);
        hits.map({37, 44 + 70 * slot, 174, rows}, x, 50 + row);
    }
}

} // namespace viewer_system_slots
