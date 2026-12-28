// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, moved here from dev_geometry.cpp. The polygon list and its types derive from
// melonDS, copyright 2016-2024 melonDS team. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
//
// The area map in 16:9: its frame at the picture's edges, the parchment behind it and the region's badge in the corner.
// The panel at the bottom is in dev_geometry_area_panel.hpp. The rules are in dev_area_map_frame.hpp and
// dev_map_dial.hpp.
#pragma once

#include "GPU3D.h"
#include "dev_area_map_frame.hpp"
#include "dev_geometry_area_panel.hpp"
#include "dev_geometry_map_dial.hpp"
#include "dev_geometry_pieces.hpp"
#include "dev_map_dial.hpp"
#include "dev_ui_card.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

namespace dev_geometry {

inline unsigned parchment_frames; // pictures whose parchment was widened

// The area map frame's texture (TexParam, palette) when both side borders are present.
inline bool find_map_frame(melonDS::GPU3D& gpu, uint32_t& texture, uint32_t& palette) {
    const int extra = static_cast<int>(gpu.GetRenderWidth() - 256u) / 2;
    if (extra <= 0) {
        return false;
    }
    // Two passes: the game emits the right border before the left one.
    bool left = false;
    for (unsigned i = 0; i < gpu.RenderNumPolygons && !left; ++i) {
        const melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (piece->Degenerate || piece->NumVertices != 4 || piece->PerspectiveProjection) {
            continue;
        }
        if (dev_ui::is_frame_border(card_of(piece, extra), false)) {
            left = true;
            texture = piece->TexParam;
            palette = piece->TexPalette;
        }
    }
    if (!left) {
        return false;
    }
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        const melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (piece->Degenerate || piece->NumVertices != 4 || piece->PerspectiveProjection ||
            piece->TexParam != texture || piece->TexPalette != palette) {
            continue;
        }
        if (dev_ui::is_frame_border(card_of(piece, extra), true)) {
            return true;
        }
    }
    return false;
}

// Area map at the world map's edge: extend the flat parchment fill quad(s) to the
// 16:9 edges (dev_ui::is_parchment_fill). Runs every frame the map frame is present, like
// the menu backdrop, so the width gate sees the strips covered. Presentation only.
inline void widen_parchment(melonDS::GPU3D& gpu, int extra, melonDS::Polygon* only = nullptr) {
    const int width = static_cast<int>(gpu.GetRenderWidth());
    bool is_widened = false;
    for (unsigned i = 0; i < (only ? 1u : gpu.RenderNumPolygons); ++i) {
        melonDS::Polygon* piece = only ? only : gpu.RenderPolygonRAM[i];
        if (piece->Degenerate || piece->NumVertices != 4 || piece->PerspectiveProjection ||
            !((piece->TexParam >> 26) & 7u)) {
            continue;
        }
        int32_t depth = INT32_MAX;
        for (unsigned corner = 0; corner < 4; ++corner) {
            depth = std::min(depth, piece->FinalZ[corner]);
        }
        if (depth < 8000000 || depth >= 13700000) {
            continue; // behind the map frame (~8.3M), nearer than battle terrain
        }
        int texture_left = INT32_MAX, texture_right = INT32_MIN, left = INT32_MAX, right = INT32_MIN;
        for (unsigned corner = 0; corner < 4; ++corner) {
            const melonDS::Vertex* vertex = piece->Vertices[corner];
            texture_left = std::min<int>(texture_left, vertex->TexCoords[0]);
            texture_right = std::max<int>(texture_right, vertex->TexCoords[0]);
            left = std::min(left, vertex->FinalPosition[0]);
            right = std::max(right, vertex->FinalPosition[0]);
        }
        if (!dev_ui::is_parchment_fill(card_of(piece, extra), (texture_right - texture_left + 15) / 16, extra)) {
            continue;
        }
        for (unsigned corner = 0; corner < 4; ++corner) {
            melonDS::Vertex* vertex = piece->Vertices[corner];
            const int x = vertex->FinalPosition[0];
            const int new_x = x == left ? 0 : x == right ? width : x;
            vertex->FinalPosition[0] = new_x;
            vertex->HiresPosition[0] += (new_x - x) * 16;
        }
        piece->XTop = piece->Vertices[piece->VTop]->FinalPosition[0];
        piece->XBottom = piece->Vertices[piece->VBottom]->FinalPosition[0];
        is_widened = true;
    }
    parchment_frames += is_widened;
}

// Area map frame to the 16:9 edges (dev_ui::find_frame_piece), each vertex once.
inline bool widen_map_frame(melonDS::GPU3D& gpu, int extra) {
    uint32_t texture = 0, palette = 0;
    if (!find_map_frame(gpu, texture, palette)) {
        return false;
    }
    menu_seen = true;
    static std::array<melonDS::Vertex*, 256> moved;
    unsigned moved_count = 0;
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (piece->Degenerate || piece->NumVertices != 4 || piece->TexParam != texture ||
            piece->TexPalette != palette) {
            continue;
        }
        const dev_ui::Card card = card_of(piece, extra);
        const dev_ui::FramePiece kind = dev_ui::find_frame_piece(card);
        if (kind == dev_ui::FramePiece::none) {
            continue;
        }
        const int left_end = card.x0 + extra, right_end = card.x1 + 1 + extra;
        for (unsigned corner = 0; corner < 4; ++corner) {
            melonDS::Vertex* vertex = piece->Vertices[corner];
            if (std::find(moved.begin(), moved.begin() + moved_count, vertex) != moved.begin() + moved_count) {
                continue;
            }
            if (moved_count < moved.size()) {
                moved[moved_count++] = vertex;
            }
            const int x = vertex->FinalPosition[0], new_x = dev_ui::frame_vertex_x(kind, x, left_end, right_end, extra);
            vertex->FinalPosition[0] = new_x;
            vertex->HiresPosition[0] += (new_x - x) * 16;
        }
    }
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) { // edge x of the top/bottom vertex follows its vertex
        melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (piece->Degenerate || piece->NumVertices != 4 || piece->TexParam != texture ||
            piece->TexPalette != palette) {
            continue;
        }
        piece->XTop = piece->Vertices[piece->VTop]->FinalPosition[0];
        piece->XBottom = piece->Vertices[piece->VBottom]->FinalPosition[0];
    }
    return true;
}

// The region's badge in the corner: ring, discs and weather, and the letters of the name beside it.
struct RegionBadge {
    std::array<melonDS::Polygon*, 64> dial;
    std::array<melonDS::Polygon*, 64> letters;
    unsigned dial_count = 0;
    unsigned letter_count = 0;

    void add_to_dial(melonDS::Polygon* piece) {
        if (dial_count < dial.size()) {
            dial[dial_count++] = piece;
        }
    }

    void add_letter(melonDS::Polygon* piece) {
        if (letter_count < letters.size()) {
            letters[letter_count++] = piece;
        }
    }

    bool has_in_dial(const melonDS::Polygon* piece) const {
        const auto end = dial.begin() + dial_count;
        return std::find(dial.begin(), end, piece) != end;
    }
};

inline void find_region_badge(melonDS::GPU3D& gpu, int extra, RegionBadge& badge) {
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (piece->Degenerate || !piece->NumVertices) {
            continue;
        }
        const int32_t depth = nearest_depth(*piece);
        const dev_ui::Card card = card_of(piece, extra);
        if (is_letter_strip(piece)) {
            if (dev_ui::is_region_name_letter(card, depth)) {
                badge.add_letter(piece);
            }
        } else if (dev_ui::is_region_badge(card, depth)) {
            badge.add_to_dial(piece);
        }
    }
}

// Some layers of the badge lie a little farther back and are known only by their place inside it. They move with it.
inline void add_inner_layers(melonDS::GPU3D& gpu, int extra, const MapFrame& frame, const dev_ui::Card& box,
                             RegionBadge& badge) {
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (piece->Degenerate || !piece->NumVertices || frame.has_drawn(*piece) || is_letter_strip(piece) ||
            badge.has_in_dial(piece)) {
            continue;
        }
        if (dev_ui::is_inside_badge(card_of(piece, extra), nearest_depth(*piece), box)) {
            badge.add_to_dial(piece);
        }
    }
}

// The badge goes to the corner of the wide frame. Its ring runs off the picture's edge as on the DS, and the name
// stands on clear parchment beside the ring and below the frame's top bar.
inline void move_region_badge(melonDS::GPU3D& gpu, int extra, const MapFrame& frame) {
    static RegionBadge badge;
    badge.dial_count = badge.letter_count = 0;
    find_region_badge(gpu, extra, badge);

    dev_ui::BadgePlace place; // measured before the inner layers join, and before anything moves
    for (unsigned i = 0; i < badge.dial_count; ++i) {
        place.add(card_of(badge.dial[i], extra));
    }
    if (badge.dial_count) {
        add_inner_layers(gpu, extra, frame, place.box, badge);
    }
    move_pieces(badge.dial.data(), badge.dial_count, dev_ui::dial_shift(extra), 0);
    place_region_name(badge.letters.data(), badge.letter_count, place, extra);
}

// Lays out the badge and the panel, after the displays have moved, while the area map's frame is widened.
// `frame_texture` and `frame_palette`: found before the frame was widened (its borders are then off the old edges).
// `may_add_pieces`: no summon with side pictures is on, which adds pieces of its own.
inline void lay_out_area_map(melonDS::GPU3D& gpu, int extra, uint32_t frame_texture, uint32_t frame_palette,
                             bool may_add_pieces) {
    const MapFrame frame{frame_texture, frame_palette};
    area_panel_top = -1;
    move_region_badge(gpu, extra, frame);
    lay_out_area_panel(gpu, extra, frame, may_add_pieces);
}

} // namespace dev_geometry
