// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, moved here from dev_geometry.cpp. The polygon list and its types derive from
// melonDS, copyright 2016-2024 melonDS team. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
//
// Reads the displays of a picture (HUD, windows, messages) out of the game's list, as the cards that dev_ui_shift.hpp
// plans with.
#pragma once

#include "GPU3D.h"
#include "dev_geometry_bands.hpp"
#include "dev_geometry_pieces.hpp"
#include "dev_geometry_system_pages.hpp"
#include "dev_ui_card.hpp"
#include "dev_ui_haze.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace dev_geometry {

// Each card with the number of its piece in the game's list.
struct DisplayCards {
    std::array<dev_ui::Card, dev_ui::max_cards> cards;
    std::array<unsigned, dev_ui::max_cards> piece_numbers;
    int count = 0;

    melonDS::Polygon& piece_of(const melonDS::GPU3D& gpu, int i) const {
        return *gpu.RenderPolygonRAM[piece_numbers[dev_ui::slot(i)]];
    }

    // Takes out each card `i` for which `is_taken(i)` is true.
    template <typename IsTaken>
    void take_out(IsTaken is_taken) {
        int kept = 0;
        for (int i = 0; i < count; ++i) {
            if (!is_taken(i)) {
                cards[dev_ui::slot(kept)] = cards[dev_ui::slot(i)];
                piece_numbers[dev_ui::slot(kept)] = piece_numbers[dev_ui::slot(i)];
                ++kept;
            }
        }
        count = kept;
    }
};

inline bool is_menu_backdrop(const melonDS::Polygon* piece) {
    const auto end = menu_backdrop_pieces.begin() + menu_backdrop_count;
    return std::find(menu_backdrop_pieces.begin(), end, piece) != end;
}

inline bool is_tilted(const melonDS::Polygon& piece, const dev_ui::Card& card, int extra) {
    return dev_ui::is_tilted_picture(
        card, static_cast<int>(piece.NumVertices),
        [&](int corner) { return piece.Vertices[corner]->FinalPosition[0] - extra; },
        [&](int corner) { return piece.Vertices[corner]->FinalPosition[1]; });
}

// The pointer over a tile of the battlefield: 12 by 23 pixels, from a picture of 16 by 32.
inline bool is_tile_pointer(const melonDS::Polygon& piece, const dev_ui::Card& card) {
    constexpr unsigned texels_16 = 1;
    constexpr unsigned texels_32 = 2;
    return dev_ui::width_of(card) == 12 && dev_ui::height_of(card) == 23 &&
           ((piece.TexParam >> 20) & 7u) == texels_16 && ((piece.TexParam >> 23) & 7u) == texels_32;
}

// Which picture a piece is cut from (Card::texture). The slices of one bar lie at different addresses of the texture,
// but have the same palette, format and depth.
inline uint32_t picture_of(const melonDS::Polygon& piece, int32_t depth) {
    const uint32_t format = (piece.TexParam >> 26) & 7u;
    if (!format) {
        return 0;
    }
    const uint32_t palette = static_cast<uint32_t>(piece.TexPalette) & 0x1fffu;
    return palette | format << 13 | (static_cast<uint32_t>(depth) >> 8) << 16 | 1u;
}

// The game draws a display flat: all its corners lie at the same depth. A piece whose corners lie at different depths
// stands in the scene, like the glow of a spell. One half of a large glow can come nearer than the scene's other pieces
// (ui_layer_depth) while the other half stays behind. Taken for a display, the near half would move to the edge alone.
inline bool is_flat(const melonDS::Polygon& piece) {
    const auto [nearest, farthest] = std::minmax_element(piece.FinalZ, piece.FinalZ + piece.NumVertices);
    return *nearest == *farthest;
}

// False: the piece is no display.
inline bool read_card(const melonDS::Polygon& piece, int extra, dev_ui::Card& card) {
    const int32_t depth = nearest_depth(piece);
    if (depth >= ui_layer_depth || !is_flat(piece) || is_menu_backdrop(&piece)) {
        return false;
    }
    card = card_of(&piece, extra);
    const bool is_out_of_view = card.x1 < -extra || card.x0 > 255 + extra; // the big map's (look_beyond_the_view)
    if (is_out_of_view || is_tilted(piece, card, extra)) {
        return false;
    }
    card.x0 = std::max(card.x0, -extra);
    card.x1 = std::min(card.x1, 255 + extra);
    card.pointer = is_tile_pointer(piece, card);
    card.texture = picture_of(piece, depth);
    card.see_through = piece.Translucent;
    card.behind_displays = depth >= dev_ui::display_depth;
    card.depth = depth;
    card.band = is_plain_band(piece, card, extra);
    return true;
}

inline void read_displays(const melonDS::GPU3D& gpu, int extra, DisplayCards& displays) {
    displays.count = 0;
    for (unsigned i = 0; i < gpu.RenderNumPolygons && displays.count < dev_ui::max_cards; ++i) {
        const melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (piece->Degenerate || !piece->NumVertices) {
            continue;
        }
        const size_t at = dev_ui::slot(displays.count);
        if (read_card(*piece, extra, displays.cards[at])) {
            displays.piece_numbers[at] = i;
            ++displays.count;
        }
    }
}

// Haze lies over the whole picture. It stays where it is and holds no display back; only its bands are drawn out.
inline void take_out_haze(const melonDS::GPU3D& gpu, int extra, DisplayCards& displays) {
    static std::array<bool, dev_ui::max_cards> haze;
    if (!dev_ui::find_haze(displays.cards.data(), displays.count, haze)) {
        return;
    }
    for (int i = 0; i < displays.count; ++i) {
        const dev_ui::Card& card = displays.cards[dev_ui::slot(i)];
        if (haze[dev_ui::slot(i)] && card.band) {
            draw_out_sheet(displays.piece_of(gpu, i), card, extra);
        }
    }
    displays.take_out([](int i) { return haze[dev_ui::slot(i)]; });
}

} // namespace dev_geometry
