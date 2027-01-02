#pragma once
#include "dev_picture_limits.hpp"
#include "dev_window_clan.hpp"

namespace viewer_system_config {
// Lower-screen columns are DS columns of the corrected 16:9 picture (runtime/dev_wide_clip.hpp,
// tools/prepare_dev_soft3d_source.py); the 3D-drawn CONFIG MENU box right of the centre arrives one
// column further right than in the old picture (right outline 221 -> 222, value column 162 -> 163).
using namespace viewer_clan;
constexpr uint32_t ground = 0x963c2c;

// The game's box around the four settings: 193 wide at column 31 in English and French, 218 at 19 in Spanish, as its
// window's numbers say. Whether the page is up, this box and the chosen row come from memory (dev_config_opening.hpp).
constexpr int english_w = 193;

// The first column of the values: the game leaves about 15 free columns after its longest setting.
inline int value_column(const uint32_t* lower, const Rect& box) {
    int last = box.x + 16;
    for (int x = box.x + 16; x < box.x + box.w - 5; ++x) {
        bool marked = false;
        for (int y = 39; y < 101 && !marked; ++y) {
            marked = picture_limits::ds_pixel(lower, x, y) != ground;
        }
        if (!marked) {
            continue;
        }
        if (x > box.x + 60 && x - last >= 12) {
            return x + 1; // after the outline of its first letter
        }
        last = x;
    }
    return box.x + 134;
}

enum class Ink { original, row, detail, heading };

inline void ink(const uint32_t* src, int stride, Rect r, std::vector<uint32_t>& c, int x, int y, Ink style) {
    for (int j = 0; j < r.h; ++j) {
        for (int i = 0; i < r.w; ++i) {
            uint32_t p = src[(r.y + j) * stride + r.x + i] & 0xffffffu;
            if (p == ground) {
                continue;
            }
            if (style == Ink::row) {
                if (p == 0xffcf6d) {
                    p = 0xdfd7cf;
                } else if (p == 0xff4d0c) {
                    p = 0x3c1c1c;
                }
            } else if (style == Ink::detail || style == Ink::heading) {
                // Keep the DS letter shapes and inline icons, changing only the
                // ink and outline of the text to the clan parchment colours.
                if (p == 0xdfd7cf || p == 0xffcf6d) {
                    p = style == Ink::detail ? 0x573b2e : 0x834634;
                } else if (p == 0x3c1c1c || p == 0xff4d0c) {
                    p = 0xe0c483;
                }
            }
            picture_limits::set_page_pixel(c, x + i, y + j, p);
        }
    }
}

// Columns from `first` up to, not including, `end`.
struct Columns {
    int first = 0;
    int end = 0;
};

// Where the inside of the game's help bar is in the wide picture. On the big map the bar stands in the middle; on an
// area map the widescreen view stretches it over the whole width, with the words at its left end. Its light upper rim
// tells the place.
inline Columns help_bar(const uint32_t* wide, int wide_width) {
    constexpr int rim_row = 130;
    constexpr uint32_t rim = 0xef6545;
    constexpr int least_width = 200; // the bar is at least 246 wide inside, nothing else in this row is nearly as long
    int start = 0;
    for (int x = 0; x <= wide_width; ++x) {
        const bool is_rim = x < wide_width && (wide[rim_row * wide_width + x] & 0xffffffu) == rim;
        if (is_rim) {
            continue;
        }
        if (x - start >= least_width) {
            return {start, x};
        }
        start = x + 1;
    }
    constexpr int margin = 8;
    return {margin, wide_width - margin}; // rather a piece of the map too much than a word too few
}

// With widescreen active the game's lower capture loses the beginning of a
// sentence. Take the complete live help from the wide plane, retaining the
// actual text and inline direction icon when the player changes a value.
// `bar`: only what lies inside the game's help bar; beside it is the map.
inline void help(const uint32_t* src, int stride, const Columns& bar, std::vector<uint32_t>& c, int left) {
    const int first = bar.first;
    const int end_of_bar = bar.end;
    const auto marked = [&](int x, int y) { return (src[y * stride + x] & 0xffffffu) != ground; };
    bool two_lines = false;
    for (int x = first; x < end_of_bar && !two_lines; ++x) {
        for (int y = 132; y < 140; ++y) {
            if (marked(x, y) || marked(x, y + 24)) {
                two_lines = true;
                break;
            }
        }
    }
    constexpr int right = 367;
    int dx = left;
    int dy = 75;
    for (int row = 0; row < (two_lines ? 2 : 1); ++row) {
        const int sy = two_lines ? 132 + 16 * row : 140;
        const auto occupied = [&](int x) {
            for (int j = 0; j < 16; ++j) {
                if (marked(x, sy + j)) {
                    return true;
                }
            }
            return false;
        };
        int last_end = -1;
        int x = first;
        while (x < end_of_bar) {
            while (x < end_of_bar && !occupied(x)) {
                ++x;
            }
            if (x >= end_of_bar) {
                break;
            }
            const int start = x;
            int end = x + 1;
            while (++x < end_of_bar && x - end < 3) {
                if (occupied(x)) {
                    end = x + 1;
                }
            }
            const int word_width = end - start;
            // Preserve the inter-word spacing of the live line.
            const int gap = dx == left ? 0 : last_end < 0 ? 3 : start - last_end;
            if (dx != left && dx + gap + word_width > right) {
                dx = left;
                dy += 16;
            } else {
                dx += gap;
            }
            if (word_width <= right - left && dy + 16 <= 176) {
                ink(src, stride, {start, sy, word_width, 16}, c, dx, dy, Ink::detail);
            }
            dx += word_width;
            last_end = end;
        }
    }
}

inline void back(const uint32_t* wide, int stride, std::vector<uint32_t>& c, Layout& hits) {
    // The top-right native B control is flush with the display edge. Mirror
    // the left rim to finish its cap while preserving its B and return arrow.
    constexpr int dx = 331;
    constexpr int dy = 174;
    constexpr int w = 39;
    constexpr int inset[] = {7, 5, 4, 3, 2, 1, 1, 0, 0, 0, 0, 0, 0, 1, 1, 2, 3, 4, 5, 7};
    // It starts at DS column 224, 32 columns before the edge (the old picture had it one further left).
    const int left = stride - 32;
    for (int j = 0; j < 20; ++j) {
        const int edge = inset[j];
        for (int i = edge; i < w - edge; ++i) {
            const int sx = i >= w - 1 - edge - 3 ? left + w - 1 - i : std::min(left + i, stride - 1);
            picture_limits::set_page_pixel(c, dx + i, dy + j, wide[j * stride + sx] & 0xffffffu);
        }
        const int n = std::min(w - edge, 32) - edge;
        hits.map({224 + edge, j, n, 1}, dx + edge, dy + j);
        const int tip = w - 2 * edge - n;
        if (tip > 0) {
            hits.map({256 - tip, j, tip, 1}, dx + edge + n, dy + j);
        }
    }
}

inline void change_hint(std::vector<uint32_t>& c, const viewer_law::Font& font, int x, int y, uint32_t codepoint) {
    const int glyph = font.index(codepoint);
    constexpr uint32_t palette[] = {0, 0x8a432c, 0x98482d, 0xffe6ac};
    for (int j = 0; j < 16; ++j) {
        for (int i = 0; i < 16; ++i) {
            const int level = font.level(glyph, i, j);
            if (level) {
                picture_limits::set_page_pixel(c, x + i, y + j, palette[level]);
            }
        }
    }
}

// `more`: how much wider the settings are than in English.
inline void config_card(const uint32_t* parchment, const DrawData& data, std::vector<uint32_t>& c, int more = 0) {
    system_paper(parchment, c, data.language());
    // Match the clan card with a shorter footer under this four-row list.
    rounded(c, 7, 19, 370, 178, 7, 0x795637);
    card(c, 7, 17, 370, 178);
    rounded(c, 11, 21, 362, 24, 5, 0x813e2c);
    band(c, 16, 43, 352, 1, 0xb77b48);
    band(c, 17, 172, 350, 1, 0xc39f66);
    label(c, data, 23, 23, data.word(viewer_words::config), 0x532b23, 0x8b4630, 0xffdda2);
    card(c, 12, 48, 203 + more, 121);
    rounded(c, 16, 51, 195 + more, 115, 3, 0x985234);
}

// The page without its help text and its B button. Returns the column where the help text begins.
inline int settings_page(const uint32_t* lower, const Rect& box, int selected, const uint32_t* parchment,
                         const DrawData& data, std::vector<uint32_t>& c, Layout& hits) {
    // Everything follows from the box and from the column of its values.
    const int more = box.w - english_w;
    const int label_x = box.x + 16;
    const int value = value_column(lower, box);
    const int end = box.x + box.w - 5;
    const int label_w = value - 10 - label_x;
    const int value_dx = value - label_x + 28;
    const int detail = 222 + more;
    config_card(parchment, data, c, more);
    for (int row = 0; row < 4; ++row) {
        const int sy = 38 + 16 * row;
        const int dy = 58 + 24 * row;
        if (row == selected) {
            rounded(c, 17, dy, 192 + more, 16, 3, 0xcf653c);
            rounded(c, 19, dy + 1, 188 + more, 14, 2, 0xff7d4d);
            // This game's font contains the fullwidth angle glyphs.
            change_hint(c, data.assets->font, value_dx - 8, dy, 0xff1c);
            change_hint(c, data.assets->font, 203 + more, dy, 0xff1e);
        }
        // One row higher than its cell: the accent of a capital letter begins above it.
        // The dot is 8 x 8 and begins one column left of the dark square.
        ink(lower, 256, {box.x + 5, sy, 10, 16}, c, 19, dy, Ink::original);
        ink(lower, 256, {label_x, sy - 1, label_w, 16}, c, 32, dy - 1, Ink::row);
        ink(lower, 256, {value - 2, sy - 1, end - value + 2, 16}, c, value_dx, dy - 1, Ink::row);
        // Preserve each control's native input, including the value column.
        hits.map({box.x + 4, sy, value - 8 - box.x, 16}, 17, dy);
        hits.map({value - 3, sy, end - value + 4, 16}, value_dx - 3, dy);
        hits.map({end - 9, sy, 9, 16}, 201 + more, dy);
    }
    ink(lower, 256, {label_x, 37 + 16 * selected, label_w, 16}, c, detail, 50, Ink::heading);
    band(c, detail, 66, 145 - more, 1, 0xc3a268);
    band(c, detail, 67, 145 - more, 1, 0xf7e1a4);
    return detail;
}

} // namespace viewer_system_config
