#pragma once
// Does a word that the game has written stand on our page too?
//
// Our pages keep the game's letters pixel by pixel, but they may move a word, break a line elsewhere and give the letters
// another colour. So a word is compared by its shape: all pixels of its letters have one colour on our page, whichever
// it is, and no pixel between them has that colour.
// Used by dev_hidden_window.hpp.
#include "dev_picture_limits.hpp"
#include "dev_window_layout.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace viewer_word {

using viewer_layout::Rect;

constexpr int screen_width = 256;
constexpr int screen_height = 192;
constexpr int most_rows = 11;    // of a line of text: the next line begins 13 rows further down at the earliest
constexpr int gap_of_words = 3;  // clear columns between two words; letters of one word are closer
constexpr int least_width = 14;  // a shorter word may stand on the page for another reason

// The game's letters in its blue windows and on its paper. The highest byte of a pixel can hold something else.
inline bool is_letter(uint32_t pixel) {
    const uint32_t colour = pixel & 0xffffffu;
    return colour == 0xcfe7dfu || colour == 0xdfd7cfu;
}

struct Word {
    Rect place;                // on the game's screen; empty: there is no word
    std::vector<bool> letters; // row by row: does this pixel belong to a letter?

    bool is_empty() const { return letters.empty(); }
    bool operator==(const Word& other) const {
        return place.x == other.place.x && place.y == other.place.y && place.w == other.place.w && letters == other.letters;
    }
};

inline bool has_letter(const uint32_t* screen, const Rect& area) {
    for (int y = area.y; y < area.y + area.h; ++y) {
        for (int x = area.x; x < area.x + area.w; ++x) {
            if (is_letter(picture_limits::ds_pixel(screen, x, y))) {
                return true;
            }
        }
    }
    return false;
}

inline Word cut_out(const uint32_t* screen, const Rect& place) {
    Word word{place, {}};
    for (int y = place.y; y < place.y + place.h; ++y) {
        for (int x = place.x; x < place.x + place.w; ++x) {
            word.letters.push_back(is_letter(picture_limits::ds_pixel(screen, x, y)));
        }
    }
    return word;
}

// The widest word in the first line of text inside `box`, a part of the game's screen.
inline Word widest_of_first_line(const uint32_t* screen, const Rect& box) {
    const int right = std::min(box.x + box.w, screen_width);
    const int bottom = std::min(box.y + box.h, screen_height);
    int top = box.y;
    while (top < bottom && !has_letter(screen, {box.x, top, right - box.x, 1})) {
        ++top;
    }
    int rows = 0;
    while (rows < most_rows && top + rows < bottom && has_letter(screen, {box.x, top + rows, right - box.x, 1})) {
        ++rows;
    }
    Rect widest{};
    int first = -1, last = -1; // of the word that is being read
    for (int x = box.x; x <= right; ++x) {
        if (x < right && has_letter(screen, {x, top, 1, rows})) {
            if (first < 0) {
                first = x;
            }
            last = x;
        } else if (first >= 0 && (x == right || x - last > gap_of_words - 1)) {
            if (last + 1 - first > widest.w) {
                widest = {first, top, last + 1 - first, rows};
            }
            first = -1;
        }
    }
    return widest.w >= least_width ? cut_out(screen, widest) : Word{};
}

struct Page {
    const std::vector<uint32_t>& pixels;
    int width;

    int height() const { return static_cast<int>(pixels.size()) / width; }
    uint32_t colour(int x, int y) const { return pixels[static_cast<size_t>(y) * width + x] & 0xffffffu; }
};

inline bool stands_at(const Word& word, const Page& page, int left, int top) {
    uint32_t letter_colour = 0;
    bool has_colour = false;
    size_t i = 0;
    for (int y = 0; y < word.place.h; ++y) {
        for (int x = 0; x < word.place.w; ++x, ++i) {
            if (word.letters[i] && !has_colour) {
                letter_colour = page.colour(left + x, top + y);
                has_colour = true;
            }
        }
    }
    i = 0;
    for (int y = 0; y < word.place.h; ++y) {
        for (int x = 0; x < word.place.w; ++x, ++i) {
            if (word.letters[i] != (page.colour(left + x, top + y) == letter_colour)) {
                return false;
            }
        }
    }
    return true;
}

// Is the word on `now` in a place where it was not on `before`? Both are pictures of the same page. An empty `before`:
// there is no such picture, and any place will do.
inline bool has_come_up(const Word& word, const Page& before, const Page& now) {
    const bool has_before = !before.pixels.empty();
    for (int y = 0; y + word.place.h <= now.height(); ++y) {
        for (int x = 0; x + word.place.w <= now.width; ++x) {
            if (stands_at(word, now, x, y) && !(has_before && stands_at(word, before, x, y))) {
                return true;
            }
        }
    }
    return false;
}

} // namespace viewer_word
