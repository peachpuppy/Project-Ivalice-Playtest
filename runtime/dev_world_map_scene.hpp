#pragma once
// The big world map: which pieces belong to it, and how far it has to move so that 16:9 shows no empty side. Called by
// dev_geometry.cpp.
//
// Behind the map's picture lies a plain backing, drawn from the last eight columns of the same texture. Places in a
// texture count in sixteenths of a column.
#include "dev_area_map_frame.hpp"
#include "dev_ui_card.hpp"

#include <algorithm>
#include <cstdint>

namespace dev_ui {

// Depths in recorded pictures. On the skyferry all of the map lies a little nearer.
constexpr int32_t map_backing_depth = 8384000;
constexpr int32_t map_picture_depth = 8367616;
constexpr int32_t skyferry_nearer_by = 10240;

inline bool is_map_backing_depth(int32_t depth) {
    return depth == map_backing_depth || depth == map_backing_depth - skyferry_nearer_by;
}

inline bool is_map_picture_depth(int32_t depth) {
    return depth == map_picture_depth || depth == map_picture_depth - skyferry_nearer_by;
}

inline bool is_backing_texture(int texture_left, int texture_right) {
    return texture_left >= 504 * 16 && texture_right > texture_left && texture_right <= 512 * 16;
}

// The backing, where it covers the DS screen but not all of the wide picture. The area map's frame disappears one
// picture before the big map has its own size, so this does not ask for the frame.
inline bool is_world_map_fill(const Card& card, int32_t depth, uint32_t texture_param, int texture_left,
                              int texture_right, int extra) {
    const uint32_t format = (texture_param >> 26) & 7u;
    const uint32_t width_code = (texture_param >> 20) & 7u; // 6: 512 columns
    return is_map_backing_depth(depth) && format == 3u && width_code == 6u &&
           is_backing_texture(texture_left, texture_right) &&
           is_parchment_fill(card, (texture_right - texture_left + 15) / 16, extra);
}

// Finds the big map by its two layers: while a game is loaded and during a flight there is no area frame to know it
// by.
struct WorldMapLayers {
    int32_t backing = 0, picture = 0; // depths; 0: not seen yet
    uint32_t backing_palette = 0, picture_palette = 0;

    bool paired() const {
        const bool are_one_step_apart = backing - picture == map_backing_depth - map_picture_depth;
        return picture && are_one_step_apart && backing_palette == picture_palette;
    }

    // Called for every piece. Returns whether both layers have been seen.
    bool observe(const Card& card, int32_t depth, uint32_t palette, int texture_left, int texture_right, int extra) {
        const bool covers_ds_screen = card.y0 <= 0 && card.y1 >= 191 && card.x0 <= 0 && card.x1 >= 255;
        if (extra <= 0 || !covers_ds_screen) {
            return false;
        }
        const bool covers_wide_picture = card.x0 <= -extra && card.x1 >= 255 + extra;
        if (is_map_backing_depth(depth) && covers_wide_picture && is_backing_texture(texture_left, texture_right)) {
            backing = depth;
            backing_palette = palette;
        } else if (is_map_picture_depth(depth) && texture_right - texture_left >= 250 * 16) {
            picture = depth;
            picture_palette = palette;
        }
        return paired();
    }
};

// A piece of the big map as it will be in 16:9. Whether a picture is shown in 16:9 at all is decided before the layout
// widens the backing; judged by the pieces as the game draws them, every second picture was 4:3 while the map faded
// in. With the camera in the south the map's picture ends at row 160, and a ribbon from the same texture takes the
// rest.
constexpr int world_map_ribbon = 160;
inline Card world_map_layer(Card card, int32_t depth, uint32_t texture_param, int texture_left, int texture_right,
                            int extra) {
    if (is_world_map_fill(card, depth, texture_param, texture_left, texture_right, extra)) {
        card.x0 = -extra;
        card.x1 = 255 + extra;
    } else if (depth == map_picture_depth && card.y0 <= 0 && card.y1 >= world_map_ribbon - 1) {
        card.y1 = std::max(card.y1, 191);
    }
    return card;
}

// The map's drawing takes 408 of the texture's 512 columns, and the game's camera stops where an end of the drawing
// meets the edge of the DS screen. The wide picture would look past it. So while an end is inside the wide picture,
// the whole scene moves until that end stands at the edge: the map, the player, the markers and the names. When the
// camera leaves the end, the shift goes back to 0 column by column, so nothing jumps. `art_left`, `art_right`: the
// first column of the drawing on the screen, and the one after its last.
constexpr int world_map_columns = 408;
inline int overworld_shift(int art_left, int art_right, int extra) {
    if (art_left > -extra) {
        return -std::min(extra, art_left + extra);
    }
    if (art_right < 256 + extra) {
        return std::min(extra, 256 + extra - art_right);
    }
    return 0;
}

// A near card that moves with the big map: a marker or the pointer, wherever it stands, or the name of a region, which
// lies before everything else (depth 0) between the buttons at the top and the description (`ui_bottom`). All that
// lies between these depths is a menu or a box of the game and has its own place.
constexpr int marker_depth_min = 2800000;
constexpr int marker_depth_max = 3000000;
inline bool is_overworld_card(const Card& card, int32_t depth, int ui_bottom) {
    const bool is_marker = depth >= marker_depth_min && depth < marker_depth_max;
    const bool is_region_name = depth == 0 && card.y0 >= 18 && card.y0 < ui_bottom;
    return is_marker || is_region_name;
}

// Added to the shift of a group that is part of a scene and no display: the window lets taps on it pass to the game
// (dev_window_hud.hpp has the same number).
constexpr int scene_group_tag = 1 << 16;

} // namespace dev_ui
