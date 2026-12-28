#pragma once
// The instructions of the first Dispatch, for example "Choose a leader", and the message "Dispatching party".
//
// The game shows them in a window of one to three lines over the middle of the lower screen.
// How wide and how high it is depends on the language. In 16:9 the text stands in a bar below
// the board, which has room for two lines. dev_dispatch_view.hpp recognises the window,
// dev_dispatch_board.hpp draws the bar.
#include "dev_dispatch_cards.hpp"

#include <vector>

namespace viewer_dispatch {

// From the outer edge of the game's window to its first line of text.
constexpr int instruction_frame = 4;
constexpr int instruction_line_height = 16;
// The game's font leaves this many empty columns between two words, and none inside a word.
constexpr int instruction_word_gap = 3;

constexpr int instruction_bar_lines = 2;
constexpr int instruction_bar_x = 20;
constexpr int instruction_bar_y = 176;
// Back stands at the right end of the bar, from column 332. The text ends a little before it.
constexpr int instruction_end_before_back = 328;

inline int instruction_line_count(Rect window) {
    return (window.h - 2 * instruction_frame) / instruction_line_height;
}

// The widest window known is the Spanish one with 246 columns.
constexpr int narrowest_window = 40;
constexpr int widest_window = 252;
constexpr int most_window_lines = 3;

// The game centres these windows on its lower screen in every language.
inline bool is_instruction_window(Rect window) {
    const int lines = instruction_line_count(window);
    const bool whole_lines = window.h == 2 * instruction_frame + lines * instruction_line_height;
    const bool possible_lines = lines >= 1 && lines <= most_window_lines;
    const bool centred_across = std::abs(2 * window.x + window.w - 256) <= 2;
    const bool centred_down = 2 * window.y + window.h == 192;
    const bool possible_width = window.w >= narrowest_window && window.w <= widest_window;
    return whole_lines && possible_lines && centred_across && centred_down && possible_width;
}

struct InstructionWord {
    Rect place;  // on the game's lower screen
    int line = 0;
};

inline std::vector<InstructionWord> find_instruction_words(const uint32_t* lower, Rect window) {
    const uint32_t paper = px(lower, window.x + instruction_frame, window.y + instruction_frame + 1);
    const int first_x = window.x + instruction_frame;
    const int end_x = window.x + window.w - instruction_frame;

    std::vector<InstructionWord> words;
    for (int line = 0; line < instruction_line_count(window); ++line) {
        const int line_y = window.y + instruction_frame + line * instruction_line_height;
        const auto has_ink = [&](int x) {
            for (int y = line_y; y < line_y + instruction_line_height; ++y) {
                if (px(lower, x, y) != paper) return true;
            }
            return false;
        };

        int empty_columns = instruction_word_gap;  // the first letter of a line starts a word
        for (int x = first_x; x < end_x; ++x) {
            if (!has_ink(x)) {
                ++empty_columns;
                continue;
            }
            if (empty_columns >= instruction_word_gap) {
                words.push_back({{x, line_y, 1, instruction_line_height}, line});
            } else {
                words.back().place.w = x + 1 - words.back().place.x;
            }
            empty_columns = 0;
        }
    }
    return words;
}

// Neighbouring words that stay together: where they are on the game's screen, and where in the bar.
struct InstructionPiece {
    Rect source;
    int source_line = 0;
    int bar_line = 0;
    int bar_x = 0;  // from the start of the bar's text
    int end() const { return bar_x + source.w; }
};

// Breaks the text anew so that it fits into the bar. False when it needs more lines than the bar has.
inline bool wrap_instruction(const std::vector<InstructionWord>& words, int bar_width,
                             std::vector<InstructionPiece>& pieces) {
    pieces.clear();
    int bar_line = 0;
    int end_x = 0;
    for (const InstructionWord& word : words) {
        int start_x = end_x ? end_x + instruction_word_gap : 0;
        if (start_x + word.place.w > bar_width) {
            ++bar_line;
            start_x = 0;
        }
        if (bar_line == instruction_bar_lines || word.place.w > bar_width) return false;

        const bool follows_last_piece = !pieces.empty() && start_x > 0 && pieces.back().source_line == word.line;
        if (follows_last_piece) {
            Rect& source = pieces.back().source;
            source.w = word.place.x + word.place.w - source.x;
        } else {
            pieces.push_back({word.place, word.line, bar_line, start_x});
        }
        end_x = pieces.back().end();
    }
    return true;
}

// Draws the text of the game's window into the bar. `bar_end` is the first column it must not reach.
inline bool draw_instruction(Canvas& canvas, Layout& hits, const uint32_t* lower, Rect window, int bar_end) {
    const int text_x = window.x + instruction_frame;
    const int text_y = window.y + instruction_frame;
    const int text_width = window.w - 2 * instruction_frame;

    const int lines = instruction_line_count(window);
    if (lines <= instruction_bar_lines && instruction_bar_x + text_width <= bar_end) {
        const Rect whole_text{text_x, text_y, text_width, lines * instruction_line_height};
        const int empty_lines = instruction_bar_lines - lines;  // a single line stands in the middle of the bar
        const int bar_y = instruction_bar_y + empty_lines * instruction_line_height / 2;
        lower_piece(canvas, hits, lower, whole_text, instruction_bar_x, bar_y);
        return true;
    }

    const std::vector<InstructionWord> words = find_instruction_words(lower, window);
    if (words.empty()) return true;  // the window is empty while the game changes its text

    const int left_margin = words.front().place.x - text_x;
    const int bar_x = instruction_bar_x + left_margin;
    std::vector<InstructionPiece> pieces;
    if (!wrap_instruction(words, bar_end - bar_x, pieces)) return false;
    for (const InstructionPiece& piece : pieces) {
        const int y = instruction_bar_y + piece.bar_line * instruction_line_height;
        lower_piece(canvas, hits, lower, piece.source, bar_x + piece.bar_x, y);
    }
    return true;
}

// The words of the game's instruction window, as they stood there last.
//
// After a press of A the game clears the words at once, but its window stands empty for about ten more pictures: until
// the next words come, or until the window closes. Our bar would be a bare red box for that long. So the bar shows the
// last words until there are new ones, and when it goes, they go with it.
class InstructionWords {
public:
    // The lower screen to draw the bar from: the game's own, with the last words where its window stands empty.
    const uint32_t* follow(const uint32_t* lower, Rect window) {
        const Rect text{window.x + instruction_frame, window.y + instruction_frame, window.w - 2 * instruction_frame,
                        window.h - 2 * instruction_frame};
        if (!find_instruction_words(lower, window).empty()) {
            last_window = window;
            last_words.clear();
            for (int y = text.y; y < text.y + text.h; ++y) {
                for (int x = text.x; x < text.x + text.w; ++x) last_words.push_back(lower[y * screen_width + x]);
            }
            return lower;
        }
        if (last_words.empty() || !(last_window == window)) return lower;

        screen.assign(lower, lower + screen_width * screen_height);
        auto word_pixel = last_words.begin();
        for (int y = text.y; y < text.y + text.h; ++y) {
            for (int x = text.x; x < text.x + text.w; ++x) screen[y * screen_width + x] = *word_pixel++;
        }
        return screen.data();
    }

    // The window is gone. The next one starts without words.
    void forget() { last_words.clear(); }

private:
    static constexpr int screen_width = 256, screen_height = 192;

    Rect last_window;
    Canvas last_words;
    Canvas screen;
};

}  // namespace viewer_dispatch
