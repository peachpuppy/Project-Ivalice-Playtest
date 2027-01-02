#pragma once
// The objective read back from the DS upper screen, for battles that use its place in memory again.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "dev_game_font.hpp"
#include "dev_law_drawing.hpp"
#include "dev_law_state.hpp"
#include "dev_law_text.hpp"
#include "dev_window_hud.hpp"

namespace viewer_law {

constexpr int screen_line_x = 32; // where the text begins
constexpr int screen_line_end = 252;
constexpr int screen_line_rows = 16;

// The ink of the bar, one number for each column of the screen with one bit for each row.
struct BarInk {
    std::array<uint16_t, 256> columns{};
    int end = 0;       // behind the last column with ink; 0: no text
    uint64_t mark = 0; // another number for another text
};

// The bar's two colours. It is teal on the page after a broken law (dev_window_broken_law.hpp).
struct BarColours {
    uint32_t bar;
    uint32_t ink;
};

inline BarColours bar_colours(const uint32_t* upper) {
    constexpr BarColours law_page{bar_colour, 0xe3c379u};
    constexpr BarColours broken_law_page{0x30928au, 0xaaba9au};
    const bool is_teal = viewer_hud::close_to(upper[1 * 256 + 250] & 0xffffffu, broken_law_page.bar, 10);
    return is_teal ? broken_law_page : law_page;
}

inline bool is_bar_in_full_light(const uint32_t* upper, const BarColours& colours) {
    for (const auto& [x, y] : {std::pair{31, 1}, std::pair{140, 1}, std::pair{250, 1}, std::pair{250, 14}}) {
        if (!viewer_hud::close_to(upper[y * 256 + x] & 0xffffffu, colours.bar, 10)) {
            return false;
        }
    }
    return true;
}

inline BarInk read_bar_ink(const uint32_t* upper, const BarColours& colours) {
    BarInk ink;
    ink.mark = 1469598103934665603ull;
    for (int x = screen_line_x; x < screen_line_end; ++x) {
        uint16_t& column = ink.columns[static_cast<size_t>(x)];
        for (int y = 0; y < screen_line_rows; ++y) {
            if (viewer_hud::close_to(upper[y * 256 + x] & 0xffffffu, colours.ink, 10)) {
                column |= static_cast<uint16_t>(1u << y);
            }
        }
        if (column) {
            ink.end = x + 1;
        }
        ink.mark = (ink.mark ^ column) * 1099511628211ull;
    }
    return ink;
}

// A letter as it looks on the bar: the ink of its columns.
struct LetterInk {
    char letter;
    int advance;
    std::array<uint16_t, 16> columns;
};

inline std::vector<LetterInk> letters_with_ink(const Font& font) {
    std::vector<LetterInk> letters;
    for (int code = 32; code < 256; ++code) {
        const char letter = static_cast<char>(code);
        const int glyph = is_icon(letter) ? -1 : font.index(codepoint(letter));
        if (glyph < 0 || font.advance(glyph) <= 0) {
            continue;
        }
        LetterInk found{letter, std::min(16, font.advance(glyph)), {}};
        bool has_ink = false;
        for (int x = 0; x < 16; ++x) {
            for (int y = 0; y < 16; ++y) {
                if (font.level(glyph, x, y) == 3) {
                    found.columns[static_cast<size_t>(x)] |= static_cast<uint16_t>(1u << y);
                    has_ink = true;
                }
            }
        }
        if (has_ink || letter == ' ') {
            letters.push_back(found);
        }
    }
    return letters;
}

// Finds the letters that together have exactly the ink of the bar. Where no letter fits, the last one was wrong: back,
// and on with the next that fits there.
struct LineReader {
    const BarInk& ink;
    const std::vector<LetterInk>& letters;
    std::string line{};
    std::array<bool, 256> is_dead_end{};

    bool fits(const LetterInk& letter, int x) const {
        for (int i = 0; i < letter.advance; ++i) {
            if (x + i >= 256 || ink.columns[static_cast<size_t>(x + i)] != letter.columns[static_cast<size_t>(i)]) {
                return false;
            }
        }
        return true;
    }

    // True: `line` has all letters from this column to the end of the text.
    bool read_from(int x) {
        if (x >= ink.end) {
            return true;
        }
        if (is_dead_end[static_cast<size_t>(x)] || static_cast<int>(line.size()) >= text_cap - 1) {
            return false;
        }
        for (const LetterInk& letter : letters) {
            if (!fits(letter, x)) {
                continue;
            }
            line.push_back(letter.letter);
            if (read_from(x + letter.advance)) {
                return true;
            }
            line.pop_back();
        }
        is_dead_end[static_cast<size_t>(x)] = true;
        return false;
    }
};

// The objective as the DS upper screen shows it. The game reads the text once, to draw that bar, and some battles then
// use its memory for something else (Asp from the first turn on, the final battle after its opening), so the Judge card
// had nothing to say there. The bar itself stays, drawn in the game's font at 32,0: read back glyph by glyph, every ink
// pixel must fit (like card_text, the other way round). Only when the bar changes; a dimmed or covered bar changes
// nothing.
struct ScreenLine {
    std::string text;

    void reset() {
        text.clear();
        mark_ = 0;
    }

    void update(const uint32_t* upper, const Font& font) {
        if (!upper || !font.ok()) {
            return;
        }
        const BarColours colours = bar_colours(upper);
        if (!is_bar_in_full_light(upper, colours)) {
            return;
        }
        const BarInk ink = read_bar_ink(upper, colours);
        if (!ink.end || ink.mark == mark_) {
            return;
        }
        mark_ = ink.mark;
        const std::vector<LetterInk> letters = letters_with_ink(font);
        LineReader reader{ink, letters};
        if (!reader.read_from(screen_line_x) || reader.line.empty() || reader.line[0] == ' ') {
            return;
        }
        while (reader.line.back() == ' ') {
            reader.line.pop_back();
        }
        text = reader.line;
    }

private:
    uint64_t mark_ = 0; // of the ink that was read last
};

} // namespace viewer_law
