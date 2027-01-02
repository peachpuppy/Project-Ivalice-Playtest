#pragma once
// A list at the right edge of the DS screen that opens in front of the portrait card of a battle: Status in Unit Info.
//
// The list is so wide that it covers the end of the card's name plate. plan() takes what touches for one card, and one
// that reaches both edges stays in the middle. There the list stood half under our panel, and "Slow" could not be read.
// The game draws all of the portrait card behind the list, so the depth tells the two apart.
#include "dev_ui_card.hpp"
#include "dev_ui_footers.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

namespace dev_ui {

constexpr uint8_t list_over_portrait = 255; // the numbers from 1 are the game's windows (dev_ui_wide_window.hpp)

// The name plate has a wide left part and an end, cut from one picture, and stands in the lower left corner. Returns the
// box of both at the depth of the nearer one, empty_box if there is no plate.
inline Card find_name_plate(const Card* cards, int count) {
    constexpr int plate_top = 140, least_rows = 40, first_end_column = 110, last_end_column = 140;
    for (int i = 0; i < count; ++i) {
        const Card& left = cards[i];
        const bool is_in_corner = left.x0 <= 3 && left.y0 >= plate_top && height_of(left) >= least_rows;
        for (int k = 0; left.see_through && is_in_corner && k < count; ++k) {
            const Card& end = cards[k];
            if (end.see_through && are_side_pieces(left, end) && end.x1 >= first_end_column &&
                end.x1 <= last_end_column) {
                Card plate = left;
                add_to_box(plate, end);
                plate.depth = std::min(left.depth, end.depth);
                return plate;
            }
        }
    }
    return empty_box;
}

// The wide middle of a list or a panel at the right edge.
inline bool is_ground_at_right_edge(const Card& card) {
    constexpr int least_columns = 80, least_rows = 40;
    return card.see_through && card.texture && card.x1 >= 253 && card.x0 > 3 && width_of(card) >= least_columns &&
           height_of(card) >= least_rows;
}

// The farthest depth of a list at the right edge that touches the plate and lies in front of it, 0 if there is none.
// The title lies at another depth than the ground, but is cut from the same picture.
inline int find_list_over(const Card& plate, const Card* cards, int count) {
    for (int i = 0; i < count; ++i) {
        if (!is_ground_at_right_edge(cards[i])) {
            continue;
        }
        int farthest = 0;
        bool touches_plate = false;
        for (int k = 0; k < count; ++k) {
            if (cards[k].see_through && have_same_picture(cards[i], cards[k])) {
                farthest = std::max(farthest, cards[k].depth);
                touches_plate |= are_close(cards[k], plate);
            }
        }
        if (touches_plate && farthest < plate.depth) {
            return farthest;
        }
    }
    return 0;
}

// Gives the list and what hangs on it in front of the portrait card their own number, so that plan() does not join them
// with the card. Pieces that have a number already keep it.
inline void mark_list_over_portrait(const Card* cards, int count, std::array<uint8_t, max_cards>& window) {
    count = std::min(count, max_cards);
    const Card plate = find_name_plate(cards, count);
    const int list_depth = plate.x0 <= plate.x1 ? find_list_over(plate, cards, count) : 0;
    if (!list_depth) {
        return;
    }
    const auto can_belong = [&](int i) { return !cards[i].pointer && !window[slot(i)] && cards[i].depth <= list_depth; };
    std::array<int, max_cards> found{};
    int found_count = 0;
    const auto add = [&](int i) {
        window[slot(i)] = list_over_portrait;
        found[slot(found_count++)] = i;
    };
    for (int i = 0; i < count; ++i) {
        const bool is_at_right_edge = cards[i].x1 >= 253 && cards[i].x0 > 3;
        if (is_at_right_edge && cards[i].see_through && can_belong(i)) {
            add(i);
        }
    }
    for (int done = 0; done < found_count; ++done) {
        for (int i = 0; i < count; ++i) {
            if (can_belong(i) && are_close(cards[found[slot(done)]], cards[i])) {
                add(i);
            }
        }
    }
}

} // namespace dev_ui
