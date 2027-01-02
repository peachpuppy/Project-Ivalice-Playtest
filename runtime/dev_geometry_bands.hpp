// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, moved here from dev_geometry.cpp. The polygon list and its types derive from
// melonDS, copyright 2016-2024 melonDS team. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
//
// Displays that go from one edge of the picture to the other in 16:9: plain bands and bars whose ends are drawn out,
// and the band of COMPLETE!. A word drawn as one picture is never drawn out.
#pragma once

#include "GPU3D.h"
#include "dev_full_picture.hpp"
#include "dev_geometry_added_pieces.hpp"
#include "dev_geometry_pieces.hpp"
#include "dev_ui_bar_ends.hpp"
#include "dev_ui_card.hpp"
#include "dev_ui_plain_band.hpp"
#include "dev_ui_word_picture.hpp"
#include "vram.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace dev_geometry {

// Is this wide card a word drawn as one picture (dev_ui_word_picture.hpp)? Its ends are never drawn out.
inline bool is_word_picture(const melonDS::Polygon& polygon) {
    constexpr unsigned a3i5 = 1;
    constexpr unsigned a5i3 = 6;
    constexpr int smallest_size = 8; // a texture is 8 << size texels wide and high
    constexpr int widest = 256;
    const unsigned format = (polygon.TexParam >> 26) & 7u;
    const int texture_width = smallest_size << ((polygon.TexParam >> 20) & 7u);
    const int texture_rows = smallest_size << ((polygon.TexParam >> 23) & 7u);
    if ((format != a3i5 && format != a5i3) || texture_width != widest) {
        return false;
    }
    static uint32_t known_picture;
    static uint64_t known_generation = UINT64_MAX;
    static bool known_answer;
    if (known_picture == polygon.TexParam && known_generation == nds_vram_texture_generation()) {
        return known_answer;
    }
    static std::array<uint8_t, 512 * 1024> texture_memory;
    nds_vram_copy_texture(texture_memory.data());
    const size_t start = static_cast<size_t>(polygon.TexParam & 0xffffu) << 3;
    const size_t length = static_cast<size_t>(texture_width) * static_cast<size_t>(texture_rows);
    const int alpha_shift = format == a3i5 ? 5 : 3;
    known_answer = start + length <= texture_memory.size() &&
                   dev_ui::has_empty_ends(texture_memory.data() + start, texture_width, texture_rows, alpha_shift);
    known_picture = polygon.TexParam;
    known_generation = nds_vram_texture_generation();
    return known_answer;
}

// The texture memory as it is now, for looking at the pictures themselves. Copied again only after it has changed.
inline const uint8_t* texture_memory_now() {
    static std::array<uint8_t, 512 * 1024> memory;
    static uint64_t copied_generation = UINT64_MAX;
    if (copied_generation != nds_vram_texture_generation()) {
        copied_generation = nds_vram_texture_generation();
        nds_vram_copy_texture(memory.data());
    }
    return memory.data();
}

inline bool has_one_colour_per_row(const melonDS::Polygon& polygon, const full_picture::Quad& quad) {
    for (unsigned a = 0; a < 4; ++a) {
        for (unsigned b = a + 1; b < 4; ++b) {
            const melonDS::Vertex& first = *polygon.Vertices[a];
            const melonDS::Vertex& second = *polygon.Vertices[b];
            const bool is_same_row = first.FinalPosition[1] == second.FinalPosition[1];
            if (is_same_row && !std::equal(first.FinalColor, first.FinalColor + 3, second.FinalColor)) {
                return false;
            }
        }
    }
    constexpr unsigned no_texture = 0;
    constexpr unsigned a3i5 = 1; // the two formats with one byte a texel and their own opacity
    constexpr unsigned a5i3 = 6;
    const unsigned format = full_picture::texture_format(polygon.TexParam);
    if (format == no_texture) {
        return true;
    }
    const int width = full_picture::texture_width(polygon.TexParam);
    const int height = full_picture::texture_height(polygon.TexParam);
    const unsigned address = full_picture::texture_address(polygon.TexParam);
    if ((format != a3i5 && format != a5i3) || address + static_cast<unsigned>(width * height) > 512u * 1024u) {
        return false;
    }
    constexpr int texel = 16; // texture coordinates count sixteenths
    const dev_ui::TexelArea area{std::min(quad.s0, quad.s1) / texel, (std::max(quad.s0, quad.s1) + texel - 1) / texel,
                                 std::min(quad.t0, quad.t1) / texel, (std::max(quad.t0, quad.t1) + texel - 1) / texel};
    return dev_ui::has_plain_rows(texture_memory_now() + address, width, height, area);
}

inline bool is_plain_band(const melonDS::Polygon& polygon, const dev_ui::Card& card, int extra) {
    full_picture::Quad quad;
    return card.see_through && !card.pointer && dev_ui::is_band_place(card, extra) &&
           full_picture::quad_of(polygon, quad) && has_one_colour_per_row(polygon, quad);
}

// Moves the left and the right end of an upright piece by so many columns; what lies between is drawn out.
inline void draw_out_ends(melonDS::Polygon& polygon, const dev_ui::Card& card, int extra, int left, int right) {
    constexpr int hires_steps = 16;
    const int left_end = card.x0 + extra;
    const int right_end = card.x1 + 1 + extra; // vertices stand behind the last column
    const auto columns_for = [&](int x) {
        return x == right_end ? right : x == left_end ? left : 0;
    };
    for (unsigned corner = 0; corner < polygon.NumVertices; ++corner) {
        melonDS::Vertex& vertex = *polygon.Vertices[corner];
        const int columns = columns_for(vertex.FinalPosition[0]);
        vertex.FinalPosition[0] += columns;
        vertex.HiresPosition[0] += columns * hires_steps;
    }
    polygon.XTop += columns_for(polygon.XTop);
    polygon.XBottom += columns_for(polygon.XBottom);
}

// Cuts columns off the left and the right end of an upright piece. Its picture is cut with it, not squeezed. A piece
// of which nothing is left is not drawn.
inline void cut_ends(melonDS::Polygon& polygon, const dev_ui::Card& card, int extra, int left, int right) {
    full_picture::Quad quad;
    if (!full_picture::quad_of(polygon, quad)) {
        return;
    }
    const int texels = quad.s1 - quad.s0;
    const int width = quad.x1 - quad.x0;
    if (left + right >= width) {
        polygon.Degenerate = true;
        return;
    }
    for (unsigned corner = 0; corner < polygon.NumVertices; ++corner) {
        melonDS::Vertex& vertex = *polygon.Vertices[corner];
        const bool is_right = vertex.FinalPosition[0] == quad.x1;
        const int texture_column = is_right ? quad.s1 - texels * right / width : quad.s0 + texels * left / width;
        vertex.TexCoords[0] = static_cast<int16_t>(texture_column);
    }
    draw_out_ends(polygon, card, extra, left, -right);
}

inline void draw_out_sheet(melonDS::Polygon& polygon, const dev_ui::Card& card, int extra) {
    const int left = dev_ui::band_left(card, extra) - card.x0;
    const int right = dev_ui::band_right(card, extra) - card.x1;
    draw_out_ends(polygon, card, extra, left, right);
}

// The game's own rectangle under the COMPLETE! band as it was (widen_complete_band): put back before the next picture,
// so a picture the game shows twice is laid out from the same start.
struct BandUndo {
    melonDS::Polygon* piece = nullptr;
    melonDS::Polygon was;
    std::array<melonDS::Vertex, 4> corner;
    void restore() {
        if (!piece) {
            return;
        }
        *piece = was;
        for (unsigned i = 0; i < 4; ++i) {
            *was.Vertices[i] = corner[i];
        }
        piece = nullptr;
    }
};
inline BandUndo band_undo;

constexpr int complete_band_width = dev_ui::ds_last_column + 1;
constexpr unsigned complete_band_copies = 3; // left extension, right extension and slanted end
constexpr unsigned complete_band_a3i5 = 1;
constexpr unsigned complete_band_a5i3 = 6;

// An upright band samples one texel per pixel. All four corners must agree on the first row in the texture.
inline int complete_band_texture_row(const melonDS::Polygon& piece, int extra, int top, int rows) {
    constexpr int texel = 16; // texture coordinates count sixteenths
    int texture_row = -1;
    for (unsigned corner = 0; corner < 4; ++corner) {
        const melonDS::Vertex& vertex = *piece.Vertices[corner];
        const int x = vertex.FinalPosition[0] - extra;
        const int y = vertex.FinalPosition[1] - top;
        if ((x != 0 && x != complete_band_width) || (y != 0 && y != rows) ||
            vertex.TexCoords[0] != x * texel || (vertex.TexCoords[1] & (texel - 1))) {
            return -1;
        }
        const int first_row = vertex.TexCoords[1] / texel - y;
        if (first_row < 0 || (texture_row >= 0 && texture_row != first_row)) {
            return -1;
        }
        texture_row = first_row;
    }
    return texture_row;
}

// Several bands can share a texture. Reuse a split only for the same rows of the same version.
inline int complete_band_flat_column(uint32_t texture, int texture_row, int rows) {
    constexpr int width = complete_band_width;
    static uint32_t seen_texture;
    static uint64_t seen_generation = UINT64_MAX;
    static int seen_row;
    static int seen_rows;
    static int flat_column;
    if (seen_texture != texture || seen_generation != nds_vram_texture_generation() ||
        seen_row != texture_row || seen_rows != rows) {
        static std::array<uint8_t, 512 * 1024> texture_memory;
        nds_vram_copy_texture(texture_memory.data());
        const size_t address = full_picture::texture_address(texture) + static_cast<size_t>(texture_row) * width;
        const int alpha_shift = full_picture::texture_format(texture) == complete_band_a3i5 ? 5 : 3;
        flat_column = address + static_cast<size_t>(rows) * width <= texture_memory.size()
                          ? dev_ui::find_flat_column(texture_memory.data() + address, width, width, rows, alpha_shift)
                          : 0;
        seen_texture = texture;
        seen_generation = nds_vram_texture_generation();
        seen_row = texture_row;
        seen_rows = rows;
    }
    return flat_column;
}

// Read every part from the saved corners because the first part changes the original rectangle in place.
inline void split_complete_band(melonDS::GPU3D& gpu, melonDS::Polygon* piece, int flat_column, int extra) {
    constexpr int hires_steps = 16;
    const auto pieces = dev_ui::band_pieces(flat_column, complete_band_width, extra);
    band_undo.piece = piece;
    band_undo.was = *piece;
    for (unsigned corner = 0; corner < 4; ++corner) {
        band_undo.corner[corner] = *piece->Vertices[corner];
    }
    const melonDS::Polygon& whole = band_undo.was;
    const auto& corners = band_undo.corner;
    first_added_piece = gpu.RenderNumPolygons;
    for (unsigned i = 0; i < pieces.size(); ++i) {
        melonDS::Polygon& part = i ? added_pieces[i - 1] : *piece;
        if (i) {
            part = whole;
        }
        for (unsigned corner = 0; corner < 4; ++corner) {
            melonDS::Vertex& vertex = i ? added_corners[(i - 1) * 4 + corner] : *piece->Vertices[corner];
            const bool is_left = corners[corner].FinalPosition[0] == extra;
            const int x = (is_left ? pieces[i].x0 : pieces[i].x1) + extra;
            const int columns = x - corners[corner].FinalPosition[0];
            vertex = corners[corner];
            vertex.FinalPosition[0] = x;
            vertex.HiresPosition[0] += columns * hires_steps;
            vertex.TexCoords[0] = static_cast<int16_t>(is_left ? pieces[i].texture_left : pieces[i].texture_right);
            part.Vertices[corner] = &vertex;
        }
        part.XTop = part.Vertices[part.VTop]->FinalPosition[0];
        part.XBottom = part.Vertices[part.VBottom]->FinalPosition[0];
        if (i) {
            gpu.RenderPolygonRAM[first_added_piece + i - 1] = &part;
        }
    }
    gpu.RenderNumPolygons = first_added_piece + complete_band_copies;
    added_piece_count = complete_band_copies;
}

// The COMPLETE! band from edge to edge (dev_ui::find_flat_column): the game's rectangle keeps the letters, three copies
// of it are added to this picture's list. They share its polygon id, so nothing is blended twice where they meet.
// `may_add_pieces`: no summon with side pictures is on, which adds pieces of its own.
inline bool widen_complete_band(melonDS::GPU3D& gpu, melonDS::Polygon* piece, const dev_ui::Card& card, int extra,
                                bool may_add_pieces) {
    const unsigned format = full_picture::texture_format(piece->TexParam);
    const int rows = card.y1 - card.y0 + 1;
    if (card.x0 != 0 || card.x1 != dev_ui::ds_last_column || rows > dev_ui::low_bar_max_rows ||
        piece->NumVertices != 4 || (format != complete_band_a3i5 && format != complete_band_a5i3) ||
        full_picture::texture_width(piece->TexParam) != complete_band_width) {
        return false;
    }
    if (!may_add_pieces || added_piece_count ||
        gpu.RenderNumPolygons + complete_band_copies > gpu.RenderPolygonRAM.size()) {
        return false;
    }
    const int texture_row = complete_band_texture_row(*piece, extra, card.y0, rows);
    if (texture_row < 0) {
        return false;
    }
    const int flat_column = complete_band_flat_column(piece->TexParam, texture_row, rows);
    if (!flat_column) {
        return false;
    }
    split_complete_band(gpu, piece, flat_column, extra);
    if (is_dumping_pieces) {
        std::fprintf(stderr, "DEV_UI_BAND split=%d rows=%d texture_row=%d\n", flat_column, rows, texture_row);
    }
    return true;
}

} // namespace dev_geometry
