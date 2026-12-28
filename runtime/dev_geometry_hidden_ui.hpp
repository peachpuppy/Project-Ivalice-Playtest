// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, moved here from dev_geometry.cpp. The polygon list and its types derive from
// melonDS, copyright 2016-2024 melonDS team. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
//
// dev_geometry.cpp can leave out window pieces inside selected rectangles or during test pictures.
// The rectangles use DS coordinates, so hide_ui() runs before the widescreen layout moves any pieces.
#pragma once

#include "dev_geometry_device.hpp"
#include "dev_geometry_pieces.hpp"
#include "dev_ui_roster_pieces.hpp"
#include "dev_video.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace dev_geometry {

// Pictures without the game's displays (dev_ui::is_hidden_piece; off by default).
inline std::array<dev_ui::HideRect, 8> hidden_ui;
inline int hidden_ui_count;
inline void set_hidden_ui(const int* rects, int count) {
    hidden_ui_count = 0;
    for (int i = 0; rects && i < count && hidden_ui_count < static_cast<int>(hidden_ui.size()); ++i) {
        hidden_ui[static_cast<size_t>(hidden_ui_count++)] = {rects[4 * i], rects[4 * i + 1], rects[4 * i + 2],
                                                             rects[4 * i + 3]};
    }
}

// QA (IVALICE_DEV_HIDE_UI=from-to[,from-to], up to 4 ranges): every UI piece but portrait art on those frames.
inline bool is_hidden_for_test() {
    static std::array<std::pair<uint64_t, uint64_t>, 4> ranges{};
    static int count = -1;
    if (count < 0) {
        count = 0;
        const char* text = std::getenv("IVALICE_DEV_HIDE_UI");
        while (text && *text && count < 4) {
            char* end;
            const uint64_t first = std::strtoull(text, &end, 10);
            if (end == text || *end != '-') {
                break;
            }
            text = end + 1;
            const uint64_t last = std::strtoull(text, &end, 10);
            if (end == text || last < first) {
                break;
            }
            ranges[static_cast<size_t>(count++)] = {first, last};
            text = *end == ',' ? end + 1 : end;
        }
        if (count) {
            std::fprintf(stderr, "DEV_HIDE_UI qa ranges=%d\n", count);
        }
    }
    const uint64_t frame = dev_video_frames();
    for (int i = 0; i < count; ++i) {
        if (frame >= ranges[static_cast<size_t>(i)].first && frame <= ranges[static_cast<size_t>(i)].second) {
            return true;
        }
    }
    return false;
}

inline uint64_t hidden_ui_pieces;
inline bool is_portrait_hidden_for_test() {
    static int on = -1;
    if (on < 0) {
        const char* v = std::getenv("IVALICE_DEV_HIDE_UI_PORTRAIT");
        on = v && v[0] == '1' && !v[1];
    }
    return on == 1;
}

inline void hide_ui() {
    const bool is_test = is_hidden_for_test();
    if (!is_test && !hidden_ui_count) {
        return;
    }
    const dev_ui::HideRect* rects = is_test ? &dev_ui::every_ui_piece : hidden_ui.data();
    const int rect_count = is_test ? 1 : hidden_ui_count;
    auto& gpu = device();
    const int side_columns = static_cast<int>(gpu.GetRenderWidth() - 256u) / 2;
    unsigned hidden_count = 0;
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (piece->Degenerate || !piece->NumVertices) {
            continue;
        }
        int32_t depth = INT32_MAX;
        for (unsigned corner = 0; corner < piece->NumVertices; ++corner) {
            depth = std::min(depth, piece->FinalZ[corner]);
        }
        if (depth >= ui_layer_depth) {
            continue; // world geometry: units, plinths, floor
        }
        dev_ui::Card card{INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN};
        for (unsigned corner = 0; corner < piece->NumVertices; ++corner) {
            const int x = piece->Vertices[corner]->FinalPosition[0] - side_columns,
                      y = piece->Vertices[corner]->FinalPosition[1];
            card.x0 = std::min(card.x0, x);
            card.x1 = std::max(card.x1, x - 1);
            card.y0 = std::min(card.y0, y);
            card.y1 = std::max(card.y1, y - 1);
        }
        // QA only (IVALICE_DEV_HIDE_UI_PORTRAIT=1 with IVALICE_DEV_HIDE_UI): the portrait too, to count units and
        // plinths alone.
        const uint32_t texture = is_test && is_portrait_hidden_for_test() ? 0u : piece->TexParam;
        if (dev_ui::is_hidden_piece(card, texture, rects, rect_count)) {
            piece->Degenerate = true;
            ++hidden_ui_pieces;
            ++hidden_count;
        }
    }
    if (is_test) {
        std::fprintf(stderr, "DEV_HIDE_UI frame=%llu hidden=%u total=%llu\n",
                     static_cast<unsigned long long>(dev_video_frames()), hidden_count,
                     static_cast<unsigned long long>(hidden_ui_pieces));
    }
}

} // namespace dev_geometry
