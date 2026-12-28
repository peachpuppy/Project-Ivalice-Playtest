#pragma once
// Stripes and sheets of plain colour that the game lays over the whole width of the DS screen: the lines that run in
// before COMPLETE! and COMMENCE!, the band behind GAME OVER, the dark sheet behind a quest's reward. Each of their rows
// has one colour, so they can be drawn out without distorting anything. In 16:9 they belong to the whole picture: they
// never move aside with the displays at the edges, and what is centred on the DS screen keeps its share of the width.
// Pure logic; dev_geometry.cpp marks the bands and draws out their ends (tests/dev_ui_plain_band_test.cpp).
#include "dev_ui_bar_ends.hpp"
#include "dev_ui_card.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>

namespace dev_ui {

// The part of a texture that a piece is drawn from. Ends are exclusive.
struct TexelArea {
    int first_column = 0;
    int end_column = 0;
    int first_row = 0;
    int end_row = 0;
};

// `texels`: one byte each, `width` in a row. A piece can be longer than its texture, which then repeats.
inline bool has_plain_rows(const uint8_t* texels, int width, int height, const TexelArea& area) {
    if (width <= 0 || height <= 0 || area.first_column < 0 || area.first_row < 0) {
        return false;
    }
    const int columns = std::min(area.end_column - area.first_column, width);
    const int rows = std::min(area.end_row - area.first_row, height);
    if (columns <= 0 || rows <= 0) {
        return false;
    }
    for (int j = 0; j < rows; ++j) {
        const uint8_t* row = texels + ((area.first_row + j) % height) * width;
        const uint8_t colour = row[area.first_column % width];
        for (int i = 1; i < columns; ++i) {
            if (row[(area.first_column + i) % width] != colour) {
                return false;
            }
        }
    }
    return true;
}

constexpr int ds_last_column = 255;
constexpr int band_narrowest = 129; // a centred piece up to half the DS screen wide keeps its size

inline bool is_centred(const Card& piece) {
    constexpr int tolerance = 3; // the game rounds the two ends separately
    return std::abs(piece.x0 + piece.x1 - ds_last_column) <= tolerance;
}
// The game lays its stripes on a layer of their own, behind the menus and before the displays, and they are low. Menus and
// displays have plain middle pieces too, which slide in from outside the screen or stand centred between two corners.
inline bool is_on_stripe_layer(const Card& piece) {
    constexpr int nearest_depth = 32768;  // menus and buttons lie at 5,632 to 11,776, the stripes at 40,448 to 65,024
    constexpr int farthest_depth = 98304; // the displays begin at about 100,000
    constexpr int most_rows = 40;         // the band behind GAME OVER has 33; the banner with the battle's goal has 64
    return piece.depth >= nearest_depth && piece.depth <= farthest_depth && piece.y1 - piece.y0 + 1 <= most_rows;
}
// Is a plain, see-through piece one of these bands? A stripe is drawn longer than the DS shows, or stands in the middle.
// Anything else has to cover the DS screen from edge to edge, in front of the scene: clouds and mist behind it are drawn
// in several pieces, and a few of their rows can be plain by chance.
inline bool is_band_place(const Card& piece, int extra) {
    const bool is_edge_to_edge = piece.x0 <= 0 && piece.x1 >= ds_last_column;
    if (is_edge_to_edge && piece.depth < display_depth) {
        return true;
    }
    const bool reaches_wide_edge = piece.x0 <= -extra || piece.x1 >= ds_last_column + extra;
    const bool is_wide_and_centred = piece.x1 - piece.x0 + 1 >= band_narrowest && is_centred(piece);
    return is_on_stripe_layer(piece) && (reaches_wide_edge || is_wide_and_centred);
}

// How far the end of a centred band moves out. Nothing at half the DS screen's width, the whole side at its full width,
// evenly in between: a band that grows or shrinks never jumps.
inline int centred_band_reach(const Card& piece, int extra) {
    const int more_columns = piece.x1 - piece.x0 + 1 - (band_narrowest - 1);
    const int to_full_width = ds_last_column + 1 - (band_narrowest - 1);
    return extra * std::clamp(more_columns, 0, to_full_width) / to_full_width;
}
// The last and the first column of a band in the 16:9 picture (DS columns, as in Card).
inline int band_right(const Card& piece, int extra) {
    if (!is_centred(piece)) {
        return bar_right(piece, extra);
    }
    return std::max(piece.x1, std::min(piece.x1 + centred_band_reach(piece, extra), ds_last_column + extra));
}
inline int band_left(const Card& piece, int extra) {
    if (!is_centred(piece)) {
        return bar_left(piece, extra);
    }
    return std::min(piece.x0, std::max(piece.x0 - centred_band_reach(piece, extra), -extra));
}

} // namespace dev_ui
