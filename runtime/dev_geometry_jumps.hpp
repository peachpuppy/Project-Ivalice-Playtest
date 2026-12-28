// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, moved here from dev_geometry.cpp. The polygon list and its types derive from
// melonDS, copyright 2016-2024 melonDS team. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
//
// Tells the two watches (dev_ui_jump.hpp, dev_world_map_jump.hpp) where the pieces of a picture were and where they are
// drawn now. They print a line for what jumps, for the tests of the 16:9 layout, and change nothing.
#pragma once

#include "GPU3D.h"
#include "dev_geometry_pieces.hpp"
#include "dev_geometry_world_map.hpp"
#include "dev_ui_card.hpp"
#include "dev_ui_jump.hpp"
#include "dev_ui_shift.hpp"
#include "dev_video.h"
#include "dev_world_map_jump.hpp"
#include "dev_world_map_zoom.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <utility>

namespace dev_geometry {

inline dev_ui_jump::Watch ui_jump_watch; // names pieces that jump; changes nothing
inline dev_ui_jump::WorldMapWatch world_map_watch;

// Hands every textured piece to the watch, with its DS place and the place it is drawn at.
inline void watch_for_jumps(const melonDS::GPU3D& gpu, const dev_ui::Card* cards, const unsigned* polygons, int count,
                            const dev_ui::Result& plan, int extra) {
    static std::array<dev_ui_jump::Piece, dev_ui_jump::max_pieces> pieces;
    int piece_count = 0;
    for (int i = 0; i < count && piece_count < dev_ui_jump::max_pieces; ++i) {
        const dev_ui::Card& card = cards[i];
        if (!card.texture || card.pointer) {
            continue;
        }
        const melonDS::Polygon* polygon = gpu.RenderPolygonRAM[polygons[i]];
        int left = INT32_MAX;
        int right = INT32_MIN;
        for (unsigned corner = 0; corner < polygon->NumVertices; ++corner) {
            left = std::min(left, polygon->Vertices[corner]->FinalPosition[0] - extra);
            right = std::max(right, polygon->Vertices[corner]->FinalPosition[0] - extra - 1);
        }
        const uint32_t palette_and_format = card.texture & 0xffffu;
        const int group = plan.group[static_cast<size_t>(i)];
        pieces[static_cast<size_t>(piece_count++)] = {
            card.x0, card.y0, card.x1, card.y1, left, right, palette_and_format, card.depth, group};
    }
    std::array<dev_ui_jump::Jump, dev_ui_jump::max_lines> jumps;
    const uint64_t frame = dev_video_frames();
    const int found = ui_jump_watch.see(frame, pieces.data(), piece_count, jumps);
    for (int i = 0; i < found; ++i) {
        dev_ui_jump::print(stderr, frame, jumps[static_cast<size_t>(i)]);
    }
}

inline std::pair<const melonDS::Vertex*, const melonDS::Vertex*> outer_corners(const melonDS::Polygon& polygon) {
    const auto by_column = [](const melonDS::Vertex* a, const melonDS::Vertex* b) {
        return a->FinalPosition[0] < b->FinalPosition[0];
    };
    const auto ends = std::minmax_element(polygon.Vertices, polygon.Vertices + polygon.NumVertices, by_column);
    return {*ends.first, *ends.second};
}

inline dev_ui::WorldMapZoom big_map_zoom(const melonDS::Polygon& map) {
    const auto [left, right] = outer_corners(map);
    return {(right->FinalPosition[0] - left->FinalPosition[0]) * 16, right->TexCoords[0] - left->TexCoords[0]};
}

// The map, the dial and the region's name for dev_world_map_jump.hpp, found before anything moves.
using MapPieces = std::array<const melonDS::Polygon*, dev_ui_jump::landmark_count>;
inline MapPieces find_map_pieces(const melonDS::GPU3D& gpu, int extra, uint32_t frame_texture, uint32_t frame_palette) {
    MapPieces pieces{};
    auto& [map, dial, first_letter] = pieces;
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        const melonDS::Polygon* polygon = gpu.RenderPolygonRAM[i];
        const bool is_frame = polygon->TexParam == frame_texture && polygon->TexPalette == frame_palette;
        if (polygon->Degenerate || !polygon->NumVertices || is_frame) {
            continue;
        }
        const dev_ui::Card card = card_of(polygon, extra);
        const bool is_letter = is_letter_strip(polygon);
        if (is_big_map_piece(*polygon, extra)) {
            const bool is_map = !map && big_map_zoom(*polygon).is_possible();
            map = is_map ? polygon : map;
        } else if (is_letter && dev_ui_jump::is_region_letter(card, nearest_depth(*polygon))) {
            first_letter = first_letter ? first_letter : polygon;
        } else if (!is_letter && dev_ui_jump::is_dial_ring(card, nearest_depth(*polygon))) {
            dial = dial ? dial : polygon;
        }
    }
    return pieces;
}

// Where the first column of the big map's texture is, in DS columns. The piece itself is cut at the picture's edges.
inline dev_ui_jump::Landmark measure_big_map(const melonDS::Polygon& map, int extra) {
    const melonDS::Vertex* left = outer_corners(map).first;
    const dev_ui::WorldMapZoom zoom = big_map_zoom(map);
    const int first_column = left->FinalPosition[0] - extra - zoom.pixels_for(left->TexCoords[0] / 16);
    const int size = zoom.pixels_for(256);
    return {true, map.TexParam, size, first_column, first_column};
}

inline dev_ui_jump::Landmarks measure_map_pieces(const MapPieces& pieces, int extra) {
    dev_ui_jump::Landmarks landmarks{};
    if (pieces[0]) {
        landmarks[0] = measure_big_map(*pieces[0], extra);
    }
    for (size_t i = 1; i < pieces.size(); ++i) {
        if (pieces[i]) {
            const int left = card_of(pieces[i], extra).x0;
            landmarks[i] = {true, pieces[i]->TexParam, 0, left, left};
        }
    }
    return landmarks;
}

inline void watch_world_map(const MapPieces& pieces, dev_ui_jump::Landmarks landmarks, int extra) {
    const bool was_black = dev_video_light() == 0; // the game puts the map in place behind a black screen
    if (was_black) {
        world_map_watch.forget();
    }
    const dev_ui_jump::Landmarks drawn = measure_map_pieces(pieces, extra);
    for (size_t i = 0; i < landmarks.size(); ++i) {
        landmarks[i].wide_left = drawn[i].wide_left;
    }
    world_map_watch.see(dev_video_frames(), landmarks);
}

} // namespace dev_geometry
