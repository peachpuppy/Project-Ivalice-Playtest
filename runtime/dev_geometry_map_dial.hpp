// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, moved here from dev_geometry.cpp. The polygon list and its types derive from
// melonDS, copyright 2016-2024 melonDS team. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
//
// The round dial (day, weather) at the corner of the area map and of the big world map, with the region's name beside
// it.
#pragma once

#include "GPU3D.h"
#include "dev_geometry_pieces.hpp"
#include "dev_map_dial.hpp"
#include "dev_ui_card.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>

namespace dev_geometry {

inline unsigned world_dial_frames; // pictures whose world-map dial moved with the 16:9 edge (move_world_dial)
// 0 no dial in this picture, 1 moved to the 16:9 edge, 2 found but left at its DS place
inline int world_dial_state;

// The region's name stands beside the dial, on the area map and on the way from and to the big map alike.
inline void place_region_name(melonDS::Polygon* const* letters, unsigned count, const dev_ui::BadgePlace& dial,
                              int extra) {
    if (!count) {
        return;
    }
    int left = INT32_MAX;
    for (unsigned i = 0; i < count; ++i) {
        left = std::min(left, card_of(letters[i], extra).x0);
    }
    move_pieces(letters, count, dial.name_left(extra) - left, dev_ui::badge_name_drop);
}

// The big world map: its dial (ring and dark face, dev_ui::is_world_dial_piece) moves with the 16:9 edge as one piece,
// so the window edge cuts it where the DS screen edge does (dev_ui::dial_shift). Presentation only; it has no taps.
inline void move_world_dial(melonDS::GPU3D& gpu, int extra, bool is_wide = true) {
    static std::array<melonDS::Polygon*, 64> dial, letters; // ring, face, weather; up to two layers of a long name
    unsigned dial_count = 0, letter_count = 0;
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (piece->Degenerate || !piece->NumVertices) {
            continue;
        }
        int32_t depth = INT32_MAX;
        for (unsigned corner = 0; corner < piece->NumVertices; ++corner) {
            depth = std::min(depth, piece->FinalZ[corner]);
        }
        const bool is_letter = is_letter_strip(piece);
        if (!dev_ui::is_world_dial_piece(card_of(piece, extra), depth, is_letter)) {
            continue;
        }
        if (is_letter && letter_count < letters.size()) {
            letters[letter_count++] = piece;
        }
        if (!is_letter && dial_count < dial.size()) {
            dial[dial_count++] = piece;
        }
    }
    if (!dial_count && !letter_count) {
        return;
    }
    if (!is_wide) {
        world_dial_state = 2;
        return;
    }
    dev_ui::BadgePlace place;
    for (unsigned i = 0; i < dial_count; ++i) {
        place.add(card_of(dial[i], extra));
    }
    move_pieces(dial.data(), dial_count, dev_ui::dial_shift(extra),
                0); // pieces drawn as strips share vertices: each moves once
    place_region_name(letters.data(), letter_count, place,
                      extra); // the name outlasts the area map's frame by a few pictures
    if (is_dumping_pieces) {
        std::fprintf(stderr, "DEV_WORLD_DIAL pieces=%u dx=%d\n", dial_count + letter_count, dev_ui::dial_shift(extra));
    }
    world_dial_state = 1;
    ++world_dial_frames;
}

} // namespace dev_geometry
