#pragma once
// Lays the words of one of the game's questions out anew when its box is wider than the place our page has for it.
// Used by the Change Jobs page (dev_jobs_cards.hpp). The letters stay the game's own pixels; only their places change.
#include "dev_picture_limits.hpp"
#include "dev_window_layout.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace viewer_question {
using viewer_layout::Rect;

constexpr int screen_width = 256;
constexpr int row_height = 16;

// Letters of one word are never this far apart, two words always are. Also the space between two words that had a line
// break between them.
constexpr int word_space = 3;

// The game's letters and their shadow. A picture of the game can have something in the highest byte of a pixel.
inline bool is_letter(uint32_t pixel) {
    const uint32_t colour = pixel & 0xffffff;
    return colour == 0xcfe7df || colour == 0x1c243c;
}

struct Word {
    Rect place;    // on the game's screen
    int space = 0; // columns between this word and the one before it
};

inline void add_words_of_line(const uint32_t* screen, Rect line, std::vector<Word>& words) {
    const auto has_letter = [&](int x) {
        for (int y = line.y; y < line.y + line.h; ++y) {
            if (is_letter(picture_limits::ds_pixel(screen, x, y))) {
                return true;
            }
        }
        return false;
    };
    const size_t words_before = words.size();
    int last_letter = line.x - 1;
    for (int x = line.x; x < line.x + line.w; ++x) {
        if (!has_letter(x)) {
            continue;
        }
        const bool is_first = words.size() == words_before;
        const int space = x - last_letter - 1;
        if (is_first || space >= word_space) {
            words.push_back({{x, line.y, 1, line.h}, is_first ? word_space : space});
        } else {
            words.back().place.w = x + 1 - words.back().place.x;
        }
        last_letter = x;
    }
}

// All words of the text, from its first line to its last. `text` is a whole number of rows high.
inline std::vector<Word> find_words(const uint32_t* screen, Rect text) {
    std::vector<Word> words;
    for (int y = text.y; y < text.y + text.h; y += row_height) {
        add_words_of_line(screen, {text.x, y, text.w, row_height}, words);
    }
    return words;
}

struct WordPlace {
    int x = 0; // from the left end of a row
    int row = 0;
};

struct Arrangement {
    std::vector<WordPlace> places; // one for each word
    int rows = 0;
};

// Fills the rows one after the other. No row gets wider than `row_width`, unless a single word is.
inline Arrangement fill_rows(const std::vector<Word>& words, int row_width) {
    Arrangement result;
    int used = 0;
    for (const Word& word : words) {
        const bool starts_row = used == 0 || used + word.space + word.place.w > row_width;
        if (starts_row) {
            ++result.rows;
            used = 0;
        }
        const int x = starts_row ? 0 : used + word.space;
        result.places.push_back({x, result.rows - 1});
        used = x + word.place.w;
    }
    return result;
}

// Places the words in as few rows as they need in `room` columns, but uses the `usual_rows` for which there is room in
// any case. The text is as narrow as that number of rows allows, down to `preferred_width`: a last row of one word looks
// lost.
inline Arrangement arrange(const std::vector<Word>& words, int preferred_width, int room, int usual_rows) {
    const Arrangement widest = fill_rows(words, room);
    const int rows = std::max(usual_rows, widest.rows);
    for (int width = preferred_width; width < room; ++width) {
        const Arrangement narrower = fill_rows(words, width);
        if (narrower.rows <= rows) {
            return narrower;
        }
    }
    return widest;
}
} // namespace viewer_question
