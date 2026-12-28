#pragma once
// Two panels of the same size, side by side in the middle of the DS screen, are one page and stay there together.
//
// The Results page after a battle has two columns of such panels. The left one begins at column 5, the right one ends at
// column 253. plan() sends to the edge of the wide picture what lies within three columns of the DS screen's edge: only the
// right column went, and the page leaned to one side. In French a wider "NIVEAU" joins the two columns, and both went.
//
// A pair that goes apart evenly is meant to: in an attack's preview the attacker goes to the left edge and the target to
// the right one.
#include "dev_ui_card.hpp"
#include "dev_ui_footers.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>

namespace dev_ui {

constexpr int least_panel_columns = 64; // a button is narrower
constexpr int least_panel_rows = 30;
constexpr int widest_panel_gap = 16;
constexpr int centre_margin = 6; // the page need not stand exactly in the middle

struct Panel {
    Card box;
    int group = 0; // Result::root of its pieces
    int move = 0;  // Result::dx of its pieces
};

inline bool stand_side_by_side(const Card& left, const Card& right) {
    const bool same_picture = ((left.texture ^ right.texture) & 0xffffu) == 0;
    const bool same_size = left.y0 == right.y0 && left.y1 == right.y1 && left.x1 - left.x0 == right.x1 - right.x0;
    const int gap = right.x0 - left.x1 - 1;
    const bool is_centred = std::abs(left.x0 + right.x1 - 255) <= centre_margin;
    return same_picture && same_size && gap >= 0 && gap <= widest_panel_gap && is_centred;
}

// Every piece of a panel gives the whole panel, so a panel can be in the list more than once.
inline int find_panels(const Card* cards, int count, const Result& result, std::array<Panel, max_cards>& panels) {
    int found = 0;
    for (int k = 0; k < count; ++k) {
        const Card& piece = cards[k];
        const size_t index = static_cast<size_t>(k);
        if (!piece.texture || piece.pointer || result.bar[index] || piece.y1 - piece.y0 + 1 < least_panel_rows) {
            continue;
        }
        const Card box = with_its_side_pieces(cards, count, piece);
        if (box.x1 - box.x0 + 1 >= least_panel_columns) {
            panels[static_cast<size_t>(found++)] = {box, result.group[index], result.dx[index]};
        }
    }
    return found;
}

inline void take_back_move(int group, int count, Result& result) {
    for (int k = 0; k < count; ++k) {
        const size_t index = static_cast<size_t>(k);
        if (!result.bar[index] && result.group[index] == group) {
            result.dx[index] = 0;
        }
    }
}

// After plan(). A pair that does not go apart evenly stays, with everything that lies on it.
inline void keep_panel_pairs_together(const Card* cards, int count, Result& result) {
    static std::array<Panel, max_cards> panels;
    count = std::min(count, max_cards);
    const int panel_count = find_panels(cards, count, result, panels);
    for (int a = 0; a < panel_count; ++a) {
        for (int b = 0; b < panel_count; ++b) {
            const Panel& left = panels[static_cast<size_t>(a)];
            const Panel& right = panels[static_cast<size_t>(b)];
            const bool go_apart_evenly = left.move == -right.move;
            if (!go_apart_evenly && stand_side_by_side(left.box, right.box)) {
                take_back_move(left.group, count, result);
                take_back_move(right.group, count, result);
            }
        }
    }
}

} // namespace dev_ui
