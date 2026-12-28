#pragma once
// Which cards of a picture hang together: the pieces of one window and what lies on it.
//
// The game draws a window as several pieces: corners, edges and the middle, or two round ends and a bar between them.
// Letters and icons lie on top. On the DS all of it moves as one thing, so in 16:9 it must have one shift as well,
// whatever is known of each piece. Pure logic (tests/dev_ui_card_window_test.cpp).
#include "dev_ui_card.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>

namespace dev_ui {

constexpr int same_window_depth = 16384;         // the pieces of a window lie one or two steps of 4096 apart

inline bool is_thin_line(const Card& card) {
    constexpr int line_thickness = 3;
    return std::min(card.x1 - card.x0, card.y1 - card.y0) < line_thickness;
}

// While a window moves, rounding can leave an empty row between two of its pieces. Lines have to touch: two of them
// come close to each other behind "Commence" and are no window, also in the picture in which they are equally long.
inline bool are_side_by_side(const Card& a, const Card& b) {
    if (!is_thin_line(a) && !is_thin_line(b)) {
        return are_close(a, b);
    }
    return a.x0 <= b.x1 + 1 && b.x0 <= a.x1 + 1 && a.y0 <= b.y1 + 1 && b.y0 <= a.y1 + 1;
}

// The pieces have the same picture and stand beside each other in the same rows, or above each other in the same
// columns.
inline bool are_pieces_of_one(const Card& a, const Card& b) {
    const bool same_picture = ((a.texture ^ b.texture) & palette_and_format) == 0;
    const bool same_rows = a.y0 == b.y0 && a.y1 == b.y1;
    const bool same_columns = a.x0 == b.x0 && a.x1 == b.x1;
    const bool same_depth = std::abs(a.depth - b.depth) <= same_window_depth;
    return same_picture && same_depth && (same_rows || same_columns) && are_side_by_side(a, b);
}

class CardWindows {
public:
    // `may_join(a, b)`: whether these two cards can be in one window at all.
    template <class MayJoin> CardWindows(const Card* cards, int count, const MayJoin& may_join) {
        for (int k = 0; k < count; ++k) {
            next_[slot(k)] = k;
        }
        join_pieces(cards, count, may_join);
        measure_windows(cards, count);
        join_what_lies_on_top(count, may_join);
    }

    // The same number for every card of one window: the index of one of them.
    int of(int k) const {
        while (next_[slot(k)] != k) {
            k = next_[slot(k)];
        }
        return k;
    }

private:
    struct Box {
        int x0 = 0, y0 = 0, x1 = -1, y1 = -1;
        bool behind_displays = false; // a backdrop, farther away than every display

        int area() const {
            return (x1 - x0 + 1) * (y1 - y0 + 1);
        }
    };

    std::array<int, max_cards> next_{}; // leads from each card to the one that stands for its window
    std::array<Box, max_cards> box_{};  // around the whole window; only for the card that stands for it

    static size_t slot(int k) {
        return static_cast<size_t>(k);
    }

    template <class MayJoin> void join_pieces(const Card* cards, int count, const MayJoin& may_join) {
        for (int a = 0; a < count; ++a) {
            for (int b = a + 1; b < count; ++b) {
                if (are_pieces_of_one(cards[a], cards[b]) && may_join(a, b)) {
                    next_[slot(of(b))] = of(a);
                }
            }
        }
    }

    void measure_windows(const Card* cards, int count) {
        for (int k = 0; k < count; ++k) {
            const Card& card = cards[k];
            Box& box = box_[slot(of(k))];
            if (box.x1 < box.x0) {
                box = {card.x0, card.y0, card.x1, card.y1, card.behind_displays};
                continue;
            }
            box = {std::min(box.x0, card.x0), std::min(box.y0, card.y0),
                   std::max(box.x1, card.x1), std::max(box.y1, card.y1), box.behind_displays};
        }
    }

    // At least half of it: a box that only reaches over the edge of a banner is no part of the banner. Text in front of
    // a figure in the background lies on nothing.
    static bool lies_on(const Box& upper, const Box& lower) {
        if (upper.behind_displays != lower.behind_displays) {
            return false;
        }
        const int width = std::min(upper.x1, lower.x1) - std::max(upper.x0, lower.x0) + 1;
        const int height = std::min(upper.y1, lower.y1) - std::max(upper.y0, lower.y0) + 1;
        return width > 0 && height > 0 && 2 * width * height >= upper.area();
    }

    template <class MayJoin> void join_what_lies_on_top(int count, const MayJoin& may_join) {
        std::array<int, max_cards> windows{};
        int window_count = 0;
        for (int k = 0; k < count; ++k) {
            if (next_[slot(k)] == k) {
                windows[slot(window_count++)] = k;
            }
        }
        for (int i = 0; i < window_count; ++i) {
            const int upper = windows[slot(i)];
            int lower = -1;
            for (int j = 0; j < window_count; ++j) {
                const int other = windows[slot(j)];
                const int size = box_[slot(other)].area();
                const bool is_larger = size > box_[slot(upper)].area();
                const bool is_closest = lower < 0 || size < box_[slot(lower)].area();
                const bool carries_it = is_larger && lies_on(box_[slot(upper)], box_[slot(other)]);
                if (carries_it && is_closest && may_join(upper, other)) {
                    lower = other;
                }
            }
            if (lower >= 0) {
                next_[slot(upper)] = lower; // always to a larger one, so never in a circle
            }
        }
    }
};

} // namespace dev_ui
