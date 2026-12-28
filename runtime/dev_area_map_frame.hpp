#pragma once
// The frame around the area map and the plain parchment behind the map. Called by dev_geometry.cpp.
//
// The game draws the frame from one texture for the DS screen: a border of 6 columns at each side, corners, and thin
// bars between the corners at the top and the bottom. In 16:9 the borders and corners move to the new edges and the
// bars become longer.
#include "dev_ui_card.hpp"

namespace dev_ui {

enum class FramePiece { none, left, right, bar };

inline FramePiece find_frame_piece(const Card& card) {
    const int width = width_of(card);
    if (height_of(card) <= 8 && width > 8 && card.x0 <= 48 && card.x1 >= 248) {
        return FramePiece::bar;
    }
    if (card.x0 == 0 && width <= 48) {
        return FramePiece::left;
    }
    if (card.x1 == 255 && width <= 8) {
        return FramePiece::right;
    }
    return FramePiece::none;
}

// The long border at one side. With both of them on the screen, the frame is there.
inline bool is_frame_border(const Card& card, bool is_right) {
    const bool is_at_edge = is_right ? card.x1 == 255 : card.x0 == 0;
    return width_of(card) == 6 && height_of(card) >= 100 && is_at_edge;
}

// The new column of a corner of a frame piece. `left_end`, `right_end`: the ends of a bar.
inline int frame_vertex_x(FramePiece piece, int x, int left_end, int right_end, int extra) {
    switch (piece) {
        case FramePiece::left: return x - extra;
        case FramePiece::right: return x + extra;
        case FramePiece::bar: return x == left_end ? x - extra : x == right_end ? x + extra : x;
        default: return x;
    }
}

// Behind the map's drawing lies one piece of plain parchment, drawn from two or three columns of its texture. In the
// west and east of the world the drawing ends at the DS screen's edge, and this piece ends a few columns further out:
// black would show beside it. It has one colour, so it can be drawn out. One that ends exactly at the right edge of
// the DS screen is another piece. `texels`: columns of the texture that it uses; a drawing has about one for two
// columns of the screen.
inline bool is_parchment_fill(const Card& card, int texels, int extra) {
    const bool covers_ds_screen = card.y0 <= 0 && card.y1 >= 191 && card.x0 <= 0 && card.x1 > 255;
    const bool ends_inside_wide_picture = card.x0 > -extra || card.x1 < 255 + extra;
    return covers_ds_screen && ends_inside_wide_picture && texels * 16 <= width_of(card);
}

} // namespace dev_ui
