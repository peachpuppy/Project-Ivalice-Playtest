// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// What the game leaves out of a layer of clouds. While a box is open, the game cuts the clouds in front of the map
// into upright pieces around that box, because the box covers the rest on the DS screen. In 16:9 the box stands
// somewhere else, on its way to the edge or at it, or the window draws a page of its own instead. Then the place that
// was left out showed the map without its mist, with hard edges.
//
// find_holes() finds those places and make_filling() builds the piece that belongs there: the same picture at the same
// slope. It has the depth of the clouds, so a box in front of it still covers it. Used by dev_wide_background.hpp.
#include "GPU3D.h"
#include "dev_scene_layers.hpp"
#include "dev_wide_tiles.hpp"

#include <algorithm>
#include <array>

namespace wide_background {

constexpr unsigned max_cut_pieces = 24;

struct Holes {
    std::array<Box, max_cut_pieces> boxes{};
    unsigned count = 0;

    void add(const Box& hole) {
        for (unsigned i = 0; i < count; ++i) {
            Box& above = boxes[i];
            if (above.bottom == hole.top && above.left == hole.left && above.right == hole.right) {
                above.bottom = hole.bottom; // the same hole goes on
                return;
            }
        }
        if (count < boxes.size()) {
            boxes[count++] = hole;
        }
    }
};

// Adds what the pieces leave free between two rows. No piece begins or ends between these rows.
inline void add_holes_between(const Box& rows, const Box* pieces, unsigned count, Holes& holes) {
    int column = rows.left;
    while (column < rows.right) {
        int next_piece = rows.right;
        int end_of_piece = column;
        for (unsigned i = 0; i < count; ++i) {
            const Box& piece = pieces[i];
            if (piece.top > rows.top || piece.bottom < rows.bottom || piece.right <= column) {
                continue;
            }
            if (piece.left <= column) {
                end_of_piece = std::max(end_of_piece, piece.right);
            } else {
                next_piece = std::min(next_piece, piece.left);
            }
        }
        if (end_of_piece > column) {
            column = end_of_piece;
            continue;
        }
        holes.add({column, rows.top, next_piece, rows.bottom});
        column = next_piece;
    }
}

// `whole`: the box around all pieces.
inline Holes find_holes(const Box& whole, const Box* pieces, unsigned count) {
    std::array<int, 2 * max_cut_pieces> edges{};
    unsigned edge_count = 0;
    for (unsigned i = 0; i < count; ++i) {
        edges[edge_count++] = pieces[i].top;
        edges[edge_count++] = pieces[i].bottom;
    }
    std::sort(edges.begin(), edges.begin() + edge_count);
    Holes holes;
    for (unsigned i = 1; i < edge_count; ++i) {
        if (edges[i] > edges[i - 1]) {
            add_holes_between({whole.left, edges[i - 1], whole.right, edges[i]}, pieces, count, holes);
        }
    }
    return holes;
}

// `pattern`: a piece of the layer, the largest one, because its corners tell the slope most exactly. Returns false when
// the place is too far away for the texture's coordinates.
inline bool make_filling(scene_layers::Piece<melonDS::Polygon, melonDS::Vertex>& filling,
                         const melonDS::Polygon& pattern, const Box& place) {
    const UprightPiece from(pattern);
    const melonDS::Vertex& origin = *from.corners[0][0];
    const melonDS::Vertex& right = *from.corners[1][0];
    const melonDS::Vertex& below = *from.corners[0][1];
    const double width = from.box.right - from.box.left;
    const double height = from.box.bottom - from.box.top;

    filling.polygon = pattern;
    std::array<std::array<double, 2>, 4> texture_places{};
    for (size_t i = 0; i < filling.corners.size(); ++i) { // in the pattern's order, so both face the same way
        const auto& pattern_place = pattern.Vertices[i]->FinalPosition;
        const int x = pattern_place[0] == from.box.left ? place.left : place.right;
        const int y = pattern_place[1] == from.box.top ? place.top : place.bottom;
        melonDS::Vertex& corner = filling.corners[i];
        corner = *pattern.Vertices[i];
        corner.FinalPosition[0] = x;
        corner.FinalPosition[1] = y;
        corner.HiresPosition[0] = x * scene_layers::hires_steps;
        corner.HiresPosition[1] = y * scene_layers::hires_steps;
        for (size_t axis = 0; axis < 2; ++axis) {
            const double per_column = (right.TexCoords[axis] - origin.TexCoords[axis]) / width;
            const double per_row = (below.TexCoords[axis] - origin.TexCoords[axis]) / height;
            texture_places[i][axis] =
                origin.TexCoords[axis] + per_column * (x - from.box.left) + per_row * (y - from.box.top);
        }
    }
    scene_layers::set_ends(filling);
    return scene_layers::store_texture_places(filling.corners, texture_places, pattern.TexParam);
}

} // namespace wide_background
