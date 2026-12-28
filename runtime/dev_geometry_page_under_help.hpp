// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, moved here from dev_geometry.cpp. The polygon list and its types derive from
// melonDS, copyright 2016-2024 melonDS team. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
//
// The page under the game's open Help box, for our pages that show it (dev_page_under_help.hpp has the rules).
#pragma once

#include "GPU3D.h"
#include "NDS.h"
#include "dev_geometry_second_drawing.hpp"
#include "dev_page_under_help.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace dev_geometry {

// The page under the game's open Help box (dev_page_under_help.hpp): the covered part of the same list drawn once more
// without the box, right before the game's own render. Asked for by the window while it needs it; without a Help box
// nothing is drawn, and with one only when something under it has changed.
inline page_under_help::Window help_window;
inline std::vector<uint32_t> rows_under_help;
inline uint64_t drawn_fingerprint;
inline bool has_rows_under_help, can_reuse_rows;
inline uint64_t pictures_under_help, drawings_under_help, drawing_microseconds;

inline page_under_help::Place piece_on_screen(const melonDS::Polygon& piece, int middle_x) {
    page_under_help::Place place{INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN};
    for (unsigned i = 0; i < piece.NumVertices; ++i) {
        const int x = piece.Vertices[i]->FinalPosition[0] - middle_x, y = piece.Vertices[i]->FinalPosition[1];
        place.x0 = std::min(place.x0, x);
        place.x1 = std::max(place.x1, x - 1);
        place.y0 = std::min(place.y0, y);
        place.y1 = std::max(place.y1, y - 1);
    }
    return place;
}

// The settings of the 3D picture that every piece depends on.
inline void add_render_settings(page_under_help::Fingerprint& print, const melonDS::GPU3D& gpu) {
    print.add(uint64_t{gpu.RenderDispCnt} << 32 | gpu.RenderAlphaRef);
    print.add(uint64_t{gpu.RenderClearAttr1} << 32 | gpu.RenderClearAttr2);
    print.add(uint64_t{gpu.RenderFogColor} << 32 | gpu.RenderFogOffset);
    print.add(uint64_t{gpu.RenderFogShift} << 32 | gpu.GetRenderWidth());
    print.add_bytes(gpu.RenderFogDensityTable, sizeof gpu.RenderFogDensityTable);
    print.add_bytes(gpu.RenderToonTable, sizeof gpu.RenderToonTable);
    print.add_bytes(gpu.RenderEdgeTable, sizeof gpu.RenderEdgeTable);
}

// Brings our copy of the texture memory up to date. The game's own render must still see that it changed.
inline void refresh_textures(melonDS::GPU3D& gpu, melonDS::GPU& views) {
    melonDS::NonStupidBitField<1024> texels;
    melonDS::NonStupidBitField<256> colours;
    const bool have_texels_changed = views.MakeVRAMFlat_TextureCoherent(texels);
    const bool have_colours_changed = views.MakeVRAMFlat_TexPalCoherent(colours);
    if (have_texels_changed || have_colours_changed) {
        gpu.RenderFrameIdentical = false;
    }
}

inline void draw_rows_under_help(melonDS::GPU3D& gpu, melonDS::GPU& views,
                                 const std::vector<melonDS::Polygon*>& left_out, int middle_x) {
    for (melonDS::Polygon* piece : left_out) {
        piece->Degenerate = true;
    }
    gpu.RenderFrameIdentical = false; // the renderer must not hand out its picture before this one
    render_3d_frame(gpu, views);
    gpu.VCount144(views);
    rows_under_help.resize(256u * 192u);
    for (int y = 0; y < 192; ++y) {
        std::copy_n(gpu.GetLine(y) + middle_x, 256, rows_under_help.data() + static_cast<size_t>(y) * 256u);
    }
    for (melonDS::Polygon* piece : left_out) {
        piece->Degenerate = false;
    }
    gpu.RenderFrameIdentical = false; // nor this one as the game's own
}

inline void render_page_under_help(melonDS::GPU3D& gpu, melonDS::GPU& views) {
    has_rows_under_help = false;
    if (!help_window.is_open() || gpu.AbortFrame) {
        return;
    }
    const auto begin = std::chrono::steady_clock::now();
    refresh_textures(gpu, views);
    page_under_help::Fingerprint print;
    add_render_settings(print, gpu);

    const int middle_x = static_cast<int>(gpu.GetRenderWidth() - 256u) / 2;
    static std::vector<melonDS::Polygon*> left_out;
    left_out.clear();
    bool has_box = false, can_compare = true;
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (piece->Degenerate || !piece->NumVertices) {
            continue;
        }
        const page_under_help::Place place = piece_on_screen(*piece, middle_x);
        const int depth = *std::min_element(piece->FinalZ, piece->FinalZ + piece->NumVertices);
        const bool is_box = page_under_help::is_help_piece(place, depth, help_window);
        has_box |= is_box;
        if (is_box || !page_under_help::drawn_part.touches(place)) {
            left_out.push_back(piece);
        } else {
            can_compare &= page_under_help::add_piece(print, *piece, views.VRAMFlat_Texture, views.VRAMFlat_TexPal);
        }
    }
    if (!has_box) {
        return;
    }
    if (!can_reuse_rows || print.value != drawn_fingerprint) {
        draw_rows_under_help(gpu, views, left_out, middle_x);
        ++drawings_under_help;
    }
    can_reuse_rows = can_compare;
    drawn_fingerprint = print.value;
    has_rows_under_help = true;
    ++pictures_under_help;
    const auto spent = std::chrono::steady_clock::now() - begin;
    drawing_microseconds += static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(spent).count());
}

inline void report_page_under_help() {
    if (!pictures_under_help) {
        return;
    }
    std::fprintf(stderr, "DEV_PAGE_UNDER_HELP frames=%llu drawn=%llu microseconds=%llu\n",
                 static_cast<unsigned long long>(pictures_under_help),
                 static_cast<unsigned long long>(drawings_under_help),
                 static_cast<unsigned long long>(drawing_microseconds));
}

} // namespace dev_geometry
