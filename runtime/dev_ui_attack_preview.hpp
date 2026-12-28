#pragma once
// The attack preview: the attacker's card and portrait at the left, the target's at the right, and the HIT arrow with
// its numbers between them. A wide portrait touches the arrow, and all of it would be one group that stays in the
// middle. So plan() (dev_ui_shift.hpp) asks here which part a card belongs to.
//
// The game lays the parts out in depth, one behind the other: attacker, arrow, target. The arrow is what tells the
// preview from everything else: two pieces of a shaft and a head, side by side.
#include "dev_ui_card.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

namespace dev_ui {

enum class PreviewPart : uint8_t { none, attacker, arrow, target };

// The arrow touches both sides and joins neither, nor anything else.
inline bool are_different_parts(PreviewPart a, PreviewPart b) {
    const bool both_are_known = a != PreviewPart::none && b != PreviewPart::none;
    const bool one_is_arrow = a == PreviewPart::arrow || b == PreviewPart::arrow;
    return a != b && (both_are_known || one_is_arrow);
}

// Bars, buttons and texts lie nearer than the preview.
constexpr int preview_near = 100000;
inline bool is_in_preview_depth(const Card& card) {
    return card.depth >= preview_near && card.depth < display_depth;
}

inline bool is_between(int value, int lowest, int highest) {
    return value >= lowest && value <= highest;
}

struct PreviewArrow {
    int nearest = 0, farthest = 0; // depths
    int top = 0;

    bool found() const {
        return farthest != 0;
    }
};

// The word on the arrow is part of its picture, so the place depends on the language: the shaft begins at column 66
// (HIT), 72 (ACIERTO) or 74 (CHANCES).
inline bool can_be_shaft(const Card& card) {
    return card.see_through && card.texture && is_in_preview_depth(card) && is_between(card.x0, 60, 80) &&
           is_between(card.x1 - card.x0, 55, 56);
}

inline PreviewArrow find_arrow_with(const Card& shaft, const Card* cards, int count) {
    const Card* shaft_end = nullptr;
    const Card* head = nullptr;
    for (int i = 0; i < count; ++i) {
        const Card& card = cards[i];
        if (!card.see_through || !have_same_picture(shaft, card) || !is_in_preview_depth(card)) {
            continue;
        }
        const int first_column = card.x0 - shaft.x0;
        const int last_column = card.x1 - shaft.x0;
        if (card.x0 == shaft.x1 + 1 && is_between(last_column, 86, 87) && card.y0 == shaft.y0 && card.y1 == shaft.y1) {
            shaft_end = &card;
        } else if (is_between(first_column, 87, 88) && is_between(last_column, 115, 116) && card.y0 <= shaft.y0 &&
                   card.y1 >= shaft.y1) {
            head = &card;
        }
    }
    if (!shaft_end || !head) {
        return {};
    }
    const auto [nearest, farthest] = std::minmax({shaft.depth, shaft_end->depth, head->depth});
    return {nearest, farthest, head->y0};
}

inline PreviewArrow find_arrow(const Card* cards, int count) {
    PreviewArrow arrow;
    for (int i = 0; i < count && !arrow.found(); ++i) {
        if (can_be_shaft(cards[i])) {
            arrow = find_arrow_with(cards[i], cards, count);
        }
    }
    return arrow;
}

// The depth of the target's panel: the farthest see-through piece of its size in front of the arrow.
inline int find_target_depth(const Card* cards, int count, const PreviewArrow& arrow) {
    int depth = 0;
    for (int i = 0; i < count; ++i) {
        const Card& card = cards[i];
        const bool has_right_size = width_of(card) >= 20 && height_of(card) >= 30;
        if (card.see_through && card.texture && is_in_preview_depth(card) && card.depth < arrow.nearest &&
            has_right_size && card.x0 >= 120) {
            depth = std::max(depth, card.depth);
        }
    }
    return depth;
}

// Which part of the preview each card is; none for all cards when no preview is on the screen.
inline std::array<PreviewPart, max_cards> find_preview_parts(const Card* cards, int count) {
    std::array<PreviewPart, max_cards> parts{};
    const PreviewArrow arrow = find_arrow(cards, count);
    if (!arrow.found()) {
        return parts;
    }
    const int target_depth = find_target_depth(cards, count, arrow);
    for (int i = 0; i < count; ++i) {
        const Card& card = cards[i];
        // The hour badge and Back can have the same depths. The arrow's own pieces stand on it or right below.
        const bool is_on_arrow =
            card.x0 >= 60 && card.x1 <= 200 && card.y0 >= arrow.top - 4 && card.y1 <= arrow.top + 44;
        if (!is_in_preview_depth(card)) {
            continue;
        }
        if (card.depth > arrow.farthest) {
            parts[slot(i)] = PreviewPart::attacker;
        } else if (card.depth <= target_depth) {
            parts[slot(i)] = PreviewPart::target;
        } else if (is_on_arrow) {
            parts[slot(i)] = PreviewPart::arrow;
        }
    }
    return parts;
}

} // namespace dev_ui
