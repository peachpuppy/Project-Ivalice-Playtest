#pragma once
// Puts a text of the DS screen into lines of another width, word by word, in the game's own lettering.
// A place that is narrower than the DS panel would otherwise get a short rest under every line that is too long.
// Called for the description of an item by the Shop (dev_shop_list_page.hpp) and the Fitting Room (dev_fitting_cards.hpp).
#include "dev_window_shop.hpp"

#include <vector>

namespace viewer_text_flow {

using Rect = viewer_layout::Rect;
using Screen = const uint32_t*;

constexpr int word_gap = 3; // the font leaves so many columns between two words

// Neighbouring words of one DS line that stay together.
struct Piece {
    Rect source;     // on the DS screen
    int ds_line = 0; // the number of its line there
    int line = 0;    // where it stands in the new text
    int x = 0;

    int end_x() const { return x + source.w; }
};

struct Word {
    Rect source;
    int ds_line = 0;
    int gap = 0; // the columns between it and the word before it on its line
    bool begins_paragraph = false;
};

// A full stop is a single dot on the row the letters stand on, three by three pixels with its outline. A comma reaches
// one row farther down.
template <class IsLetter>
bool ends_with_full_stop(Screen screen, const Rect& last_word, int first_letter_row, IsLetter is_letter) {
    constexpr int dot_rows = 3;
    constexpr int least_height = 8; // from the top of the line to the dot; the end of an r or a dash is higher
    const int last_x = last_word.x + last_word.w - 1;
    int count = 0;
    int last_row = 0;
    for (int row = 0; row < last_word.h; ++row) {
        if (is_letter(viewer_shop::px(screen, last_x, last_word.y + row))) {
            ++count;
            last_row = row;
        }
    }
    return count == dot_rows && last_row - first_letter_row >= least_height;
}

// The first row of a line that has a letter, counted from the line's own first row.
template <class IsLetter>
int find_first_letter_row(Screen screen, const Rect& line, IsLetter is_letter) {
    for (int row = 0; row < line.h; ++row) {
        for (int x = line.x; x < line.x + line.w; ++x) {
            if (is_letter(viewer_shop::px(screen, x, line.y + row))) {
                return row;
            }
        }
    }
    return line.h;
}

// The game's text says where a line ends, mostly in the middle of a sentence. The item's kind and the line about its
// effect stand before the text. `text_line` is the number of the first DS line of the text; from there on only a full
// stop ends a paragraph. A page that has the DS lines as they are says `lines_as_on_ds`.
constexpr int lines_as_on_ds = 1000;
constexpr int first_text_line(bool has_effect_line) { return has_effect_line ? 2 : 1; }

// `lines` are the places of the DS lines, each as wide as the DS panel lets a line be. is_letter(pixel) tells letters
// from the ground.
// Before the text: a line that ends although the next word had room ends a paragraph.
template <class IsLetter>
std::vector<Word> find_words(Screen screen, const std::vector<Rect>& lines, int text_line, IsLetter is_letter) {
    constexpr int least_gap = 2; // the outlines of two words can come closer than word_gap
    std::vector<Word> words;
    bool has_full_stop = false; // at the end of the line before
    for (int number = 0; number < static_cast<int>(lines.size()); ++number) {
        const Rect& line_place = lines[static_cast<size_t>(number)];
        const auto has_letter = [&](int x) {
            for (int row = 0; row < line_place.h; ++row) {
                if (is_letter(viewer_shop::px(screen, x, line_place.y + row))) {
                    return true;
                }
            }
            return false;
        };
        const size_t first_of_line = words.size();
        int last_x = line_place.x - 1;
        for (int x = line_place.x; x < line_place.x + line_place.w; ++x) {
            if (!has_letter(x)) {
                continue;
            }
            if (words.size() == first_of_line || x - last_x > least_gap) {
                words.push_back({{x, line_place.y, 1, line_place.h}, number, x - last_x - 1, false});
            } else {
                words.back().source.w = x + 1 - words.back().source.x;
            }
            last_x = x;
        }
        if (words.size() == first_of_line) {
            continue;
        }
        const bool ends_sentence = has_full_stop;
        const int first_letter_row = find_first_letter_row(screen, line_place, is_letter);
        has_full_stop = ends_with_full_stop(screen, words.back().source, first_letter_row, is_letter);
        Word& first = words[first_of_line];
        if (first_of_line == 0) {
            first.begins_paragraph = true;
            continue;
        }
        const Rect& before = words[first_of_line - 1].source;
        const bool had_room = before.x + before.w + word_gap + first.source.w <= line_place.x + line_place.w;
        first.begins_paragraph = had_room && (number <= text_line || ends_sentence);
        if (!first.begins_paragraph) {
            first.gap = word_gap;
        }
    }
    return words;
}

// The new lines are `width` wide. They begin as far to the right as the first line of their paragraph does on the DS.
inline std::vector<Piece> put_into_lines(const std::vector<Word>& words, int width) {
    std::vector<Piece> pieces;
    int indent = 0;
    for (const Word& word : words) {
        if (word.begins_paragraph) {
            indent = word.gap;
        }
        if (pieces.empty()) {
            pieces.push_back({word.source, word.ds_line, 0, indent});
            continue;
        }
        Piece& last = pieces.back();
        const int x = last.end_x() + word.gap;
        if (word.begins_paragraph || x + word.source.w > width) {
            pieces.push_back({word.source, word.ds_line, last.line + 1, indent});
        } else if (word.ds_line == last.ds_line) {
            last.source.w = word.source.x + word.source.w - last.source.x;
        } else {
            pieces.push_back({word.source, word.ds_line, last.line, x});
        }
    }
    return pieces;
}

inline int line_count(const std::vector<Piece>& pieces) {
    return pieces.empty() ? 0 : pieces.back().line + 1;
}

template <class IsLetter>
std::vector<Piece> flow(Screen screen, const std::vector<Rect>& lines, int width, int text_line,
                        IsLetter is_letter) {
    return put_into_lines(find_words(screen, lines, text_line, is_letter), width);
}

// For a place with room for `most_lines`. Only a text that needs more gives up the DS's paragraphs: its next sentence
// follows on the same line. (Two sentences, each with one word left over, need five lines at 200 columns and four
// without the break: "This pin bears a motif of Ultima, the High Seraph.")
template <class IsLetter>
std::vector<Piece> flow_within(Screen screen, const std::vector<Rect>& lines, int width, int text_line, int most_lines,
                               IsLetter is_letter) {
    std::vector<Word> words = find_words(screen, lines, text_line, is_letter);
    std::vector<Piece> pieces = put_into_lines(words, width);
    if (line_count(pieces) <= most_lines) {
        return pieces;
    }
    for (Word& word : words) {
        if (word.begins_paragraph && word.ds_line > text_line) {
            word.begins_paragraph = false;
            word.gap = word_gap;
        }
    }
    return put_into_lines(words, width);
}

} // namespace viewer_text_flow
