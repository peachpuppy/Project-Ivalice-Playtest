#pragma once
// The way between an area map and the big world map in the 16:9 picture.
//
// The game keeps the big map behind every area map, drawn at twice its size. When the player leaves the
// area, the big map shrinks to its own size in about 32 even steps while the area map fades; going in, it grows the
// same way. In the west the big map stands further left in 16:9 than on the DS (dev_ui::overworld_shift), an area map
// does not. So on the way that shift grows and shrinks with the map's size. It used to come and go in one picture.
//
// Called by dev_geometry.cpp once per picture. Pure logic (tests/dev_world_map_zoom_test.cpp).
#include "dev_map_dial.hpp"

#include <cstdlib>

namespace dev_ui {

// How large the big map is drawn. Both widths belong to the same piece of it, in sixteenths: of a pixel on the
// screen, of a texel in the texture. One texel per pixel is the map's own size.
struct WorldMapZoom {
    int drawn_width = 1;
    int texture_width = 1;

    // Widths this close are the same one: the game rounds the corners of the piece to whole pixels.
    static constexpr int rounding = 16;

    bool is_own_size() const {
        return std::abs(texture_width - drawn_width) <= rounding;
    }

    // Larger than its own size, but not yet as large as behind an area map.
    bool is_on_the_way() const {
        const bool is_enlarged = !is_own_size() && drawn_width > texture_width;
        const bool is_twice_its_size = 64 * drawn_width > 127 * texture_width; // to half a step
        return is_enlarged && !is_twice_its_size;
    }

    // From its own size up to twice that. A fill of one colour, cut from the same texture, is stretched far more.
    bool is_possible() const {
        const bool is_enlarged = drawn_width > texture_width;
        return is_own_size() || (is_enlarged && drawn_width <= 2 * texture_width + rounding);
    }

    int pixels_for(int texels) const {
        return is_own_size() ? texels : texels * drawn_width / texture_width;
    }

    int texels_for(int pixels) const {
        return is_own_size() ? pixels : pixels * texture_width / drawn_width;
    }

    // The part of `full_shift` that belongs to this size: all of it at the map's own size, nothing at twice that.
    int part_of(int full_shift) const {
        if (is_own_size()) {
            return full_shift;
        }
        if (!is_on_the_way()) {
            return 0;
        }
        const int progress = 2 * texture_width - drawn_width; // of `texture_width`
        const int columns = (std::abs(full_shift) * progress + texture_width / 2) / texture_width;
        return full_shift < 0 ? -columns : columns;
    }
};

// The area map lies between the cards and the big map: its drawing, its places and what stands on them. On the way all
// of it moves with the big map. The dial with the region's name lies there too, but it belongs to the picture's corner.
inline bool area_map_drawing(const Card& card, int32_t depth, bool is_letter) {
    constexpr int32_t nearest_depth = 3000000;
    return depth >= nearest_depth && depth < world_map_depth_min && !is_world_dial_piece(card, depth, is_letter);
}

} // namespace dev_ui
