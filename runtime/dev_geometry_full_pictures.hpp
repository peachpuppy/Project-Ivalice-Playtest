// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, moved here from dev_geometry.cpp. The polygon list and its types derive from
// melonDS, copyright 2016-2024 melonDS team. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
//
// The game's full-screen pictures in 16:9 (the title and the pages of the credits): which one this picture shows, and
// the window's own list of pieces for it. The rules are in dev_full_picture.hpp, dev_title_wide.hpp and
// dev_credits_wide.hpp.
#pragma once

#include "GPU3D.h"
#include "NDS.h"
#include "dev_credits_wide.hpp"
#include "dev_full_picture.hpp"
#include "dev_geometry.h"
#include "dev_geometry_second_drawing.hpp"
#include "dev_title_wide.hpp"
#include "dev_video.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace dev_geometry {

// ---- full-picture scenes in 16:9 (dev_full_picture.hpp): asked for by the window, never by a headless run ----
inline bool are_full_pictures_wanted;
inline uint64_t full_picture_print, full_pictures_drawn; // the fingerprint of this picture's scene, 0 = none
inline unsigned full_picture_index; // its picture's place in the game's list

// The title (dev_title_wide.hpp): the crest's slide, and the upper half's picture in lent texture memory.
inline title_wide::Slide title_slide;
inline uint64_t title_frame = UINT64_MAX, titles_without_upper_half;
inline int title_lent_address = -1;
inline std::array<uint16_t, title_wide::upper_bytes / 2u> title_upper;
inline void update_title(const melonDS::GPU3D& gpu) { // once per finished picture, whatever it shows
    const uint64_t frame = dev_video_frames();
    const bool is_title = full_picture_print == title_wide::texels;
    if (frame == title_frame && (!is_title || title_slide.on)) {
        return;
    }
    title_frame = frame;
    title_slide.update(is_title, is_title && gpu.RenderNumPolygons == 1u &&
                                     ((gpu.RenderPolygonRAM[full_picture_index]->Attr >> 16) & 31u) < 31u);
}

inline unsigned build_title(melonDS::GPU3D& gpu, int width, decltype(melonDS::GPU3D::RenderPolygonRAM)& list) {
    static title_wide::Pictures<melonDS::Polygon, melonDS::Vertex> pictures;
    const int rows = title_slide.rows(width);
    title_lent_address = -1;
    if (rows > 0) { // part of the upper half is in view
        title_lent_address = full_picture::free_block(gpu.RenderPolygonRAM, gpu.RenderNumPolygons);
        if (title_lent_address >= 0 && !dev_video_upper_picture(title_upper.data())) {
            title_lent_address = -1;
        }
        if (title_lent_address < 0 && !titles_without_upper_half++) {
            std::fprintf(stderr, "DEV_TITLE_WIDE no upper half, frame=%llu\n",
                         static_cast<unsigned long long>(dev_video_frames()));
        }
    }
    return pictures.build(
        gpu.RenderPolygonRAM, gpu.RenderNumPolygons, full_picture_index, width, title_lent_address >= 0 ? rows : 0,
        title_lent_address >= 0 ? title_wide::upper_texture(static_cast<unsigned>(title_lent_address)) : 0u, list);
}

inline bool is_known_full_picture(uint64_t print) {
    if (print == credits_wide::texels) {
        return true;
    }
    if (print == title_wide::texels) {
        return true;
    }
    return false;
}

// Builds the window's list for this scene. 0: leave the picture as the game draws it.
inline unsigned build_full_picture(melonDS::GPU3D& gpu, int width, decltype(melonDS::GPU3D::RenderPolygonRAM)& list) {
    if (full_picture_print == credits_wide::texels) {
        static credits_wide::Pictures<melonDS::Polygon, melonDS::Vertex> pages;
        return pages.build(gpu.RenderPolygonRAM, gpu.RenderNumPolygons, full_picture_index, width, list);
    }
    if (full_picture_print == title_wide::texels) {
        return build_title(gpu, width, list);
    }
    return 0;
}

inline void lend_texture_memory(melonDS::GPU& gpu,
                                bool is_before) { // right before and right after the window's list is drawn
    static std::array<uint8_t, title_wide::upper_bytes> saved;
    if (full_picture_print != title_wide::texels || title_lent_address < 0) {
        return;
    }
    uint8_t* const block = gpu.VRAMFlat_Texture + title_lent_address;
    if (is_before) {
        std::memcpy(saved.data(), block, saved.size());
        std::memcpy(block, title_upper.data(), saved.size());
    } else {
        std::memcpy(block, saved.data(), saved.size());
    }
}

// Which known scene this picture draws. Runs after the swap and before anything edits the game's list, and
// once more at line 215 when nothing was found: the game uploads new pictures in between.
inline void find_full_picture(melonDS::GPU3D& gpu, melonDS::GPU& views) {
    full_picture_print = 0;
    const int width = static_cast<int>(gpu.GetRenderWidth());
    if (!are_full_pictures_wanted || width <= 256 || gpu.AbortFrame) {
        return;
    }
    full_picture::Quad quad;
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        const melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (!full_picture::covers_screen(*piece, (width - 256) / 2, quad)) {
            continue;
        }
        // The texels this picture is drawn from. The game's own render must still see that they moved.
        melonDS::NonStupidBitField<1024> texture;
        melonDS::NonStupidBitField<256> palette;
        const bool have_texels_changed = views.MakeVRAMFlat_TextureCoherent(texture),
                   have_colours_changed = views.MakeVRAMFlat_TexPalCoherent(palette);
        if (have_texels_changed || have_colours_changed) {
            gpu.RenderFrameIdentical = false;
        }
        static uint64_t known_version = UINT64_MAX, known_print = 0;
        static unsigned known_address = UINT32_MAX;
        const unsigned address = full_picture::texture_address(piece->TexParam);
        if (known_version != views.TextureViewVersion || known_address != address) {
            known_version = views.TextureViewVersion;
            known_address = address;
            known_print = full_picture::fingerprint(views.VRAMFlat_Texture + address);
        }
        if (is_known_full_picture(known_print)) {
            full_picture_print = known_print;
            full_picture_index = i;
            return;
        }
    }
}

// A second list for the window only, drawn before the game's own render; the game's list is put back untouched.
inline void render_full_picture(melonDS::GPU3D& gpu, melonDS::GPU& views) {
    static decltype(gpu.RenderPolygonRAM) game_list, window_list;
    const unsigned game_count = gpu.RenderNumPolygons,
                   window_count = build_full_picture(gpu, static_cast<int>(gpu.GetRenderWidth()), window_list);
    if (!window_count) {
        return;
    }
    const bool was_frozen = views.FrozenTextureViews;
    views.FrozenTextureViews = true; // the texture memory stays as it is until the picture is drawn
    lend_texture_memory(views, true);
    game_list = gpu.RenderPolygonRAM;
    gpu.RenderPolygonRAM = window_list;
    gpu.RenderNumPolygons = window_count;
    gpu.RenderFrameIdentical = false;
    render_3d_frame(gpu, views);
    gpu.VCount144(views);
    copy_presented_rows(gpu);
    gpu.RenderPolygonRAM = game_list;
    gpu.RenderNumPolygons = game_count;
    gpu.RenderFrameIdentical = false;
    lend_texture_memory(views, false);
    views.FrozenTextureViews = was_frozen;
    presented_rows_mode = dev_full_picture_mode;
    presented_valid = true;
    ++full_pictures_drawn;
}

} // namespace dev_geometry
