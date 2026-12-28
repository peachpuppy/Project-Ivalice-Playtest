// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, moved here from dev_geometry.cpp. The polygon list and its types derive from
// melonDS, copyright 2016-2024 melonDS team. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
//
// Looking at the pieces (polygons) of one picture and moving them, for every screen that dev_geometry.cpp rearranges.
// `extra` is the width of one side of the 16:9 picture: the DS picture begins at that column.
#pragma once

#include "GPU3D.h"
#include "dev_ui_card.hpp"
#include "vram.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace dev_geometry {

constexpr int32_t ui_layer_depth = 3000000; // HUD cards ~0.4M-0.6M, target cursor ~1.5K; world >= 13.7M

// This VBlank's list is being dumped (IVALICE_DEV_POLY_DUMP): the layouts then log what they do.
inline bool is_dumping_pieces;
// A menu frame or a menu backdrop was found in the list swapped in at this VBlank.
inline bool menu_seen;

// Box of a polygon in middle-256 coordinates (dev_ui::Card convention).
inline dev_ui::Card card_of(const melonDS::Polygon* piece, int extra) {
    dev_ui::Card card{INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN};
    for (unsigned corner = 0; corner < piece->NumVertices; ++corner) {
        const int x = piece->Vertices[corner]->FinalPosition[0] - extra, y = piece->Vertices[corner]->FinalPosition[1];
        card.x0 = std::min(card.x0, x);
        card.x1 = std::max(card.x1, x - 1);
        card.y0 = std::min(card.y0, y);
        card.y1 = std::max(card.y1, y - 1);
    }
    return card;
}

inline int32_t nearest_depth(const melonDS::Polygon& polygon) {
    return *std::min_element(polygon.FinalZ, polygon.FinalZ + polygon.NumVertices);
}

// The outer corners of an upright piece: screen columns and rows, texture in sixteenths of a texel.
struct FlatPiece {
    int x0 = INT32_MAX, y0 = INT32_MAX, x1 = INT32_MIN, y1 = INT32_MIN;
    int u0 = INT32_MAX, v0 = INT32_MAX, u1 = INT32_MIN, v1 = INT32_MIN;
    explicit FlatPiece(const melonDS::Polygon& piece) {
        for (unsigned i = 0; i < piece.NumVertices; ++i) {
            const melonDS::Vertex& corner = *piece.Vertices[i];
            x0 = std::min(x0, corner.FinalPosition[0]);
            x1 = std::max(x1, corner.FinalPosition[0]);
            y0 = std::min(y0, corner.FinalPosition[1]);
            y1 = std::max(y1, corner.FinalPosition[1]);
            u0 = std::min<int>(u0, corner.TexCoords[0]);
            u1 = std::max<int>(u1, corner.TexCoords[0]);
            v0 = std::min<int>(v0, corner.TexCoords[1]);
            v1 = std::max<int>(v1, corner.TexCoords[1]);
        }
    }
};

inline void move_piece(melonDS::Polygon* piece, int dx, int dy) {
    for (unsigned corner = 0; corner < piece->NumVertices; ++corner) {
        melonDS::Vertex* vertex = piece->Vertices[corner];
        vertex->FinalPosition[0] += dx;
        vertex->HiresPosition[0] += dx * 16;
        vertex->FinalPosition[1] += dy;
        vertex->HiresPosition[1] += dy * 16;
    }
    piece->XTop += dx;
    piece->XBottom += dx;
    piece->YTop += dy;
    piece->YBottom += dy;
}

// Move a set of polygons, each shared vertex once.
inline void move_pieces(melonDS::Polygon* const* pieces, unsigned count, int dx, int dy) {
    static std::array<melonDS::Vertex*, 512> moved;
    unsigned moved_count = 0;
    for (unsigned i = 0; i < count; ++i) {
        melonDS::Polygon* piece = pieces[i];
        for (unsigned corner = 0; corner < piece->NumVertices; ++corner) {
            melonDS::Vertex* vertex = piece->Vertices[corner];
            if (std::find(moved.begin(), moved.begin() + moved_count, vertex) != moved.begin() + moved_count) {
                continue;
            }
            if (moved_count < moved.size()) {
                moved[moved_count++] = vertex;
            }
            vertex->FinalPosition[0] += dx;
            vertex->HiresPosition[0] += dx * 16;
            vertex->FinalPosition[1] += dy;
            vertex->HiresPosition[1] += dy * 16;
        }
        piece->XTop += dx;
        piece->XBottom += dx;
        piece->YTop += dy;
        piece->YBottom += dy;
    }
}

constexpr int hires_steps = 16; // the renderer also keeps each corner's place in sixteenths of a pixel

inline void set_corner_column(melonDS::Vertex& corner, int x) {
    corner.HiresPosition[0] += (x - corner.FinalPosition[0]) * hires_steps;
    corner.FinalPosition[0] = x;
}

inline void set_corner_row(melonDS::Vertex& corner, int y) {
    corner.HiresPosition[1] += (y - corner.FinalPosition[1]) * hires_steps;
    corner.FinalPosition[1] = y;
}

// A piece keeps the place of its highest and lowest corner a second time, which has to follow when the corners move.
inline void update_end_columns(melonDS::Polygon& piece) {
    piece.XTop = piece.Vertices[piece.VTop]->FinalPosition[0];
    piece.XBottom = piece.Vertices[piece.VBottom]->FinalPosition[0];
}

inline void update_end_rows(melonDS::Polygon& piece) {
    piece.YTop = piece.Vertices[piece.VTop]->FinalPosition[1];
    piece.YBottom = piece.Vertices[piece.VBottom]->FinalPosition[1];
}

// Neighbouring pieces share corners. Whoever moves the corners of many pieces asks here first, so that each moves once.
template <size_t N>
class MovedCorners {
    std::array<const melonDS::Vertex*, N> corners;
    size_t count = 0;

public:
    bool is_first_time(const melonDS::Vertex* corner) {
        const auto end = corners.begin() + count;
        if (std::find(corners.begin(), end, corner) != end) {
            return false;
        }
        if (count < corners.size()) {
            corners[count++] = corner;
        }
        return true;
    }
};

// A character cell: one 16x16 quad from a 2-bit, 16-texel-wide strip of rendered characters.
inline bool is_letter(const melonDS::Polygon* piece) {
    return piece->NumVertices == 4 && !piece->Degenerate && ((piece->TexParam >> 26) & 7u) == 2u &&
           ((piece->TexParam >> 20) & 7u) == 1u;
}

inline bool is_letter_cell(const melonDS::Polygon* piece, const dev_ui::Card& card) {
    return is_letter(piece) && card.x1 - card.x0 + 1 == 16 && card.y1 - card.y0 + 1 == 16;
}

inline bool is_letter_strip(const melonDS::Polygon* polygon) { // 2-bit colours, 16 texels wide: a strip of characters
    return ((polygon->TexParam >> 26) & 7u) == 2u && ((polygon->TexParam >> 20) & 7u) == 1u;
}

// Rightmost inked column of a character cell (-1 = blank). 2 bits per texel, 4 texels per byte, low bits first.
inline int last_inked_column(const melonDS::Polygon* piece, const uint8_t* texture_memory) {
    int top_texel = INT32_MAX;
    for (unsigned corner = 0; corner < 4; ++corner) {
        top_texel = std::min<int>(top_texel, piece->Vertices[corner]->TexCoords[1]);
    }
    const uint32_t base = (piece->TexParam & 0xFFFFu) * 8u + static_cast<uint32_t>(std::max(0, top_texel >> 4)) * 4u;
    int right = -1;
    for (uint32_t row = 0; row < 16; ++row) {
        for (int column = 0; column < 16; ++column) {
            if ((texture_memory[(base + row * 4u + static_cast<uint32_t>(column / 4)) & 0x7FFFFu] >>
                 ((column % 4) * 2)) &
                3u) {
                right = std::max(right, column);
            }
        }
    }
    return right;
}

// A blank cell (a space): all 64 bytes of its 16 rows are colour 0.
inline bool is_blank_letter(const melonDS::Polygon* piece, const uint8_t* texture_memory) {
    int top_texel = INT32_MAX;
    for (unsigned corner = 0; corner < 4; ++corner) {
        top_texel = std::min<int>(top_texel, piece->Vertices[corner]->TexCoords[1]);
    }
    const uint32_t base = (piece->TexParam & 0xFFFFu) * 8u + static_cast<uint32_t>(std::max(0, top_texel >> 4)) * 4u;
    for (uint32_t i = 0; i < 64; ++i) {
        if (texture_memory[(base + i) & 0x7FFFFu]) {
            return false;
        }
    }
    return true;
}

// A copy of the texture memory, made when the first letter of a page is looked at.
class TextureCopy {
    std::array<uint8_t, 512 * 1024> memory;
    bool is_read = false;

public:
    void forget() {
        is_read = false;
    }

    const uint8_t* read() {
        if (!is_read) {
            nds_vram_copy_texture(memory.data());
            is_read = true;
        }
        return memory.data();
    }
};

// The gap between the last inked column of a letter and the next letter, as most letters of a text have it. The last
// letter of a row has no next one to measure it from.
class LetterGap {
    std::array<int, 32> seen{};

public:
    void add(int gap) {
        if (gap >= 0 && gap < static_cast<int>(seen.size())) {
            ++seen[static_cast<size_t>(gap)];
        }
    }

    int most_common() const {
        constexpr int usual_gap = 2; // for a text without two letters in a row
        const auto most = std::max_element(seen.begin(), seen.end());
        return *most > 0 ? static_cast<int>(most - seen.begin()) : usual_gap;
    }
};

// Reading order: the rows from top to bottom, and each from left to right. `swap_places(a, b)` exchanges two letters.
template <typename Letters, typename Swap>
inline void sort_for_reading(const Letters& letters, int count, Swap swap_places) {
    for (int unsorted = 1; unsorted < count; ++unsorted) {
        for (int place = unsorted; place > 0; --place) {
            const auto& left = letters[static_cast<size_t>(place - 1)];
            const auto& right = letters[static_cast<size_t>(place)];
            if (left.y < right.y || (left.y == right.y && left.x <= right.x)) {
                break;
            }
            swap_places(static_cast<size_t>(place - 1), static_cast<size_t>(place));
        }
    }
}

// Set a character cell down with its top-left at (x, y) (middle-256 x).
inline void place_letter(melonDS::Polygon* piece, int x, int y, int extra) {
    const dev_ui::Card card = card_of(piece, extra);
    move_piece(piece, x - card.x0, y - card.y0);
}

} // namespace dev_geometry
