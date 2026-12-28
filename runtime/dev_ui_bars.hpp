#pragma once
// Bars over the whole width of the DS screen: the header of Attack, banners, fades, and all that lies in them. plan()
// (dev_ui_shift.hpp) takes them out first and leaves them where the game has them. Otherwise a bar would tie what
// stands at the left edge to what stands at the right one, and neither could move.
#include "dev_ui_card.hpp"

#include <algorithm>
#include <array>
#include <climits>
#include <cstdlib>
#include <numeric>

namespace dev_ui {

// A tile of a picture that goes on below: same palette, inside its columns, the next row. The tip of a viera's ear
// reaches into the bar with the ability's name; as a part of that bar it would stay behind when the portrait moves.
// The tiles of one picture lie close together in depth. A letter can have another letter exactly below it, but on a
// layer far away from it.
constexpr int picture_depth_step = 16384;
inline bool is_next_tile_below(const Card& tile, const Card& below) {
    // A window that shrinks away leaves pieces without height. The row below such a piece is its own first row, so it
    // would be the next tile of itself.
    const bool has_height = below.y1 >= below.y0;
    const bool same_layer = std::abs(below.depth - tile.depth) <= picture_depth_step;
    const bool inside_columns = below.x0 >= tile.x0 && below.x1 <= tile.x1;
    return has_height && have_same_picture(tile, below) && same_layer && inside_columns && below.y0 == tile.y1 + 1;
}

// For every card the last row of the picture that goes on below it, tile after tile; no_row if nothing does. All cards
// at once and from the bottom up, so that each looks only at its own next tiles. (Asked for one card at a time, a list
// full of small tiles took seconds.)
constexpr int no_row = INT_MIN;
inline std::array<int, max_cards> last_rows_below(const Card* cards, int count) {
    count = std::min(count, max_cards);
    std::array<int, max_cards> from_the_bottom{};
    std::iota(from_the_bottom.begin(), from_the_bottom.begin() + count, 0);
    std::sort(from_the_bottom.begin(), from_the_bottom.begin() + count,
              [&](int a, int b) { return cards[a].y1 > cards[b].y1; });
    std::array<int, max_cards> last_row;
    last_row.fill(no_row);
    for (int done = 0; done < count; ++done) {
        const int i = from_the_bottom[slot(done)];
        const Card& tile = cards[i];
        const bool can_be_a_tile = tile.texture && !tile.see_through && !is_bar_middle(tile); // as in every portrait
        for (int earlier = 0; can_be_a_tile && earlier < done; ++earlier) { // a next tile ends lower, so it is done
            const int next = from_the_bottom[slot(earlier)];
            if (is_next_tile_below(tile, cards[next])) {
                last_row[slot(i)] = std::max({last_row[slot(i)], cards[next].y1, last_row[slot(next)]});
            }
        }
    }
    return last_row;
}

struct Bar {
    Card box;
    uint32_t texture;
};

struct Bars {
    std::array<Bar, 32> list{};
    int count = 0;

    bool is_full() const {
        return count == static_cast<int>(list.size());
    }
    Bar* begin() { return list.data(); }
    Bar* end() { return list.data() + count; }
    const Bar* begin() const { return list.data(); }
    const Bar* end() const { return list.data() + count; }
};

// The middle pieces. Strips that touch each other are one bar.
inline Bars find_bar_middles(const Card* cards, int count, const RememberedCard* remembered, int remembered_count) {
    Bars bars;
    for (int i = 0; i < count && !bars.is_full(); ++i) {
        const Card& card = cards[i];
        if (card.pointer || !is_bar_middle(card)) {
            continue;
        }
        const bool is_moving_card = !card.band && was_moved(card, remembered, remembered_count); // looks through all
        if (is_moving_card) {
            continue;
        }
        const auto bar = std::find_if(bars.begin(), bars.end(), [&](const Bar& b) { return are_close(b.box, card); });
        if (bar != bars.end()) {
            add_to_box(bar->box, card);
        } else {
            bars.list[slot(bars.count++)] = {card, card.texture};
        }
    }
    return bars;
}

inline bool shares_columns_or_touches(const Card& card, const Card& bar) {
    return card.x0 <= bar.x1 + 2 && bar.x0 <= card.x1 + 2;
}

inline bool is_inside_rows(const Card& card, const Card& bar) {
    return card.y0 >= bar.y0 && card.y1 <= bar.y1;
}

// A piece beside a bar that is cut from the bar's own picture makes the bar longer, and the next piece can follow
// then. Another picture beside it (the place's picture on the area map) stays a card.
inline void add_side_pieces(const Card* cards, int count, Bars& bars) {
    std::array<bool, max_cards> is_added{};
    for (bool has_grown = true; has_grown;) {
        has_grown = false;
        for (int i = 0; i < count; ++i) {
            const Card& card = cards[i];
            if (is_added[slot(i)] || card.pointer || !card.texture || is_bar_middle(card)) {
                continue;
            }
            const auto bar = std::find_if(bars.begin(), bars.end(), [&](const Bar& b) {
                return b.texture == card.texture && is_inside_rows(card, b.box) &&
                       shares_columns_or_touches(card, b.box);
            });
            if (bar != bars.end()) {
                bar->box.x0 = std::min(bar->box.x0, card.x0);
                bar->box.x1 = std::max(bar->box.x1, card.x1);
                is_added[slot(i)] = true;
                has_grown = true;
            }
        }
    }
}

// Beyond the bar's own ends only a piece at the edge of the DS screen belongs to it.
inline bool lies_in_bar(const Card& card, const Card& bar) {
    const bool is_inside_columns = card.x0 >= bar.x0 && card.x1 <= bar.x1;
    const bool is_end_piece = card.x0 <= 3 || card.x1 >= 253;
    return is_inside_rows(card, bar) && shares_columns_or_touches(card, bar) && (is_inside_columns || is_end_piece);
}

// A tab that the bar runs through belongs to the bar's page. So does the Judge's medallion on the banner of the law:
// it pulses and is 39 columns wide at its smallest. Back lies over the end of a header with 26 columns and is no part
// of it.
constexpr int min_shared_columns = 32;
inline bool is_crossed_by_bar(const Card& card, const Bar& bar) {
    const int shared_columns = std::min(card.x1, bar.box.x1) - std::max(card.x0, bar.box.x0) + 1;
    const bool shares_rows = card.y0 <= bar.box.y1 && bar.box.y0 <= card.y1;
    // The ground of the height badge ends in the first row of the bar with the ability's name (French, Spanish). A
    // border on top of a bar is as wide as the bar, or cut from the same picture, and does belong to it.
    const bool only_touches = card.y0 <= 0 && card.y1 == bar.box.y0 && card.texture != bar.texture &&
                              2 * width_of(card) < width_of(bar.box);
    return shares_rows && shared_columns >= min_shared_columns && !only_touches;
}

// Writes for every card whether it is part of a bar. `is_button`: the buttons in the lower corners, which never are.
inline void find_bars(const Card* cards, int count, const std::array<bool, max_cards>& is_button,
                      const RememberedCard* remembered, int remembered_count, std::array<bool, max_cards>& is_bar) {
    Bars bars = find_bar_middles(cards, count, remembered, remembered_count);
    add_side_pieces(cards, count, bars);
    const std::array<int, max_cards> last_row_below = last_rows_below(cards, count);
    for (int i = 0; i < count; ++i) {
        const Card& card = cards[i];
        is_bar[slot(i)] = !card.pointer && !is_button[slot(i)] &&
                          std::any_of(bars.begin(), bars.end(), [&](const Bar& bar) {
                              const bool goes_on_below = last_row_below[slot(i)] > bar.box.y1;
                              return !goes_on_below && (lies_in_bar(card, bar.box) || is_crossed_by_bar(card, bar));
                          });
    }
}

} // namespace dev_ui
