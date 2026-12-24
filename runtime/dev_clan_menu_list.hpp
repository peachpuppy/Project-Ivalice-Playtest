#pragma once
// The Clan Menu's list of commands (Quest List, Loot, Laws ...) while it slides in from the left or out again.
//
// The game opens the page first and lets the list follow. The wide page does the same: it shows the clan's figures
// alone, and the list comes in with its words, as far as it is on the DS screen in the same picture. When a page opens,
// the list goes out in the same way first.
// Called by viewer_clan_transition::State for every way into the menu.
#include "dev_part_window.hpp"
#include "dev_window_clan.hpp"
#include <algorithm>
#include <vector>

namespace viewer_clan_list {
using Ram = viewer_parts::Ram;

// The kind of the part that owns the list; see dev_page_parts.hpp. Its own "way" stays 0, so the place of the
// list has to come from the window it draws in.
constexpr uint32_t list_part_kind = 0x020e21d8u;

// The list always has this place and height; its width follows the longest command the player has reached.
constexpr int list_y = 40;
constexpr int list_height = 146;
constexpr int widest_list = 116;

// The orange rim is the last but one column of the window.
constexpr int rim_from_right = 2;

struct Place {
    bool open = false; // the game has the list, on the screen or still outside
    bool leaving = false; // the list is on its way out, for one of its pages
    int x = 0;         // 0 at rest, negative while it is on its way
    int width = 0;

    int rest_edge() const { return width - rim_from_right; }
    bool on_screen() const { return (open || leaving) && x + width > 0; }
    bool on_its_way() const { return open && x < 0; }
};

inline Place read(const Ram& ram) {
    const viewer_parts::Part part = viewer_parts::find(ram, list_part_kind);
    const viewer_parts::PartWindow window = viewer_parts::window_of(ram, part.object);
    const Place place{part.up, !part.up, window.place.x, window.place.w};
    const bool is_the_list = window.exists && window.place.y == list_y && window.place.h == list_height &&
                             place.width > 0 && place.width <= widest_list &&
                             place.x <= 0 && place.x >= -place.width - 1;
    return is_the_list ? place : Place{};
}

// The lower screen with the list moved to its place at rest. What is still outside the screen stays plain ground,
// and that part of the panel is outside the card as well.
inline std::vector<uint32_t> screen_with_list_at_rest(const uint32_t* lower, const Place& place) {
    std::vector<uint32_t> screen(lower, lower + 256 * 192);
    for (int y = list_y; y < list_y + list_height; ++y) {
        for (int x = 0; x < place.width; ++x) {
            const int source_x = x + place.x;
            screen[y * 256 + x] = source_x >= 0 ? lower[y * 256 + source_x] : viewer_clan::home_list_ground;
        }
    }
    return screen;
}

// Moves the finished list of a page to the left by `distance` columns. It disappears behind the card's left rim.
inline void move_list_left(std::vector<uint32_t>& canvas, viewer_layout::Rect panel, int distance) {
    using viewer_clan::width;
    constexpr int inside_card = 9;

    const std::vector<uint32_t> page = canvas;
    std::vector<uint32_t> empty_card(canvas.size());
    viewer_clan::shell(empty_card);

    const int right = panel.x + panel.w;
    for (int y = panel.y; y < panel.y + panel.h; ++y) {
        for (int x = std::min(panel.x, inside_card); x < right; ++x) {
            const int source_x = x + distance;
            const bool shows_list = x >= inside_card && source_x >= panel.x && source_x < right;
            canvas[y * width + x] = shows_list ? page[y * width + source_x] : empty_card[y * width + x];
        }
    }
}
} // namespace viewer_clan_list
