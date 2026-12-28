#pragma once
// A card is one piece that the game draws flat on the screen: a corner of a window, a letter, a picture. Here is what
// the files dev_ui_*.hpp say about cards, and where the 16:9 picture puts them. Pure logic without any type of the
// renderer, so that the tests can use boxes from recorded pictures.
#include <algorithm>
#include <array>
#include <climits>
#include <cstddef>
#include <cstdint>

namespace dev_ui {

// Columns and rows of the DS screen (0 to 255 and 0 to 191); both ends belong to the card. In 16:9 there are `extra`
// more columns on each side, so a card can begin at a negative column.
struct Card {
    int x0, y0, x1, y1;
    // The pointer over a tile of the battlefield. It stands on its tile: it never moves and never joins a group.
    bool pointer = false;
    // Which picture it is cut from: palette and format in the lower half, depth in the upper half. 0: none, or
    // unknown.
    uint32_t texture = 0;
    bool see_through = false;
    bool behind_displays = false; // farther away than every display
    int depth = 0;                // of its nearest corner
    bool band = false;            // a stripe or sheet of plain colour over the whole picture (dev_ui_plain_band.hpp)
};

// The game's displays (portraits, buttons, cards) end at a depth of about 580,000, and clouds begin at 1,310,208.
constexpr int display_depth = 1000000;

// Every letter is a card, and a full page of text has more than 300 of them.
constexpr int max_cards = 512;
constexpr int letter_side = 16;
constexpr int letter_area = letter_side * letter_side;
constexpr uint32_t palette_and_format = 0xffffu; // the lower half of Card::texture

// The place of card `i` in a list with one value for each card.
inline size_t slot(int i) {
    return static_cast<size_t>(i);
}

inline int width_of(const Card& card) {
    return card.x1 - card.x0 + 1;
}

inline int height_of(const Card& card) {
    return card.y1 - card.y0 + 1;
}

inline bool are_close(const Card& a, const Card& b) {
    return a.x0 <= b.x1 + 2 && b.x0 <= a.x1 + 2 && a.y0 <= b.y1 + 2 && b.y0 <= a.y1 + 2;
}

// The parts of one drawing have the same palette and format. Their depth can differ by a few steps.
inline bool have_same_picture(const Card& a, const Card& b) {
    return ((a.texture ^ b.texture) & palette_and_format) == 0;
}

// A box around nothing yet. The first card added to it becomes the box.
constexpr Card empty_box{INT_MAX, INT_MAX, INT_MIN, INT_MIN};

inline void add_to_box(Card& box, const Card& card) {
    box.x0 = std::min(box.x0, card.x0);
    box.y0 = std::min(box.y0, card.y0);
    box.x1 = std::max(box.x1, card.x1);
    box.y1 = std::max(box.y1, card.y1);
}

// A large picture that stands tilted is no display and belongs to no edge: "VIOLATION!" swings away around its left
// end, and would jump when a corner of its picture comes to the screen's edge. Small tilted pieces stay with their
// display. `x_of`, `y_of`: the place of a corner; `card`: the box around all corners.
constexpr int tilted_min_size = 130;
template <class X, class Y>
inline bool is_tilted_picture(const Card& card, int corners, X x_of, Y y_of) {
    if (std::max(width_of(card), height_of(card)) <= tilted_min_size) {
        return false;
    }
    for (int corner = 0; corner < corners; ++corner) {
        const int x = x_of(corner);
        const int y = y_of(corner);
        if ((x != card.x0 && x != card.x1 + 1) || (y != card.y0 && y != card.y1 + 1)) {
            return true;
        }
    }
    return false;
}

// The middle piece of a bar: wide, and it spans the DS screen or runs past one of its edges. A wide dialogue box that
// only touches one edge is a card and moves with its portrait.
constexpr int bar_middle_min_width = 193; // no card is wider than about 130
inline bool is_bar_middle(const Card& card) {
    const bool spans_screen = card.x0 <= 8 && card.x1 >= 248;
    const bool runs_past_edge = card.x0 < 0 || card.x1 > 256;
    return card.band || (width_of(card) >= bar_middle_min_width && (spans_screen || runs_past_edge));
}

// What plan() decides for each card.
constexpr int follows_left = 1;
constexpr int follows_right = 2;
struct Result {
    std::array<int, max_cards> dx{};     // how far it moves: -extra, 0 or +extra
    std::array<bool, max_cards> bar{};   // part of a bar over the whole width; stays
    std::array<int, max_cards> group{};  // the index of the first card in its group
    std::array<int, max_cards> follow{}; // for the middle of a bar: the ends that go along with a card that moves
};

// The box around a whole group, without the parts of bars.
inline Card group_box(const Card* cards, int count, const Result& result, int group) {
    Card box = empty_box;
    for (int i = 0; i < count; ++i) {
        if (!result.bar[slot(i)] && result.group[slot(i)] == group) {
            add_to_box(box, cards[i]);
        }
    }
    return box;
}

// A dialogue box slides in from an edge while it widens. For a picture or two it looks like the middle of a bar, which
// stays; it jumped back for that time. So plan() asks the last picture: a wide piece that continues a card which was
// moved then is still that card. dev_ui_glide.hpp remembers the cards and lets their shift change by a few columns
// only.
struct RememberedCard {
    int x0 = 0, y0 = 0, x1 = -1, y1 = -1; // its place on the DS
    uint32_t texture = 0;
    int dx = 0;              // its shift now
    int target = 0;          // the shift it is going to
    int waited_pictures = 0; // for how long plan() has wanted another target
};
// Every card with a texture in the last picture, also those that did not move.
struct LastPicture {
    std::array<RememberedCard, max_cards> cards{};
    int count = 0;
};
constexpr int patient_pictures = 8; // a window that only passes is gone again by then
constexpr int ease_step = 8;        // columns a picture: the whole side in about six pictures

inline bool was_moved(const Card& card, const RememberedCard* remembered, int count) {
    if (!card.texture || !remembered) {
        return false;
    }
    return std::any_of(remembered, remembered + count, [&](const RememberedCard& old) {
        const bool overlaps = card.x0 <= old.x1 && old.x0 <= card.x1 && card.y0 <= old.y1 && old.y0 <= card.y1;
        return old.dx && old.texture == card.texture && overlaps;
    });
}

} // namespace dev_ui
