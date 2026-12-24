#pragma once
// What stands in one of the game's message boxes. A text can hold more than letters: the sign of an element or of a
// button has colours of its own. A box has one flat ground colour, so everything that is not the ground belongs to the
// text. Copying a list of letter colours instead loses the signs.
#include "dev_window_layout.hpp"

#include <cstdint>

namespace viewer_box_content {

constexpr uint32_t blue_ground = 0x247d86; // hints, Help and questions on the unit pages
constexpr uint32_t red_ground = 0x963c2c;  // Help on the Shop's Item Info

inline bool is_in_blue_box(uint32_t pixel) {
    return (pixel & 0xffffff) != blue_ground;
}
inline bool is_in_red_box(uint32_t pixel) {
    return (pixel & 0xffffff) != red_ground;
}

// The found extent of a box's ground also holds the light line along its edge and the round corners. This is the part
// without them, where only text stands.
constexpr int edge = 1;
constexpr viewer_layout::Rect inside(viewer_layout::Rect box) {
    return {box.x + edge, box.y + edge, box.w - 2 * edge, box.h - 2 * edge};
}

} // namespace viewer_box_content
