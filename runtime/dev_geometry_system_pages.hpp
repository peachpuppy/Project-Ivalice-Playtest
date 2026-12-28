// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, moved here from dev_geometry.cpp. The polygon list and its types derive from
// melonDS, copyright 2016-2024 melonDS team. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
//
// The pages for saving and loading in 16:9: the plain backdrop behind them, which other menus have too, and their
// header bar. The Config page is in dev_geometry_config_page.hpp. The rules are in dev_ui_system.hpp.
#pragma once

#include "GPU3D.h"
#include "dev_geometry_pieces.hpp"
#include "dev_ui_card.hpp"
#include "dev_ui_system.hpp"
#include "dev_wide_clip.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

namespace dev_geometry {

// pictures whose Save/Load header bar spans the 16:9 width (lay_out_save_header)
inline unsigned save_header_frames;

// Menu backdrop: a plain untextured quad over exactly the old
// 4:3 width with one colour per row (vertical gradient only), at screen-card
// depth. Returns the rows it covers, 0 if the polygon is not one.
inline int menu_backdrop_rows(const melonDS::Polygon* piece, int extra) {
    if (piece->Degenerate || piece->NumVertices != 4 || piece->PerspectiveProjection ||
        ((piece->TexParam >> 26) & 7u) != 0) {
        return 0;
    }
    const dev_ui::Card card = card_of(piece, extra);
    if (card.x0 != 0 || !dev_wide_clip::ds_right_edge(card.x1 + 1, 0) || card.y1 - card.y0 + 1 < 48) {
        return 0;
    }
    for (unsigned first = 0; first < 4; ++first) {
        for (unsigned second = 0; second < 4; ++second) {
            const melonDS::Vertex* vertex = piece->Vertices[first];
            const melonDS::Vertex* other = piece->Vertices[second];
            if (vertex->FinalPosition[1] == other->FinalPosition[1] &&
                !std::equal(vertex->FinalColor, vertex->FinalColor + 3, other->FinalColor)) {
                return 0;
            }
        }
    }
    return card.y1 - card.y0 + 1;
}

// Menu backdrop quads stretched this VBlank: not screen cards for the edge mover (as one
// full-screen "bar" they kept every card on the save page in place).
inline std::array<const melonDS::Polygon*, 8> menu_backdrop_pieces;
inline unsigned menu_backdrop_count;

inline bool has_menu_backdrop(melonDS::GPU3D& gpu, int extra) {
    int rows = 0;
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        rows += menu_backdrop_rows(gpu.RenderPolygonRAM[i], extra);
    }
    return rows >= 150;
}

// Stretch the menu backdrop quads to the 16:9 edges (colours kept: vertical gradient).
inline void widen_menu_backdrop(melonDS::GPU3D& gpu, int extra) {
    menu_backdrop_count = 0;
    if (!has_menu_backdrop(gpu, extra)) {
        return;
    }
    menu_seen = true;
    const int width = static_cast<int>(gpu.GetRenderWidth());
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (!menu_backdrop_rows(piece, extra)) {
            continue;
        }
        if (menu_backdrop_count < menu_backdrop_pieces.size()) {
            menu_backdrop_pieces[menu_backdrop_count++] = piece;
        }
        for (unsigned corner = 0; corner < 4; ++corner) {
            melonDS::Vertex* vertex = piece->Vertices[corner];
            const int x = vertex->FinalPosition[0];
            const int new_x = x == extra ? 0 : dev_wide_clip::ds_right_edge(x, extra) ? width : x;
            vertex->FinalPosition[0] = new_x;
            vertex->HiresPosition[0] += (new_x - x) * 16;
        }
        piece->XTop = piece->Vertices[piece->VTop]->FinalPosition[0];
        piece->XBottom = piece->Vertices[piece->VBottom]->FinalPosition[0];
    }
}

// The Save and Load header normally has nine pieces. Leave crowded rows alone.
struct SaveHeader {
    static constexpr unsigned max_pieces = 32;
    std::array<melonDS::Polygon*, max_pieces> pieces;
    unsigned count = 0;
    dev_ui_system::Box bar{INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN};
};

// Each piece can have a different depth. Gather the textured quads in the top rows after the edge move.
inline bool read_save_header(const melonDS::GPU3D& gpu, int extra, SaveHeader& header) {
    constexpr int last_header_row = 32; // bottom limit of dev_ui_system::header_bar
    constexpr int last_ds_column = 255;
    constexpr unsigned min_pieces = 3; // two ends and a middle
    auto& bar = header.bar;
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (piece->Degenerate || piece->NumVertices != 4 || piece->PerspectiveProjection ||
            !((piece->TexParam >> 26) & 7u)) {
            continue;
        }
        if (nearest_depth(*piece) >= ui_layer_depth) {
            continue;
        }
        const dev_ui::Card card = card_of(piece, extra);
        if (is_letter_cell(piece, card) || card.y1 > last_header_row || card.x0 < 0 || card.x1 > last_ds_column) {
            continue;
        }
        if (header.count == header.pieces.size()) {
            return false;
        }
        header.pieces[header.count++] = piece;
        bar.x0 = std::min(bar.x0, card.x0);
        bar.y0 = std::min(bar.y0, card.y0);
        bar.x1 = std::max(bar.x1, card.x1);
        bar.y1 = std::max(bar.y1, card.y1);
    }
    return header.count >= min_pieces && dev_ui_system::header_bar(bar);
}

// The last piece along the left edge sets the width of both ends.
inline int save_header_end_width(const SaveHeader& header, int extra) {
    int width = 0;
    for (unsigned i = 0; i < header.count; ++i) {
        const dev_ui::Card card = card_of(header.pieces[i], extra);
        if (card.x0 == header.bar.x0) {
            width = dev_ui::width_of(card);
        }
    }
    return width;
}

// Only the middle grows. The game already spreads a few texels over that part of the bar.
inline void widen_save_header(const SaveHeader& header, int extra, int end_columns) {
    const dev_ui_system::Box wide = dev_ui_system::wide_help_box(header.bar, extra);
    const int old_left = header.bar.x0 + extra;
    const int old_right = header.bar.x1 + 1 + extra;
    const int new_left = wide.x0 + extra;
    const int new_right = wide.x1 + 1 + extra;
    const auto new_column = [&](int x) {
        if (x == old_left || x == old_left + end_columns) {
            return new_left + (x - old_left);
        }
        if (x == old_right || x == old_right - end_columns) {
            return new_right - (old_right - x);
        }
        return x;
    };

    MovedCorners<4 * SaveHeader::max_pieces> moved;
    for (unsigned i = 0; i < header.count; ++i) {
        melonDS::Polygon& piece = *header.pieces[i];
        for (unsigned corner = 0; corner < 4; ++corner) {
            melonDS::Vertex& vertex = *piece.Vertices[corner];
            if (moved.is_first_time(&vertex)) {
                set_corner_column(vertex, new_column(vertex.FinalPosition[0]));
            }
        }
        update_end_columns(piece);
    }
}

inline void lay_out_save_header(melonDS::GPU3D& gpu, int extra) {
    SaveHeader header;
    if (!read_save_header(gpu, extra, header)) {
        return;
    }
    constexpr int max_end_columns = 16; // the usual ends are eight pixels wide
    const int end_columns = save_header_end_width(header, extra);
    if (end_columns <= 0 || end_columns > max_end_columns) {
        return;
    }
    widen_save_header(header, extra, end_columns);
    ++save_header_frames;
}

} // namespace dev_geometry
