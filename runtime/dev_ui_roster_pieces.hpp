#pragma once
// Which of the game's own windows are left out of the 16:9 picture while one of our cards stands in their place.
// Called by dev_geometry.cpp.
//
// The game draws its unit windows on top of the roster. Our card would have to paint floor over them, and that would
// hide units. So the picture is drawn once more without these pieces. Portraits always stay. Units and floor lie
// farther back than any window and are not asked about here.
#include "dev_ui_card.hpp"

#include <algorithm>
#include <cstdint>

namespace dev_ui {

// Columns and rows as in Card. It may reach past the DS screen.
struct HideRect {
    int x0, y0, x1, y1;
};

// Portraits are drawn in 256 colours; windows, letters and name plates are not.
constexpr uint32_t texture_format_256 = 4;
inline bool is_portrait_art(uint32_t texture_param) {
    return ((texture_param >> 26) & 7u) == texture_format_256;
}

// For test pictures: any window piece on the DS screen or at the sides of the wide picture.
constexpr HideRect every_ui_piece{-256, -256, 511, 447};
inline bool is_hidden_piece(const Card& card, uint32_t texture_param) {
    const HideRect& rect = every_ui_piece;
    return !is_portrait_art(texture_param) && card.x0 >= rect.x0 && card.x1 <= rect.x1 && card.y0 >= rect.y0 &&
           card.y1 <= rect.y1;
}

// The place of the game's HP card, which stays beside our unit card. It slides in and out at the left whenever another
// unit is chosen, so it can begin a whole card's width further left.
constexpr HideRect presented_hud_keep{-140, 140, 132, 195};

// The body of the HP card: two pieces side by side, in the same rows on every page and at every step of its way. Only
// what lies on it belongs to the card. The place alone would also keep a button and a corner of a list while the card
// is away.
struct HudPlate {
    static constexpr int top = 144, bottom = 189;
    int x0 = 1, x1 = 0; // nothing found yet

    void add(const Card& card) {
        const HideRect& place = presented_hud_keep;
        if (card.y0 != top || card.y1 != bottom || card.x0 < place.x0 || card.x1 > place.x1) {
            return;
        }
        const bool is_first = x0 > x1;
        x0 = is_first ? card.x0 : std::min(x0, card.x0);
        x1 = is_first ? card.x1 : std::max(x1, card.x1);
    }

    bool holds(const Card& card) const {
        return card.x0 >= x0 && card.x1 <= x1 && card.y0 >= top && card.y1 <= bottom;
    }

    // MARK or GUEST: a word on the upper edge of the card, half above it.
    bool has_word_on_edge(const Card& card) const {
        constexpr int rows_above = 8;
        return card.x0 >= x0 && card.x1 <= x1 && card.y0 >= top - rows_above && card.y0 < top && card.y1 >= top &&
               card.y1 <= bottom;
    }
};

// The crystal over the chosen unit: 12 x 23, cut from a texture of 16 x 32. The pointer in a battle has the same
// shape.
inline bool is_pointer_piece(const Card& card, uint32_t texture_param) {
    const uint32_t width_code = (texture_param >> 20) & 7u;  // 1: 16 columns
    const uint32_t height_code = (texture_param >> 23) & 7u; // 2: 32 rows
    return width_of(card) == 12 && height_of(card) == 23 && width_code == 1u && height_code == 2u;
}

// The game's portrait and HP card go to the left edge of the wide picture. All tiles of the portrait count, also the
// tall ears high above the HP card.
inline bool is_presented_hud(const Card& card, uint32_t texture_param, const HudPlate& plate) {
    const bool is_portrait = is_portrait_art(texture_param) && card.x0 < presented_hud_keep.x1;
    return is_portrait || plate.holds(card);
}

inline bool is_left_out(const Card& card, uint32_t texture_param, const HudPlate& plate) {
    return !is_portrait_art(texture_param) && !is_pointer_piece(card, texture_param) && !plate.holds(card);
}

} // namespace dev_ui
