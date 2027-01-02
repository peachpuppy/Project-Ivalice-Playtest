#pragma once
// A text window of the game that is as wide as the DS screen (Help, a message) is no part of what it touches.
//
// plan() takes what touches for one card, and a card that reaches both edges of the DS screen stays in the middle. Help
// over View Equipment ends in the first rows of the list below it. So the list stayed at its DS place, half under our
// panel, and the Unit Menu, which the game keeps waiting beyond the right edge, was seen on top of it.
//
// The game's memory says where the window will stand once open. It grows from its centre, so its frame has the same
// centre all the time. What lies inside the frame and not behind it belongs to the window.
#include "dev_ui_card.hpp"
#include "dev_ui_card_window.hpp"
#include "dev_ui_windows.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>

namespace dev_ui {

// Help, a message: a closed frame that ends a few columns before both edges, in columns 2 and 253 or 4 and 250. A long
// speech bubble is as wide, but it is open at the side of its portrait and reaches the edge there, where it belongs.
inline bool is_as_wide_as_the_screen(const Window& window) {
    constexpr int margin = 5;
    const int last = window.x + window.w - 1;
    const bool touches_an_edge = window.x <= 0 || last >= 255;
    return !window.centre && !touches_an_edge && window.x <= margin && last >= 255 - margin;
}

inline bool is_inside(const Card& piece, const Card& box) {
    return piece.x0 >= box.x0 && piece.x1 <= box.x1 && piece.y0 >= box.y0 && piece.y1 <= box.y1;
}

inline bool has_same_centre(const Card& one, const Card& other) {
    constexpr int tolerance = 4; // of twice the distance: rounding while the window grows
    const int columns = (one.x0 + one.x1) - (other.x0 + other.x1);
    const int rows = (one.y0 + one.y1) - (other.y0 + other.y1);
    return std::abs(columns) <= tolerance && std::abs(rows) <= tolerance;
}

// The frame that is drawn now, at the depth of its farthest piece. empty_box if the window is not drawn.
inline Card find_window_frame(const Card* cards, int count, const Window& window) {
    const Card open_box{window.x - 1, window.y - 1, window.x + window.w, window.y + window.h};
    Card widest = empty_box;
    for (int first = 0; first < count; ++first) {
        if (!cards[first].texture || cards[first].pointer || !is_inside(cards[first], open_box)) {
            continue;
        }
        Card frame = empty_box;
        int pieces = 0;
        for (int k = 0; k < count; ++k) {
            const bool same_window = std::abs(cards[k].depth - cards[first].depth) <= same_window_depth;
            if (same_window && have_same_picture(cards[first], cards[k]) && is_inside(cards[k], open_box)) {
                add_to_box(frame, cards[k]);
                frame.depth = std::max(frame.depth, cards[k].depth);
                ++pieces;
            }
        }
        const bool is_wider = widest.x0 > widest.x1 || width_of(frame) > width_of(widest);
        if (pieces > 1 && has_same_centre(frame, open_box) && is_wider) {
            widest = frame;
        }
    }
    return widest;
}

// For every card the number of the window it belongs to, from 1; 0 for none. plan() lets the pieces of a window join
// only each other.
inline std::array<uint8_t, max_cards> find_wide_window_pieces(const Card* cards, int count, const Window* windows,
                                                              int window_count) {
    std::array<uint8_t, max_cards> result{};
    count = std::min(count, max_cards);
    for (int number = 0; number < window_count; ++number) {
        if (!is_as_wide_as_the_screen(windows[number])) {
            continue;
        }
        const Card frame = find_window_frame(cards, count, windows[number]);
        for (int k = 0; k < count; ++k) {
            const int column = (cards[k].x0 + cards[k].x1) / 2; // a letter's empty half can reach over the frame
            const int row = (cards[k].y0 + cards[k].y1) / 2;
            const bool lies_in_frame = column >= frame.x0 && column <= frame.x1 && row >= frame.y0 && row <= frame.y1;
            if (lies_in_frame && !cards[k].pointer && cards[k].depth <= frame.depth) {
                result[slot(k)] = static_cast<uint8_t>(number + 1);
            }
        }
    }
    return result;
}

// Such a window stands in the middle, always. Some of them begin or end a few columns nearer to one edge, and their
// text can reach past the frame. By its box alone plan() would take one for a display at that edge, and a message whose
// text changes would go from one edge to the other. Called after plan() and place_windows().
inline void keep_wide_windows_centred(const std::array<uint8_t, max_cards>& window, int window_count, Result& result) {
    for (size_t i = 0; i < window.size(); ++i) {
        if (window[i] && window[i] <= window_count) { // higher numbers are no windows (dev_ui_list_over_portrait.hpp)
            result.dx[i] = 0;
        }
    }
}

} // namespace dev_ui
