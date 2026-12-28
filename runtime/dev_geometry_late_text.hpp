// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, moved here from dev_geometry.cpp. The polygon list and its types derive from
// melonDS, copyright 2016-2024 melonDS team. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
//
// The pages whose text is measured in texture memory (area map, Config, Save and Load), and laying them out again when
// the game has uploaded new letters since.
#pragma once

#include "GPU3D.h"
#include "dev_geometry_added_pieces.hpp"
#include "dev_geometry_area_map.hpp"
#include "dev_geometry_config_page.hpp"
#include "dev_geometry_system_pages.hpp"
#include "dev_geometry_world_map.hpp"
#include "dev_text_relay.hpp"
#include "vram.h"

#include <cstdint>

namespace dev_geometry {

inline unsigned text_relaid_frames; // frames laid out again because their letters arrived late (dev_text_relay.hpp)

// What the layout was made from, for making it again.
struct TextLayout {
    int extra = 0;
    uint32_t frame_texture = 0, frame_palette = 0;
    uint64_t generation = 0;
    bool done = false;
};
inline TextLayout text_layout;
inline dev_text_relay::Undo<melonDS::Polygon, melonDS::Vertex> text_undo;
inline void lay_out_text(melonDS::GPU3D& gpu, const TextLayout& layout, bool may_add_pieces) {
    lay_out_area_map(gpu, layout.extra, layout.frame_texture, layout.frame_palette, may_add_pieces);
    lay_out_config_help(gpu, layout.extra);
    if (menu_backdrop_count) {
        lay_out_save_header(gpu, layout.extra);
    }
}

// Right before the 3D picture is drawn (line 215), with no 3D render running.
inline void lay_out_text_again(melonDS::GPU3D& gpu, const OverworldScene& overworld, bool may_add_pieces) {
    if (!text_layout.done || !may_add_pieces || nds_vram_texture_generation() == text_layout.generation) {
        return;
    }
    text_layout.done = false;
    if (added_piece_count) {
        gpu.RenderNumPolygons = first_added_piece;
        added_piece_count = 0;
    }
    text_undo.restore();
    lay_out_text(gpu, text_layout, may_add_pieces);
    // On the way from and to the big map its place was put back together with the text.
    limit_overworld_camera(gpu, overworld, text_layout.extra, may_add_pieces);
    ++text_relaid_frames;
}

} // namespace dev_geometry
