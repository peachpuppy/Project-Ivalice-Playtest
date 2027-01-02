// SPDX-License-Identifier: GPL-3.0-or-later
// Map pieces that cross the upper edge of the picture.
//
// The DS cuts such a piece at the edge and works out which row of its texture stands there. It counts in sixteenths of
// a texture row and rounds down, so the first row comes out one sixteenth too early. The whole piece is then drawn one
// row too low, and where it meets the piece below a row of the map is missing. The original game has this break too.
// While the camera moves up or down, the break moves with the map and jumps when the next pieces reach the edge.
//
// Only the 16:9 picture for the window puts the lost sixteenth back. dev_top_rows.hpp draws its first rows once more
// with the pieces in step, and dev_video_wide.inc writes them into the finished picture. The finer picture is made from
// that one. The DS picture, and with it the Standard view, keeps the break.
#pragma once

#include <cstddef>
#include <cstdint>

namespace top_edge {

constexpr int texture_row = 16; // texture coordinates count sixteenths

// The map lies between the cards of the screen, which are nearer, and the sky behind it (dev_geometry_wide_scene() and
// dev_geometry_backdrop.hpp have the same limits). Cards, menu pages and the sky do not move with the camera. There
// nobody sees the break, and texts of the 2D side stand on some of them, so they stay as the DS draws them.
constexpr std::int32_t nearest_map_depth = 13700000;
constexpr std::int32_t sky_depth = 16760000;

template<class Polygon>
bool is_at_map_depth(const Polygon& piece) {
    for (unsigned i = 0; i < piece.NumVertices; ++i) {
        if (piece.FinalZ[i] < nearest_map_depth || piece.FinalZ[i] >= sky_depth) {
            return false;
        }
    }
    return true;
}

// The rows of the picture that the piece fills, if the cut has put it out of step. Otherwise 0.
// Only for upright pieces that show each texture row once. When the camera moves back for a big summon the map is drawn
// smaller, and in a few scenes it shakes and tilts for some pictures. Those pieces stay as the DS draws them.
template<class Polygon>
int rows_out_of_step(const Polygon& piece) {
    constexpr unsigned corners = 4;
    if (piece.NumVertices != corners || piece.Degenerate || piece.Type != 0 || !is_at_map_depth(piece)) {
        return 0;
    }
    const auto* upper = piece.Vertices[0];
    const auto* lower = piece.Vertices[0];
    for (unsigned i = 1; i < corners; ++i) {
        const auto* corner = piece.Vertices[i];
        upper = corner->FinalPosition[1] < upper->FinalPosition[1] ? corner : upper;
        lower = corner->FinalPosition[1] > lower->FinalPosition[1] ? corner : lower;
    }
    const int rows = lower->FinalPosition[1];
    if (upper->FinalPosition[1] != 0 || rows <= 0) {
        return 0;
    }
    const int first = upper->TexCoords[1];
    const int end = lower->TexCoords[1];
    if (end % texture_row != 0 || end - first != rows * texture_row + 1) {
        return 0;
    }
    int upper_corners = 0;
    for (unsigned i = 0; i < corners; ++i) {
        const auto* corner = piece.Vertices[i];
        const bool is_upper = corner->FinalPosition[1] == 0;
        const bool fits = is_upper ? corner->TexCoords[1] == first
                                   : corner->FinalPosition[1] == rows && corner->TexCoords[1] == end;
        if (!fits || piece.FinalW[i] != piece.FinalW[0]) {
            return 0;
        }
        upper_corners += is_upper;
    }
    return upper_corners == 2 ? rows : 0;
}

// Changes the piece's corners, so call it only for a copy that has its own.
template<class Polygon>
void put_in_step(Polygon& piece) {
    if (rows_out_of_step(piece) == 0) {
        return;
    }
    for (unsigned i = 0; i < piece.NumVertices; ++i) {
        auto* corner = piece.Vertices[i];
        corner->TexCoords[1] += corner->FinalPosition[1] == 0 ? 1 : 0;
    }
}

// `picture` is what the window shows. Where it has the colour of the DS's drawing (`drawn`), nothing of the 2D side
// lies on it, and it gets the colour of the same place in the drawing `in_step`. `shown` turns a 3D colour into a
// window's.
template<class Shown>
void write_rows(std::uint32_t* picture, const std::uint32_t* drawn, const std::uint32_t* in_step, unsigned width,
                std::size_t rows, Shown shown) {
    constexpr std::uint32_t colour = 0xffffff; // the byte above it is no part of the colour
    for (unsigned y = 0; y < rows; ++y) {
        for (unsigned x = 0; x < width; ++x, ++picture, ++drawn, ++in_step) {
            const bool is_changed = *drawn != *in_step && (*drawn >> 24) && (*in_step >> 24);
            if (is_changed && (*picture & colour) == shown(*drawn, x, y)) {
                *picture = shown(*in_step, x, y);
            }
        }
    }
}

} // namespace top_edge
