#pragma once
// The ornaments of the game's Unit Info page on our pages: the faint figure behind the numbers, the disc behind the
// head of the race, and the diamond and the dot at the corners of EQUIPMENT and ABILITIES.
#include "dev_jobs_drawing.hpp"
#include "dev_unit_monument.hpp"

namespace viewer_jobs_cards {

// All of it comes from the player's own game: the background layer of the page (viewer_shop::PageBackground) and its
// sprites. An older asset file has no background layer. Then on() is false and none of the ornaments is drawn.
namespace decor {
// The faint figure behind the numbers is the empty MVP monument, a block of 32x104 pixels in palette bank 12. Our panels
// have the blue of the page's inner ring, so we draw the whole figure in colour 10, one shade darker than its ground, as
// the statue is on the page.
constexpr Rect figure_place{96, 72, 32, 104};
constexpr int figure_above_move = 8; // rows it begins above the letters of Move

// The disc behind the head of the race. The left edge of the DS screen cuts it, on our page as well. Only what lies in
// its circle is taken (centre 10.5, 23.5, radius 16.5), without the strip of the name (bank 10, colour 0) and the
// ground of the page (colour 15).
constexpr Rect disc_place{0, 8, 27, 32};
constexpr int head_dy = 3; // the head begins that many rows below the disc

inline bool is_disc_colour(int x, int y, int colour_index) {
    const int dx = 2 * x - 21;
    const int dy = 2 * y - 47;
    return colour_index && colour_index != 10 * 16 && colour_index != 10 * 16 + 15 && dx * dx + dy * dy <= 33 * 33;
}

// The ornament over the top left corner of a panel, as the game draws it. The left border of the panel is the
// ornament's stem, so the places below count from that border, and the panels get the border colours of the page: stem
// and border meet pixel for pixel.
constexpr int diamond_dx = -8;
constexpr int dot_dx = -7;
constexpr int ornament_dy = -7;
constexpr int equipment_heading = 9;
constexpr int abilities_heading = 7;
constexpr int row_icon = 4;
constexpr int row_name = 20;
constexpr uint32_t border_dark = 0x000830;
constexpr uint32_t equipment_light = 0x69bafb;
constexpr uint32_t abilities_light = 0x38f3fb;

template <class IsWanted>
inline void copy_background(Canvas& canvas, const viewer_shop::PageBackground& page_background, Rect place, int x,
                            int y, Rect clip, IsWanted is_wanted) {
    for (int row = 0; row < place.h; ++row) {
        for (int column = 0; column < place.w; ++column) {
            const int to_x = x + column;
            const int to_y = y + row;
            if (to_x < clip.x || to_y < clip.y || to_x >= clip.x + clip.w || to_y >= clip.y + clip.h || to_x < 0 ||
                to_y < 0 || to_x >= width || to_y >= height) {
                continue;
            }
            const int colour_index = page_background.at(place.x + column, place.y + row);
            if (is_wanted(place.x + column, place.y + row, colour_index)) {
                picture_limits::set_page_pixel(canvas, to_x, to_y,
                                               page_background.rgb[static_cast<size_t>(colour_index)]);
            }
        }
    }
}

inline bool on(const DrawData& data) {
    return data.assets && data.assets->page_bg.ok() && data.assets->page_art.ok();
}

inline void figure(Canvas& canvas, const DrawData& data, int x, int y, Rect clip) {
    if (!on(data)) {
        return;
    }
    const auto& page_background = data.assets->page_bg;
    const uint32_t colour = page_background.rgb[12 * 16 + 10];
    for (int row = 0; row < figure_place.h; ++row) {
        for (int column = 0; column < figure_place.w; ++column) {
            const int to_x = x + column;
            const int to_y = y + row;
            const int page_x = figure_place.x + column;
            const int page_y = figure_place.y + row;
            if (to_x < clip.x || to_y < clip.y || to_x >= clip.x + clip.w || to_y >= clip.y + clip.h || to_x < 0 ||
                to_y < 0 || to_x >= width || to_y >= height) {
                continue;
            }
            if (viewer_monument::is_empty_monument(page_x, page_y, page_background.at(page_x, page_y))) {
                picture_limits::set_page_pixel(canvas, to_x, to_y, colour);
            }
        }
    }
}

inline void emblem(Canvas& canvas, const DrawData& data, int race, int x, int y) {
    if (!on(data)) {
        return;
    }
    copy_background(
        canvas, data.assets->page_bg, disc_place, x, y, {0, 0, width, height},
        [](int page_x, int page_y, int colour_index) { return is_disc_colour(page_x, page_y, colour_index); });
    viewer_fitting_cards::page_sprite(canvas, data.assets->page_art, viewer_shop::race_silhouette(race), x,
                                      y + head_dy);
}

// The lower half of an ornament's picture ends in a piece of the panel's border, its stem. `rim` is the column that
// border stands in: a panel that begins further left than its ornament (accept::grown) has the stem there, and the
// picture's own piece would be a second line inside the panel.
inline void ornament(Canvas& canvas, const DrawData& data, const viewer_shop::PageSprite& sprite, int x, int y,
                     int rim) {
    if (!on(data) || canvas.size() < static_cast<size_t>(width) * height) {
        return;
    }
    const auto& art = data.assets->page_art;
    for (int row = 0; row < sprite.h; ++row) {
        int first_column = 0;
        while (first_column < sprite.w && !art.at(sprite.tile, sprite.w, first_column, row)) {
            ++first_column;
        }
        if (row >= sprite.h / 2 && x + first_column > rim) {
            continue;
        }
        for (int column = first_column; column < sprite.w; ++column) {
            const int colour_index = art.at(sprite.tile, sprite.w, column, row);
            if (colour_index && x + column >= 0 && x + column < width && y + row >= 0 && y + row < height) {
                canvas[static_cast<size_t>(y + row) * width + static_cast<size_t>(x + column)] =
                    art.rgb[sprite.pal * 16 + colour_index];
            }
        }
    }
}

inline void diamond(Canvas& canvas, const DrawData& data, int panel_x, int panel_y, int rim) {
    ornament(canvas, data, viewer_shop::sprite_ornament_equipment, panel_x + diamond_dx, panel_y + ornament_dy, rim);
}

inline void dot(Canvas& canvas, const DrawData& data, int panel_x, int panel_y, int rim) {
    ornament(canvas, data, viewer_shop::sprite_ornament_abilities, panel_x + dot_dx, panel_y + ornament_dy, rim);
}
} // namespace decor

} // namespace viewer_jobs_cards
