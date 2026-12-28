#pragma once
// How a bar over the DS screen reaches the edges of the 16:9 picture. Called by dev_geometry.cpp after plan()
// (dev_ui_shift.hpp). Columns count from the left edge of the DS screen, whose last one is 255; `extra`: how many more
// the wide picture has on each side.
#include "dev_ui_card.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

namespace dev_ui {

// ---- The band with the name of an ability ("Attack", "Blizzard")

// The game builds it from strips, and each strip from a middle and two ends 6 columns wide, all see-through and cut
// from one picture. In 16:9 the ends stand at the edges and the middle fills the space between them. The name stays.
inline bool is_middle_of_name_band(const Card& card) {
    return card.see_through && card.texture && card.x0 == 6 && (card.x1 == 248 || card.x1 == 249);
}

// The end piece of the same strip, or -1. `is_right`: which one.
inline int find_name_band_end(const Card* cards, int count, const Result& result, const Card& middle, bool is_right) {
    int found = -1;
    for (int i = 0; i < count; ++i) {
        const Card& end = cards[i];
        const bool same_strip = result.bar[slot(i)] && end.see_through && end.texture == middle.texture &&
                                end.y0 == middle.y0 && end.y1 == middle.y1;
        const bool is_left_end = end.x0 == 0 && end.x1 == 5;
        const bool is_right_end = end.x0 == middle.x1 + 1 && end.x1 - end.x0 <= 5 && end.x1 >= 254;
        if (same_strip && (is_right ? is_right_end : is_left_end)) {
            found = i;
        }
    }
    return found;
}

// Returns whether there is such a band.
inline bool widen_name_band(const Card* cards, int count, int extra, Result& result) {
    count = std::min(count, max_cards);
    bool is_widened = false;
    for (int i = 0; i < count; ++i) {
        if (!result.bar[slot(i)] || !is_middle_of_name_band(cards[i])) {
            continue;
        }
        const int left = find_name_band_end(cards, count, result, cards[i], false);
        const int right = find_name_band_end(cards, count, result, cards[i], true);
        if (left >= 0 && right >= 0) {
            result.follow[slot(i)] = follows_left | follows_right;
            result.dx[slot(left)] = -extra;
            result.dx[slot(right)] = extra;
            is_widened = true;
        }
    }
    return is_widened;
}

// ---- Bars that run past the DS screen

// On the DS nobody sees the end of a bar that runs past the edge. In 16:9 it would stand bluntly inside the picture,
// so it is pushed out by as much again, at most to the edge. That way a bar that slides never jumps. A bar that ends
// inside the DS screen or already past the wide picture keeps its end. Takes and returns the last column.
inline int bar_end_right(int last_column, int extra) {
    if (last_column <= 255 || last_column >= 255 + extra) {
        return last_column;
    }
    return std::min(255 + extra, 255 + 2 * (last_column - 255));
}

inline int bar_end_left(int first_column, int extra) {
    return 255 - bar_end_right(255 - first_column, extra);
}

// A low bar longer than the DS screen (the band behind GAME OVER) rests with its ends only a few columns past the
// edges and has to reach the wide picture's edges all the same. The reach grows with the overshoot, so nothing jumps.
// Each end counts for itself, because the lines of the band slide in from the left. A bar of up to 260 columns is as
// wide as the DS screen with a few columns to spare (the tabs over the Pub's quest list) and keeps its length.
constexpr int full_reach_overshoot = 6; // from here on the end is at the edge
constexpr int low_bar_max_rows = 72;
constexpr int ds_wide_bar_width = 260;
inline int bar_reach(const Card& bar, int overshoot, int extra) {
    overshoot = std::min(overshoot, width_of(bar) - ds_wide_bar_width);
    if (overshoot <= 0 || height_of(bar) > low_bar_max_rows) {
        return 0;
    }
    return extra * std::min(overshoot, full_reach_overshoot) / full_reach_overshoot;
}

inline int bar_right(const Card& bar, int extra) {
    const int end = bar_end_right(bar.x1, extra);
    const int reach = bar_reach(bar, bar.x1 - 255, extra);
    return reach ? std::max(end, 255 + reach) : end;
}

inline int bar_left(const Card& bar, int extra) {
    const int end = bar_end_left(bar.x0, extra);
    const int reach = bar_reach(bar, -bar.x0, extra);
    return reach ? std::min(end, -reach) : end;
}

// A wide piece that plan() kept as a card, because it slides in, has to reach the edge like a bar when its shift no
// longer carries it there. Returns by how many columns its end has to go out.
inline int card_end_right(const Card& card, int shift, int extra) {
    return card.x1 > 255 ? std::max(0, bar_end_right(card.x1, extra) - (card.x1 + shift)) : 0;
}

inline int card_end_left(const Card& card, int shift, int extra) {
    return card.x0 < 0 ? std::min(0, bar_end_left(card.x0, extra) - (card.x0 + shift)) : 0;
}

// ---- The band of COMPLETE!

// It is one drawn picture as wide as the DS screen, letters included: flat stripes that begin at the left edge, and a
// slanted end at the right. In 16:9 the letters stay, the first column is drawn out to the left, a flat column behind
// the letters is drawn out to the right, and the slanted end moves to the right edge.

// Is this column like the one before it, and nowhere see-through? `texels`: one byte each, `stride` in a row;
// `alpha_shift`: where their opacity starts (texture format A3I5: 5, A5I3: 3).
inline bool is_flat_column(const uint8_t* texels, int stride, int rows, int alpha_shift, int column) {
    for (int y = 0; y < rows; ++y) {
        const uint8_t value = texels[y * stride + column];
        if (value != texels[y * stride + column - 1] || !(value >> alpha_shift)) {
            return false;
        }
    }
    return true;
}

// The flat column behind the letters: the middle of the longest flat run in the right half. 0: it is another picture.
inline int find_flat_column(const uint8_t* texels, int stride, int width, int rows, int alpha_shift) {
    constexpr int flat_start = 8; // so many columns at the left have to be flat
    constexpr int min_run = 16;
    for (int column = 1; column < flat_start; ++column) {
        if (!is_flat_column(texels, stride, rows, alpha_shift, column)) {
            return 0;
        }
    }
    int run = 0;
    int longest_run = 0;
    int middle = 0;
    for (int column = width / 2; column < width; ++column) {
        run = is_flat_column(texels, stride, rows, alpha_shift, column) ? run + 1 : 0;
        if (run > longest_run) {
            longest_run = run;
            middle = column - run / 2;
        }
    }
    return longest_run >= min_run ? middle : 0;
}

struct BandPiece {
    int x0 = 0, x1 = 0;                       // columns; x1 is the one after the last
    int texture_left = 0, texture_right = 0;  // sixteenths of a column
};

inline std::array<BandPiece, 4> band_pieces(int flat_column, int width, int extra) {
    constexpr int first_middle = 8; // the middle of the first column
    const int flat_middle = flat_column * 16 + 8;
    const BandPiece letters{0, flat_column, 0, flat_column * 16};
    const BandPiece left{-extra, 0, first_middle, first_middle};
    const BandPiece right{flat_column, flat_column + extra, flat_middle, flat_middle};
    const BandPiece slanted_end{flat_column + extra, width + extra, flat_column * 16, width * 16};
    return {letters, left, right, slanted_end};
}

} // namespace dev_ui
