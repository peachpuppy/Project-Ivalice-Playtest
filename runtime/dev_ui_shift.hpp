#pragma once
// Which of the game's displays go to the edges of the 16:9 picture. The game lays them out for the DS screen: the
// height of the ground at the left, Back at the right, a header over the whole width.
//
// plan() puts cards that touch each other into groups. A group that stands at the left edge of the DS screen moves to
// the left edge of the wide picture, one at the right edge to the right. A group at both edges or at none stays, and
// so do bars over the whole width. Called by dev_geometry.cpp for every picture; tests/dev_ui_shift_test.cpp has
// recorded pictures.
//
// Beside it: dev_ui_card.hpp (what a card is), dev_ui_bars.hpp, dev_ui_footers.hpp and dev_ui_attack_preview.hpp
// (which cards belong together), dev_ui_bar_ends.hpp (how far a bar reaches), dev_ui_haze.hpp (clouds are left out
// before).
#include "dev_ui_attack_preview.hpp"
#include "dev_ui_bars.hpp"
#include "dev_ui_card.hpp"
#include "dev_ui_footers.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <numeric>

namespace dev_ui {

// Which cards hang together. A group is known by its first card.
class CardGroups {
public:
    CardGroups() {
        std::iota(next_.begin(), next_.end(), 0);
    }

    int of(int i) {
        while (next_[slot(i)] != i) {
            next_[slot(i)] = next_[slot(next_[slot(i)])]; // shorter for the next time
            i = next_[slot(i)];
        }
        return i;
    }

    void join(int a, int b) {
        const int group_a = of(a);
        const int group_b = of(b);
        next_[slot(std::max(group_a, group_b))] = std::min(group_a, group_b);
    }

private:
    std::array<int, max_cards> next_; // leads from each card to the first one of its group
};

// What does not belong together although it touches.
struct Separation {
    const Card* cards;
    std::array<PreviewPart, max_cards> preview_part; // the parts of an attack preview
    std::array<bool, max_cards> is_button;           // buttons in the lower corners
    int footers_depth;                               // a panel slides past behind them; 0: none does
    const std::array<bool, max_cards>* on_their_own; // see plan()
    const std::array<uint8_t, max_cards>* window;    // see plan()

    bool keeps_apart(int a, int b) const {
        if (on_their_own && (*on_their_own)[slot(a)] != (*on_their_own)[slot(b)]) {
            return true;
        }
        if (window && (*window)[slot(a)] != (*window)[slot(b)]) {
            return true;
        }
        if (is_button[slot(a)] != is_button[slot(b)]) {
            return true;
        }
        if (footers_depth && (cards[a].depth <= footers_depth) != (cards[b].depth <= footers_depth)) {
            return true;
        }
        return are_different_parts(preview_part[slot(a)], preview_part[slot(b)]);
    }
};

inline void group_touching_cards(const Card* cards, int count, const Separation& separation, Result& result) {
    CardGroups groups;
    const auto can_join = [&](int i) { return !result.bar[slot(i)] && !cards[i].pointer; };
    for (int a = 0; a < count; ++a) {
        for (int b = a + 1; can_join(a) && b < count; ++b) {
            if (can_join(b) && are_close(cards[a], cards[b]) && !separation.keeps_apart(a, b)) {
                groups.join(a, b);
            }
        }
    }
    for (int i = 0; i < count; ++i) {
        result.group[slot(i)] = groups.of(i);
    }
}

// A line of text on a page whose panel is no card (the description of a place under the big world map). The empty half
// of its last letter's tile can reach past the DS screen's edge. That is not standing at the edge: the line would hang
// out of its panel. Returns true for each group that has only letters and is as wide as a bar.
inline std::array<bool, max_cards> find_page_wide_text(const Card* cards, int count, const Result& result,
                                                       const std::array<Card, max_cards>& group_boxes) {
    std::array<bool, max_cards> is_text{};
    for (int group = 0; group < count; ++group) {
        const Card& box = group_boxes[slot(group)];
        const bool is_empty = box.x0 > box.x1; // no card has this number as its group
        is_text[slot(group)] = !is_empty && width_of(box) >= bar_middle_min_width;
    }
    for (int i = 0; i < count; ++i) {
        const Card& card = cards[i];
        const bool is_letter = card.texture && width_of(card) <= letter_side && height_of(card) <= letter_side;
        if (!is_letter) {
            is_text[slot(result.group[slot(i)])] = false;
        }
    }
    return is_text;
}

// A group moves as far as the picture has become wider, so it keeps the game's own distance to the edge.
inline void move_groups_to_edges(const Card* cards, int count, int extra, const Separation& separation,
                                 Result& result) {
    std::array<Card, max_cards> group_boxes;
    group_boxes.fill(empty_box);
    for (int i = 0; i < count; ++i) {
        add_to_box(group_boxes[slot(result.group[slot(i)])], cards[i]);
    }
    const std::array<bool, max_cards> is_page_text = find_page_wide_text(cards, count, result, group_boxes);
    for (int i = 0; i < count; ++i) {
        const int group = result.group[slot(i)];
        const Card& box = group_boxes[slot(group)];
        const bool is_left = box.x0 <= 3;
        const bool is_right = box.x1 >= 253;
        const bool stays = result.bar[slot(i)] || cards[i].pointer || is_page_text[slot(group)] ||
                           separation.preview_part[slot(i)] == PreviewPart::arrow || is_left == is_right;
        result.dx[slot(i)] = stays ? 0 : is_left ? -extra : extra;
    }
}

// A bar can be drawn in strips, one above the other. Only a card as tall as all of them stands beside the bar's end:
// "Back" slides past the lower corner of the description's panel in the Shop, and the panel must not follow it.
inline bool is_as_tall_as_bar(const Card& card, const Card& bar, const Card* cards, int count) {
    constexpr int margin = 2;
    int top = bar.y0;
    int bottom = bar.y1;
    for (bool has_grown = true; has_grown;) {
        has_grown = false;
        for (int i = 0; i < count; ++i) {
            const Card& strip = cards[i];
            const bool same_columns = strip.x0 == bar.x0 && strip.x1 == bar.x1;
            const bool touches = strip.y0 <= bottom + 1 && strip.y1 >= top - 1;
            if (same_columns && touches && (strip.y0 < top || strip.y1 > bottom)) {
                top = std::min(top, strip.y0);
                bottom = std::max(bottom, strip.y1);
                has_grown = true;
            }
        }
    }
    return card.y0 <= top + margin && card.y1 >= bottom - margin;
}

// The ends of a bar that touch a card on its way to the edge. They go along, or a gap would open between the two (the
// strip on the area map beside the place's picture).
inline int find_ends_to_follow(const Card* cards, int count, const Card& bar,
                               const std::array<bool, max_cards>& is_button, const Result& result) {
    int ends = 0;
    for (int i = 0; i < count; ++i) {
        const Card& card = cards[i];
        const int dx = result.dx[slot(i)];
        if (result.bar[slot(i)] || is_button[slot(i)] || !dx || !is_as_tall_as_bar(card, bar, cards, count)) {
            continue;
        }
        if (dx < 0 && card.x1 >= bar.x0 - 3 && card.x1 <= bar.x0 + 2) {
            ends |= follows_left;
        }
        if (dx > 0 && card.x0 <= bar.x1 + 3 && card.x0 >= bar.x1 - 2) {
            ends |= follows_right;
        }
    }
    return ends;
}

// `extra`: how many columns the wide picture has more on each side. `remembered`: the cards of the last picture, or
// none. `on_their_own`: these cards join only each other (dev_ui_height_readout.hpp). `window`: the number of the window
// that a card is a piece of, 0 for none; cards with different numbers do not join (dev_ui_wide_window.hpp and
// dev_ui_list_over_portrait.hpp).
inline void plan(const Card* cards, int count, int extra, Result& result, const RememberedCard* remembered = nullptr,
                 int remembered_count = 0, const std::array<bool, max_cards>* on_their_own = nullptr,
                 const std::array<uint8_t, max_cards>* window = nullptr) {
    count = std::min(count, max_cards);
    const std::array<bool, max_cards> is_button = find_corner_buttons(cards, count);
    find_bars(cards, count, is_button, remembered, remembered_count, result.bar);

    const int footers_depth = footers_before_panel(cards, count, result.bar);
    const Separation separation{cards,         find_preview_parts(cards, count), is_button,
                                footers_depth, on_their_own,                     window};
    group_touching_cards(cards, count, separation, result);
    move_groups_to_edges(cards, count, extra, separation, result);

    for (int i = 0; i < count; ++i) {
        const bool can_follow = result.bar[slot(i)] && is_bar_middle(cards[i]);
        result.follow[slot(i)] = can_follow ? find_ends_to_follow(cards, count, cards[i], is_button, result) : 0;
    }
}

// A menu page with its own backdrop (Save, Load): a group around a large card in the middle of the DS screen is the
// page's content and stays, also when a small piece on it touches an edge (in French, the star of a finished game).
// Called after plan().
inline void keep_centred_cards(const Card* cards, int count, Result& result) {
    count = std::min(count, max_cards);
    for (int i = 0; i < count; ++i) {
        const Card& card = cards[i];
        const bool is_large = card.x1 - card.x0 >= 200 && card.y1 - card.y0 >= 44;
        const bool is_centred = std::abs(card.x0 + card.x1 - 255) <= 6;
        if (result.bar[slot(i)] || card.pointer || !is_large || !is_centred) {
            continue;
        }
        for (int other = 0; other < count; ++other) {
            if (result.group[slot(other)] == result.group[slot(i)]) {
                result.dx[slot(other)] = 0;
            }
        }
    }
}

} // namespace dev_ui
