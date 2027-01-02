#pragma once
#include "dev_window_clan.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// Made-up letters that are built like the game's: strokes from row 4 to row 11, tails down to row 13, accents above, and
// an outline of one pixel that reaches into the cell of the next letter. No game data.
inline viewer_law::Font outlined_letters() {
    constexpr int first_character = 32, characters = 224, cell = 16;
    viewer_law::Font font;
    font.image.assign(2 + 4 * characters, 0);
    for (int i = 0; i < characters; ++i) {
        const char letter = static_cast<char>(first_character + i);
        const auto is_one_of = [&](const char* letters) { return letter && std::strchr(letters, letter); };
        const int strokes = letter == ' ' ? 0 : is_one_of("il.'") ? 1 : is_one_of("crtfs") ? 3 : is_one_of("mwMW") ? 5 : 4;
        const int top = is_one_of("\xC9") ? 1 : is_one_of("\xE1\xE9\xED\xEE\xF3") ? 3 : 4;
        const int bottom = is_one_of("gjpqyQ") ? 13 : 11;
        const auto is_stroke = [&](int x, int y) { return x >= 1 && x <= strokes && y >= top && y <= bottom; };
        const auto place = static_cast<uint32_t>(font.image.size());
        std::memcpy(font.image.data() + 2 + 4 * i, &place, sizeof(place));
        font.chars.push_back(static_cast<uint32_t>(first_character + i));
        font.width.push_back(static_cast<uint8_t>(letter == ' ' ? 4 : strokes + 1));
        font.image.insert(font.image.end(), {4 + 4 * cell, 0, 0, 0});
        for (int y = 0; y < cell; ++y) {
            uint32_t row = 0;
            for (int x = 0; x < cell; ++x) {
                bool is_near = false;
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        is_near |= is_stroke(x + dx, y + dy);
                    }
                }
                const uint32_t level = is_stroke(x, y) ? 3 : is_near ? 1 : 0;
                row |= level << (2 * x);
            }
            for (int byte = 0; byte < 4; ++byte) {
                font.image.push_back(static_cast<uint8_t>(row >> (8 * byte)));
            }
        }
    }
    return font;
}

// Ends the test unless every stroke of `text` is on the canvas, with its first letter's cell at (x, y).
inline void check_whole_letters(const std::vector<uint32_t>& canvas, const viewer_law::Font& font, const std::string& text,
                                int x, int y, uint32_t colour, const std::vector<int>* steps = nullptr) {
    constexpr int cell = 16, stroke = 3;
    for (size_t i = 0; i < text.size(); ++i) {
        const int glyph = font.index(viewer_law::codepoint(static_cast<unsigned char>(text[i])));
        for (int dy = 0; dy < cell; ++dy) {
            for (int dx = 0; dx < cell; ++dx) {
                const auto place = static_cast<size_t>((y + dy) * viewer_clan::width + x + dx);
                if (font.level(glyph, dx, dy) == stroke && canvas[place] != colour) {
                    std::fprintf(stderr, "letter %zu of \"%s\" has lost the pixel %d,%d\n", i, text.c_str(), dx, dy);
                    std::exit(1);
                }
            }
        }
        x += steps ? (*steps)[i] : font.advance(glyph);
    }
}
