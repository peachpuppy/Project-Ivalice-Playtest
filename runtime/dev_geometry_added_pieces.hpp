// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, moved here from dev_geometry.cpp. The polygon list and its types derive from
// melonDS, copyright 2016-2024 melonDS team. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
//
// Pieces that the port adds at the end of this picture's list: copies of the game's own, for a taller panel, for the
// parts of the big map beside the DS picture and for the ends of the COMPLETE! band. They are taken out again at the
// next VBlank.
#pragma once

#include "GPU3D.h"
#include "dev_area_map_panel.hpp"

#include <array>

namespace dev_geometry {

inline std::array<melonDS::Polygon, 8 * dev_ui::max_panel_copies + 1> added_pieces;
inline std::array<melonDS::Vertex, 4 * (8 * dev_ui::max_panel_copies + 1)> added_corners;
// Where they stand in the list and how many there are.
inline unsigned first_added_piece, added_piece_count;

// Fills a place among the added pieces with a copy that has corners of its own.
inline melonDS::Polygon& copy_piece(const melonDS::Polygon& piece, unsigned place) {
    melonDS::Polygon& copy = added_pieces[place];
    copy = piece;
    for (unsigned corner = 0; corner < 4; ++corner) {
        melonDS::Vertex& own_corner = added_corners[place * 4 + corner];
        own_corner = *piece.Vertices[corner];
        copy.Vertices[corner] = &own_corner;
    }
    return copy;
}

} // namespace dev_geometry
