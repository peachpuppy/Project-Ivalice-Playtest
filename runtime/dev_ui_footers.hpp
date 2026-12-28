#pragma once
// The buttons at the lower edge ("Sort" at the left, "Back" at the right) and the panels that slide past behind them.
// A panel that touches a button on its way is another thing. Used by plan() (dev_ui_shift.hpp).
#include "dev_ui_card.hpp"

#include <algorithm>
#include <array>

namespace dev_ui {

constexpr int footer_top = 160;    // a footer begins in this row or lower
constexpr int footer_bottom = 177; // and ends in this one or lower

inline bool is_at_one_edge(const Card& card) {
    return (card.x0 <= 3) != (card.x1 >= 253);
}

inline bool is_in_lower_corner(const Card& card) {
    return card.y0 >= footer_top && card.y1 >= footer_bottom && is_at_one_edge(card);
}

inline bool are_side_pieces(const Card& left, const Card& right) {
    return left.texture && have_same_picture(left, right) && left.y0 == right.y0 && left.y1 == right.y1 &&
           right.x0 == left.x1 + 1;
}

// ---- A page's panel that comes up from below and goes back there (Current Quests)

// The panel is cut from one picture. Its pieces follow each other in depth with small gaps; the header above it can be
// cut from the same picture, but lies much nearer.
constexpr int panel_depth_step = 16384;
struct PagePanel {
    const Card* piece; // its wide middle
    int nearest, farthest;

    bool has_picture_of(const Card& card) const {
        return card.texture && have_same_picture(card, *piece);
    }
    bool has_depth_of(const Card& card) const {
        return card.depth >= nearest && card.depth <= farthest;
    }
};

// The panel around a wide middle piece, found piece on piece.
inline PagePanel find_panel_around(const Card* cards, int count, const Card& middle) {
    PagePanel panel{&middle, middle.depth, middle.depth};
    for (bool has_grown = true; has_grown;) {
        has_grown = false;
        for (int i = 0; i < count; ++i) {
            const int depth = cards[i].depth;
            const bool is_next =
                depth >= panel.nearest - panel_depth_step && depth <= panel.farthest + panel_depth_step;
            if (panel.has_picture_of(cards[i]) && !panel.has_depth_of(cards[i]) && is_next) {
                panel.nearest = std::min(panel.nearest, depth);
                panel.farthest = std::max(panel.farthest, depth);
                has_grown = true;
            }
        }
    }
    return panel;
}

// A wide middle piece with an end at both edges of the DS screen.
inline bool is_middle_of_page_panel(const Card* cards, int count, const std::array<bool, max_cards>& is_bar,
                                    int middle) {
    if (is_bar[slot(middle)] || width_of(cards[middle]) < bar_middle_min_width) {
        return false;
    }
    bool has_left_end = false;
    bool has_right_end = false;
    for (int i = 0; i < count; ++i) {
        if (!is_bar[slot(i)]) {
            has_left_end |= cards[i].x0 <= 4 && are_side_pieces(cards[i], cards[middle]);
            has_right_end |= cards[i].x1 >= 251 && are_side_pieces(cards[middle], cards[i]);
        }
    }
    return has_left_end && has_right_end;
}

// A higher panel has no room between the page's tabs and the footers, so it does not slide past them.
constexpr int page_panel_max_rows = 150;
inline bool has_room_above_footers(const Card* cards, int count, const PagePanel& panel) {
    Card box = *panel.piece;
    for (int i = 0; i < count; ++i) {
        if (panel.has_picture_of(cards[i]) && panel.has_depth_of(cards[i])) {
            add_to_box(box, cards[i]);
        }
    }
    return height_of(box) <= page_panel_max_rows;
}

// The farthest depth of the footers in front of the panel; 0 if there are none. A footer has several pieces side by
// side, and only one of them stands at the edge.
inline int depth_of_footers(const Card* cards, int count, const std::array<bool, max_cards>& is_bar,
                            const PagePanel& panel) {
    int farthest = 0;
    for (int i = 0; i < count; ++i) {
        const Card& card = cards[i];
        const bool is_in_front = card.texture && card.depth < panel.nearest && !panel.has_picture_of(card);
        if (card.pointer || is_bar[slot(i)] || !is_in_front || !is_in_lower_corner(card)) {
            continue;
        }
        farthest = std::max(farthest, card.depth);
        for (int other = 0; other < count; ++other) {
            const Card& next = cards[other];
            const bool is_beside = are_side_pieces(card, next) || are_side_pieces(next, card);
            if (!is_bar[slot(other)] && next.depth < panel.nearest && is_beside) {
                farthest = std::max(farthest, next.depth);
            }
        }
    }
    return farthest;
}

// The game lays the footers out nearer than all of the page, so a depth tells them apart: what is no farther than the
// returned one is a footer. 0 when no such panel is on the screen.
inline int footers_before_panel(const Card* cards, int count, const std::array<bool, max_cards>& is_bar) {
    for (int i = 0; i < count; ++i) {
        if (!is_middle_of_page_panel(cards, count, is_bar, i)) {
            continue;
        }
        const PagePanel panel = find_panel_around(cards, count, cards[i]);
        if (!has_room_above_footers(cards, count, panel)) {
            continue;
        }
        if (const int depth = depth_of_footers(cards, count, is_bar, panel)) {
            return depth;
        }
    }
    return 0;
}

// ---- A button in a lower corner

// The game builds a button or a panel from a left end, a middle and a right end, cut from one picture and side by
// side. The whole of it, found from any of its pieces.
inline Card with_its_side_pieces(const Card* cards, int count, const Card& piece) {
    Card whole = piece;
    for (bool has_grown = true; has_grown;) {
        has_grown = false;
        for (int i = 0; i < count; ++i) {
            const Card& next = cards[i];
            const bool same_rows = next.y0 == piece.y0 && next.y1 == piece.y1;
            const bool is_beside = next.x1 == whole.x0 - 1 || next.x0 == whole.x1 + 1;
            const bool makes_it_wider = next.x0 < whole.x0 || next.x1 > whole.x1; // a piece can have no width at all
            if (have_same_picture(next, piece) && same_rows && is_beside && makes_it_wider && !is_bar_middle(next)) {
                whole.x0 = std::min(whole.x0, next.x0);
                whole.x1 = std::max(whole.x1, next.x1);
                whole.depth = std::max(whole.depth, next.depth);
                has_grown = true;
            }
        }
    }
    return whole;
}

inline bool can_be_corner_button(const Card& piece) {
    constexpr int max_rows = 24; // a tile of a portrait has 32, a letter at most 16
    const bool has_right_size = height_of(piece) > letter_side && height_of(piece) <= max_rows;
    return piece.texture && !piece.see_through && !piece.pointer && is_in_lower_corner(piece) && has_right_size &&
           !is_bar_middle(piece);
}

// While the description's panel of the Shop comes up, it reaches below the screen, and "Back" lies wholly inside its
// rows. It is no part of that bar. True for each piece of such a button and for what is drawn on it.
inline std::array<bool, max_cards> find_corner_buttons(const Card* cards, int count) {
    std::array<bool, max_cards> is_button{};
    for (int end = 0; end < count; ++end) {
        if (!can_be_corner_button(cards[end])) {
            continue;
        }
        const Card button = with_its_side_pieces(cards, count, cards[end]);
        const bool is_in_front_of_bar = std::any_of(cards, cards + count, [&](const Card& bar) {
            const bool overlaps = bar.y1 >= button.y0 && bar.x0 <= button.x1 && bar.x1 >= button.x0;
            return is_bar_middle(bar) && bar.depth > button.depth && overlaps;
        });
        for (int i = 0; is_in_front_of_bar && i < count; ++i) {
            const Card& card = cards[i];
            const bool lies_on = card.x0 >= button.x0 - 2 && card.x1 <= button.x1 + 2 && card.y0 >= button.y0 - 2 &&
                                 card.y1 <= button.y1 + 2;
            if (!card.pointer && lies_on && card.depth <= button.depth) {
                is_button[slot(i)] = true;
            }
        }
    }
    return is_button;
}

} // namespace dev_ui
