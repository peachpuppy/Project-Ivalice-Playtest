#pragma once
// The dial in the upper left corner of the maps, and the region's name beside it. Called by dev_geometry.cpp.
//
// On the area map the dial is a ring with a round picture of the region, on two discs, with rain or snow in it. The
// big world map has the ring and a dark face. In 16:9 all of it moves to the new edge as one thing.
#include "dev_ui_card.hpp"

#include <algorithm>
#include <climits>
#include <cstdint>

namespace dev_ui {

// The dial lies at these depths. A few of its layers are a little farther back on some maps, but never as far as the
// map's drawing, which begins at 4,120,064.
constexpr int32_t badge_depth_min = 4000000;
constexpr int32_t badge_depth_max = 4100000;
constexpr int32_t badge_layer_depth_max = 4120000;
// The big world map and all that is behind it.
constexpr int32_t world_map_depth_min = 7000000;
// The region's name lies before the dial. How far depends on the area.
constexpr int32_t region_name_depth_min = 3500000;

constexpr int badge_corner = 47;      // the last column and row of the dial
constexpr int badge_max_x0 = 80;
constexpr int badge_ring_bottom = 43;
constexpr int badge_fall_max = 79;    // rain fades above this row

// Rain and snow fall out of the dial and fade below it. What begins in the ring belongs to it, however low it ends.
inline bool is_badge_weather(const Card& card, int32_t depth) {
    return depth >= badge_depth_min && depth < badge_depth_max && card.y0 <= badge_ring_bottom &&
           card.y1 <= badge_fall_max && card.x1 <= badge_corner;
}

inline bool is_region_badge(const Card& card, int32_t depth) {
    const bool is_part_of_dial =
        depth >= badge_depth_min && depth < badge_depth_max && card.y1 <= badge_corner && card.x0 <= badge_max_x0;
    return is_part_of_dial || is_badge_weather(card, depth);
}

// A layer farther back that lies wholly inside the box of the pieces already found. The map's drawing begins right of
// the dial and never fits in.
inline bool is_inside_badge(const Card& card, int32_t depth, const Card& badge) {
    return depth >= badge_depth_min && depth < badge_layer_depth_max && card.x0 >= badge.x0 && card.x1 <= badge.x1 &&
           card.y0 >= badge.y0 && card.y1 <= badge.y1;
}

// The dial moves by the whole extra width on both maps. The branches of its ring end in a straight cut just outside
// the DS screen, and so the wide picture's edge hides the cut as well. The dial stands still when the game changes the
// map.
inline int dial_shift(int extra) {
    return -extra;
}

constexpr int badge_name_gap = 7;  // columns between the ring and the name
constexpr int badge_name_drop = 4; // the name stands lower than on the DS, below the frame's bar

// Where the dial stands, read from the pieces that never move: ring and discs begin in the screen's first row, a drop
// of rain does not. Otherwise a flake of snow would push the name aside.
struct BadgePlace {
    Card box = empty_box;

    void add(const Card& card) {
        if (card.y0 <= 0) {
            add_to_box(box, card);
        }
    }

    int name_left(int extra) const {
        const bool has_ring = box.x1 != empty_box.x1;
        const int ring_right = has_ring ? box.x1 : 0;
        return ring_right + dial_shift(extra) + badge_name_gap;
    }
};

// A letter of the region's name: in the first row, at any column.
inline bool is_region_name_letter(const Card& card, int32_t depth) {
    return depth >= region_name_depth_min && depth < world_map_depth_min && card.y0 <= 1 && card.y1 <= 16;
}

// On the big map the ring and the face are known by their place alone. Their depth depends on what else is on the map,
// and nothing else is drawn wholly inside that corner.
inline bool is_in_dial_corner(const Card& card, int32_t depth) {
    const bool is_before_the_map = depth >= badge_depth_min && depth < world_map_depth_min;
    return is_before_the_map && card.x1 <= badge_corner && card.y1 <= badge_corner;
}

inline bool is_world_dial(const Card& card, int32_t depth) {
    const bool is_part_of_dial = depth >= badge_depth_min && depth < badge_layer_depth_max &&
                                 card.y1 <= badge_corner && card.x0 <= badge_max_x0;
    return is_part_of_dial || is_badge_weather(card, depth) || is_in_dial_corner(card, depth);
}

// For one picture the area map's frame is gone and its name is still there. The name moves as a whole then, and a
// letter is never taken for a part of the dial. `is_letter`: the piece is drawn from the strip of letters.
inline bool is_world_dial_piece(const Card& card, int32_t depth, bool is_letter) {
    return is_letter ? is_region_name_letter(card, depth) : is_world_dial(card, depth);
}

} // namespace dev_ui
