#pragma once
// Clouds or mist over the whole scene are no display of the game. As cards they would touch every display, and none of
// them could move to an edge. Called by dev_geometry.cpp, which leaves them out before plan() (dev_ui_shift.hpp).
#include "dev_ui_card.hpp"

#include <algorithm>
#include <array>

namespace dev_ui {

constexpr int haze_min_rows = 150;

// One layer is one picture at one depth. A message in front of it can cut it into many pieces.
inline bool are_in_one_layer(const Card& a, const Card& b) {
    return a.see_through && b.see_through && a.texture == b.texture;
}

// Haze that is made for 16:9 passes both edges of the DS screen. One that ends there counts only behind the displays,
// or as a sheet of plain colour.
inline bool covers_scene(const Card& layer, const Card& piece) {
    const bool passes_both_edges = layer.x0 < 0 && layer.x1 > 255;
    const bool reaches_both_edges = layer.x0 <= 0 && layer.x1 >= 254;
    const bool may_end_there = piece.behind_displays || piece.band;
    return height_of(layer) >= haze_min_rows && (passes_both_edges || (reaches_both_edges && may_end_there));
}

// Marks the pieces of haze and returns whether there are any.
inline bool find_haze(const Card* cards, int count, std::array<bool, max_cards>& haze) {
    haze.fill(false);
    count = std::min(count, max_cards);
    bool is_found = false;
    for (int i = 0; i < count; ++i) {
        const Card& piece = cards[i];
        if (!piece.see_through || !piece.texture || piece.pointer || haze[slot(i)]) {
            continue;
        }
        Card layer = piece;
        for (int other = 0; other < count; ++other) {
            if (are_in_one_layer(piece, cards[other])) {
                add_to_box(layer, cards[other]);
            }
        }
        if (!covers_scene(layer, piece)) {
            continue;
        }
        is_found = true;
        for (int other = 0; other < count; ++other) {
            haze[slot(other)] = haze[slot(other)] || are_in_one_layer(piece, cards[other]);
        }
    }
    return is_found;
}

} // namespace dev_ui
