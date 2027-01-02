#pragma once
// What the Judge card and the law tab are drawn with: colours, text in the game's font, the X and O marks, the "!" and
// the shape of the card.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "dev_game_font.hpp"
#include "dev_law_text.hpp"
#include "dev_ui_fade.hpp"
#include "dev_window_shop.hpp"

namespace viewer_law {

constexpr uint32_t card_clear = 0xff000000u; // not drawn (the rounded corners), so the battlefield shows there
constexpr uint32_t bar_colour = 0xb23028;
constexpr uint32_t bar_edge_colour = 0x822818;
constexpr uint32_t strip_colour = 0xebd38a;
constexpr uint32_t paper_colour = 0xdbc371;
constexpr uint32_t rule_colour = 0xcbaa59;
constexpr uint32_t tab_colour = 0x922818;
constexpr uint32_t exclamation_colour = 0xfbcb49;
constexpr uint32_t exclamation_shade_colour = 0xc37130;
constexpr uint32_t outline_colour = 0x3c1c1c;
constexpr uint32_t medallion_ring_colour = 0xe3c379;
constexpr uint32_t medallion_colour = 0xe3cb79;
constexpr uint32_t forbidden_label_colour = 0xba5951;
constexpr uint32_t privilege_label_colour = 0x69828a;

struct Ink {
    uint32_t outline;
    uint32_t shadow;
    uint32_t ink;
};

constexpr Ink ink_objective{0x712010, 0x712010, 0xe3c379};
constexpr Ink ink_law{0xc3aa61, 0xcb7151, 0x8a0800};
constexpr Ink ink_privilege{0xc3aa61, 0x69928a, 0x004151};
constexpr int card_text_x = 40;
constexpr int judge_radius = 19;
// Newly drawn "!" for the tab (slanted, as the game's), '#' = mark.
constexpr const char* exclamation_mark[13] = {"....##.", "...###.", "...###.", "..###..", "..###..",
                                              "..##...", ".###...", ".##....", ".##....", ".#.....",
                                              ".......", "##.....", "##....."};

// Colours sampled from the game's law header (966-82 captures, three battles): the X / O marks.
constexpr uint32_t mark_colour = 0xf3d382;
constexpr uint32_t mark_shade_colour = 0xb29a59;

// Newly drawn marks (DS pixels). '#' = mark, '+' = its shade.
constexpr const char* x_mark[11] = {"##.......##", "###.....###", ".###...###.", "..###.###..",
                                    "...#####...", "....###....", "...#####...", "..###.###..",
                                    ".###...###.", "###.....###", "##.......##"};
constexpr const char* o_mark[11] = {"...#####...", "..#######..", ".###...###.", "###.....###",
                                    "##.......##", "##.......##", "##.......##", "###.....###",
                                    ".###...###.", "..#######..", "...#####..."};

struct Painter {
    uint32_t* out;
    int width;
    int height;

    void put(int x, int y, uint32_t colour) const {
        if (x >= 0 && y >= 0 && x < width && y < height) {
            out[y * width + x] = colour;
        }
    }

    void box(int x, int y, int box_width, int box_height, uint32_t colour) const {
        for (int row = y; row < y + box_height; ++row) {
            for (int column = x; column < x + box_width; ++column) {
                put(column, row, colour);
            }
        }
    }

    // Every '#' of a small picture made of lines of text.
    void picture(const char* const* rows, int row_count, int x, int y, uint32_t colour) const {
        for (int row = 0; row < row_count; ++row) {
            for (int column = 0; rows[row][column]; ++column) {
                if (rows[row][column] == '#') {
                    put(x + column, y + row, colour);
                }
            }
        }
    }

    // The same with its shade one pixel to the right and below.
    void mark(const char* const* rows, int row_count, int x, int y, uint32_t ink, uint32_t shade) const {
        picture(rows, row_count, x + 1, y + 1, shade);
        picture(rows, row_count, x, y, ink);
    }

    // An element icon of the shop, 7 pixels wide and high. `letter`: its panel character (is_icon).
    void element_icon(int x, int y, char letter) const {
        const viewer_shop::Icon& icon = viewer_shop::element_icon[letter - 0x10];
        for (int row = 0; row < 7; ++row) {
            for (int column = 0; icon.row[row][column]; ++column) {
                const char part = icon.row[row][column];
                if (part != '.') {
                    put(x + column, y + row, part == 'a' ? icon.a : part == 'b' ? icon.b : icon.c);
                }
            }
        }
    }
};

// The card's labels in the shared pixel font. One letter more, for the card only: E with a grave accent
// (French), as the game's own label does it: the accent on the free row above the letters, a blank row,
// then an E one row shorter, so all letters stand on the same line. Elsewhere that font has no free row
// above the letters, so there the letter stays a plain E. Rows here start one row above the letters.
constexpr const char* label_e_with_grave[8] = {".##..", ".....", "#####", "#....", "####.", "#....", "#....", "#####"};

inline void draw_label(const Painter& painter, int x, int y, const char* text, uint32_t colour) {
    for (; *text; ++text) {
        const viewer_shop::Glyph* glyph = viewer_shop::glyph(*text);
        const bool has_grave = *text == '\xC8';
        const char* const* rows = has_grave ? label_e_with_grave : glyph ? glyph->row : nullptr;
        const int row_count = has_grave ? 8 : 7;
        const int top = has_grave ? y - 1 : y;
        int filled_rows = 0;
        while (rows && filled_rows < row_count && rows[filled_rows]) {
            ++filled_rows;
        }
        painter.picture(rows, filled_rows, x, top, colour);
        x += viewer_shop::glyph_w(glyph) + 1;
    }
}

// One layer of a letter: its outline (1), its shadow (2) or its ink (3), as Font::level numbers them.
inline void draw_letter_layer(const Painter& painter, const Font& font, int glyph, int x, int y, int layer,
                              const Ink& colours) {
    const uint32_t colour = layer == 3 ? colours.ink : layer == 2 ? colours.shadow : colours.outline;
    for (int row = 0; row < 16; ++row) {
        for (int column = 0; column < 16; ++column) {
            if (font.level(glyph, column, row) == layer) {
                painter.put(x + column, y + row, colour);
            }
        }
    }
}

// Text in the game's font: outlines, then shadows, then ink over the whole line, as the game layers
// them. Element icons stay the shared 7-pixel icons. Returns the end x.
inline int card_text(const Painter& painter, const Font& font, int x, int y, const char* text, const Ink& colours,
                     int right) {
    int end = x;
    for (int layer = 1; layer <= 3; ++layer) {
        int letter_x = x;
        for (const char* letter = text; letter && *letter; ++letter) {
            if (is_icon(*letter)) {
                if (letter_x + 7 > right) {
                    break;
                }
                if (layer == 3) {
                    painter.element_icon(letter_x, y + 5, *letter);
                }
                letter_x += 8;
                continue;
            }
            const int glyph = font.index(codepoint(*letter));
            const int advance = font.advance(glyph < 0 ? 0 : glyph);
            if (letter_x + advance > right) {
                break;
            }
            if (glyph >= 0) {
                draw_letter_layer(painter, font, glyph, letter_x, y, layer, colours);
            }
            letter_x += advance;
        }
        end = letter_x;
    }
    return end;
}

inline int card_text_width(const Font& font, const char* text) {
    int width = 0;
    for (; text && *text; ++text) {
        width += is_icon(*text) ? 8 : font.advance(std::max(0, font.index(codepoint(*text))));
    }
    return width;
}

// The card's corners as on the game's UNIT MENU card (owner: some corners sharper, some rounder): a 1-px
// notch at the top, the 5-px diagonal at the bottom. It rests below the Judge button, away from the
// screen's edge, so it keeps its frame on all four sides.
inline dev_ui_fade::Shape card_shape(int width, int height) {
    dev_ui_fade::Shape shape;
    shape.w = width;
    shape.h = height;
    shape.tl = shape.tr = dev_ui_fade::Corner::notch;
    shape.bl = shape.br = dev_ui_fade::Corner::chamfer;
    return shape;
}

inline bool card_inside(int x, int y, int width, int height) {
    return dev_ui_fade::shape_inside(card_shape(width, height), x, y, 0);
}

inline void put_inside_card(const Painter& painter, int x, int y, uint32_t colour) {
    if (card_inside(x, y, painter.width, painter.height)) {
        painter.put(x, y, colour);
    }
}

// The card's shape in rows of colour, nothing else on the picture. `row_colour(y)`: the colour of a row.
template <class RowColour>
void draw_rows(const Painter& painter, RowColour row_colour) {
    painter.box(0, 0, painter.width, painter.height, card_clear);
    for (int y = 0; y < painter.height; ++y) {
        for (int x = 0; x < painter.width; ++x) {
            put_inside_card(painter, x, y, row_colour(y));
        }
    }
}

// The "!" in the upper left corner. The bar, `bar_rows` high, bulges down under it; the tab itself is a dark disc that
// runs off the corner.
inline void draw_exclamation_tab(const Painter& painter, int bar_rows) {
    constexpr int bulge_width = 26;
    constexpr double bulge_rows = 6.0;
    for (int x = 0; x < bulge_width; ++x) {
        const double along = x / static_cast<double>(bulge_width);
        const int bulge = static_cast<int>(bulge_rows * std::sqrt(std::max(0.0, 1.0 - along * along)));
        const int bulge_end = bar_rows + 1 + bulge;
        for (int y = bar_rows; y < bulge_end + 2 && y < painter.height; ++y) {
            put_inside_card(painter, x, y, y < bulge_end ? bar_colour : bar_edge_colour);
        }
    }
    constexpr int disc_x = 10;
    constexpr int disc_y = 6;
    constexpr int disc_radius = 13;
    for (int y = 0; y < 21; ++y) {
        for (int x = 0; x < 24; ++x) {
            const int across = x - disc_x;
            const int down = y - disc_y;
            if (across * across + down * down <= disc_radius * disc_radius) {
                put_inside_card(painter, x, y, tab_colour);
            }
        }
    }
    painter.mark(exclamation_mark, 13, 7, 3, exclamation_colour, exclamation_shade_colour);
}

// The game's soft edge on the card's paper and bar, in their own colours, and the game's dark outline.
inline void draw_card_edge(const Painter& painter) {
    const int width = painter.width;
    const int height = painter.height;
    const auto inside = [&](int x, int y, int rows_in) {
        return dev_ui_fade::shape_inside(card_shape(width, height), x, y, rows_in);
    };
    dev_ui_fade::apply(painter.out, width, height, paper_colour, strip_colour, 1, inside);
    dev_ui_fade::apply(painter.out, width, height, bar_colour, dev_ui_fade::light_of(bar_colour), 1, inside);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const bool is_surrounded = card_inside(x - 1, y, width, height) && card_inside(x + 1, y, width, height) &&
                                       card_inside(x, y - 1, width, height) && card_inside(x, y + 1, width, height);
            if (!is_surrounded) {
                put_inside_card(painter, x, y, outline_colour);
            }
        }
    }
}

// The beginning of a row: the label on its strip and the X or O below it on the paper.
constexpr int strip_rows = 6;

inline void draw_row_label(const Painter& painter, int strip_y, const char* label, uint32_t label_colour,
                           const char* const* mark, int mark_x) {
    draw_label(painter, 26, strip_y + 1, label, label_colour); // one row lower than the strip, for room under the bar
    painter.mark(mark, 11, mark_x, strip_y + 9, mark_colour, mark_shade_colour);
}

} // namespace viewer_law
