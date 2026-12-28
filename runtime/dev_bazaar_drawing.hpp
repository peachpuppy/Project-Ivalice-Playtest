#pragma once
// What every part of the Bazaar's page is drawn with: the colours of the two DS screens and of our page, and Painter,
// which draws boxes and words and copies from a DS screen to the page.
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

#include "dev_bazaar_memory.hpp"
#include "dev_picture_limits.hpp"
#include "dev_round_marks.hpp"
#include "dev_shop_cards.hpp"

namespace viewer_bazaar {

using Screen = const uint32_t*;
using Canvas = std::vector<uint32_t>;

// Colours of the DS screens. Some parts of the game write in a slightly darker pair of colours.
constexpr uint32_t ds_text = 0xdfd7cf;
constexpr uint32_t ds_text_shadow = 0x3c1c1c;
constexpr uint32_t ds_darker_text = 0xdbd3cb;
constexpr uint32_t ds_darker_text_shadow = 0x381818;
constexpr uint32_t ds_grey_text = 0x6d6965; // a material that the recipe cannot use
constexpr uint32_t ds_grey_text_shadow = 0x1c0c0c;
constexpr uint32_t ds_list_background = 0x8e4534;
constexpr uint32_t ds_marked_row = 0xff7d4d;
constexpr uint32_t ds_list_line = 0x652c2c;
constexpr uint32_t ds_header_edge = 0x4d1c1c;
constexpr uint32_t ds_loot_background = 0x69cb9a;
constexpr uint32_t ds_chosen_loot_background = 0xfbba41; // a material has been chosen for this row of the chart
constexpr uint32_t ds_item_background = 0x924138;
constexpr uint32_t ds_item_edge = 0xba6141;
constexpr uint32_t ds_chart_background = 0x08828a; // behind the chart, in three shades
constexpr uint32_t ds_chart_background_dark = 0x08718a;
constexpr uint32_t ds_chart_background_light = 0x089a8a;
constexpr uint32_t ds_floor = 0x753428;
constexpr uint32_t ds_marked_row_edge = 0xcf653c;
constexpr uint32_t ds_held_number = 0xffffe7;
constexpr uint32_t ds_red_grade = 0xef6d3c; // the letter A
constexpr uint32_t ds_window_background = 0x963c2c;
constexpr uint32_t ds_marked_answer = 0xffcf6d;
constexpr uint32_t ds_marked_answer_shadow = 0xff4d0c;
constexpr uint32_t ds_pointer = 0xffcf55; // the colour of the round mark that only the marked answer has
constexpr uint32_t ds_badge_face = 0xffffef;
constexpr uint32_t ds_badge_face_grey = 0x7d7d75;

// Colours of our page.
constexpr uint32_t light_text = 0xffefcd;
constexpr uint32_t light_text_shadow = 0x512d24;
constexpr uint32_t paper_ink = 0x573023;
constexpr uint32_t paper_ink_shadow = 0xe8c993;
constexpr uint32_t paper_grey_ink = 0x78664e;
constexpr uint32_t paper_grey_ink_shadow = 0xe4c998;
constexpr uint32_t marked_row_background = 0xf58a4e;
constexpr uint32_t marked_answer_background = 0xac522e;
constexpr uint32_t marked_answer_shadow = 0x9e3e19;
constexpr uint32_t loot_edge = 0x0a555f;
constexpr uint32_t item_edge = 0x61362d;
constexpr uint32_t window_edge = 0x46261e;
constexpr uint32_t window_background = 0x8c412f;

// Outside the screen: the brown of its floor, which every reader below leaves out.
inline uint32_t pixel(Screen screen, int x, int y) {
    return y < 0 || y >= 192 || x < 0 || x >= 256 ? ds_floor : screen[y * 256 + x] & 0xffffffu;
}

inline bool is_text(uint32_t colour) {
    return colour == ds_text_shadow || colour == ds_text || colour == ds_darker_text_shadow ||
           colour == ds_darker_text;
}

inline bool is_warm_background(uint32_t colour) {
    const int red = int(colour >> 16);
    const int green = int((colour >> 8) & 255);
    const int blue = int(colour & 255);
    return red >= 86 && green >= 36 && green < 150 && blue < 99 && 100 * red >= 145 * green && green <= blue + 65;
}

constexpr int not_drawn = -1;

struct Painter {
    Canvas& canvas;
    viewer_clan::Layout& hits;
    const viewer_law::Assets* assets;

    void draw_box(Rect area, uint32_t edge, uint32_t fill) {
        viewer_clan::rounded(canvas, area.x, area.y, area.w, area.h, 3, edge);
        viewer_clan::rounded(canvas, area.x + 1, area.y + 1, area.w - 2, area.h - 2, 2, fill);
    }

    const char* word(viewer_words::Word which) const { return viewer_clan::DrawData{assets}.word(which); }

    void draw_label(int x, int y, const char* text, bool is_on_paper = false) {
        viewer_clan::label(canvas, {assets}, x, y, text, is_on_paper ? 0xd8b985 : light_text_shadow,
                           is_on_paper ? 0xf1d5a1 : 0x7c422a, is_on_paper ? paper_ink : light_text);
    }

    template <class ColourOnPage>
    void copy(Screen screen, Rect source, int x, int y, ColourOnPage colour_on_page) {
        for (int row = 0; row < source.h; ++row) {
            for (int column = 0; column < source.w; ++column) {
                if (source.y + row < 0 || source.y + row >= 192 || source.x + column >= 256) {
                    continue;
                }
                const int colour = colour_on_page(pixel(screen, source.x + column, source.y + row));
                if (colour != not_drawn) {
                    picture_limits::set_page_pixel(canvas, x + column, y + row, static_cast<uint32_t>(colour));
                }
            }
        }
    }
};

inline int as_text_on_paper(uint32_t colour) {
    if (colour == ds_text || colour == ds_darker_text) {
        return paper_ink;
    }
    if (colour == ds_text_shadow || colour == ds_darker_text_shadow) {
        return paper_ink_shadow;
    }
    if (colour == ds_grey_text) {
        return paper_grey_ink;
    }
    if (colour == ds_grey_text_shadow) {
        return paper_grey_ink_shadow;
    }
    return not_drawn;
}

inline int as_light_text(uint32_t colour) {
    return is_text(colour) ? int(colour) : not_drawn;
}

inline int unchanged(uint32_t colour) {
    return int(colour);
}

// For Painter::copy: only these colours are copied.
template <size_t count>
auto only(const std::array<uint32_t, count>& colours) {
    return [&colours](uint32_t colour) {
        const bool is_wanted = std::find(colours.begin(), colours.end(), colour) != colours.end();
        return is_wanted ? int(colour) : not_drawn;
    };
}

inline int without_warm_background(uint32_t colour) {
    return is_warm_background(colour) ? not_drawn : int(colour);
}

inline int as_round_mark(uint32_t colour) {
    return viewer_round_marks::is_mark(colour) ? static_cast<int>(colour) : not_drawn;
}

// Behind the chart.
constexpr uint32_t chart_panel = 0x176870;

inline void draw_chart_panel(Painter& painter) {
    painter.draw_box({220, 32, 154, 143}, 0x765333, chart_panel);
}

inline void draw_empty_card(Painter& painter) {
    viewer_clan::system_paper(nullptr, painter.canvas);
    viewer_clan::card(painter.canvas, 5, 6, 374, 209);
    painter.draw_box({9, 9, 366, 21}, 0xc89a60, 0x7b3e2d);
    painter.draw_box({10, 32, 207, 143}, 0xa47c53, 0xe9cd95);
    draw_chart_panel(painter);
    viewer_clan::band(painter.canvas, 12, 174, 359, 1, 0xb49365);
    painter.draw_label(15, 12, painter.word(viewer_words::bazaar));
}

// Moves what is drawn in `area` and leaves the empty card behind. Nothing goes past the edges of `area`.
inline void slide_part(Painter& painter, const Canvas& empty_card, Rect area, int right, int down) {
    if (!right && !down) {
        return;
    }
    Canvas before(size_t(area.w) * size_t(area.h));
    for (int y = 0; y < area.h; ++y) {
        std::copy_n(painter.canvas.data() + (area.y + y) * viewer_clan::width + area.x, area.w,
                    before.data() + y * area.w);
    }
    for (int y = 0; y < area.h; ++y) {
        for (int x = 0; x < area.w; ++x) {
            const int from_x = x - right;
            const int from_y = y - down;
            const size_t to = size_t((area.y + y) * viewer_clan::width + area.x + x);
            painter.canvas[to] = from_x >= 0 && from_x < area.w && from_y >= 0 && from_y < area.h
                                     ? before[size_t(from_y * area.w + from_x)]
                                     : empty_card[to];
        }
    }
}

// How much of `distance` a part still has to go to its place.
inline int distance_left(int slide_progress, int distance) {
    return (distance * (Slide::in_place - slide_progress) + Slide::in_place / 2) / Slide::in_place;
}

inline std::vector<uint32_t> cut_out(Painter& painter, Rect area) {
    std::vector<uint32_t> pixels;
    pixels.reserve(size_t(area.w) * size_t(area.h));
    for (int y = area.y; y < area.y + area.h; ++y) {
        const auto row = painter.canvas.begin() + y * viewer_clan::width + area.x;
        pixels.insert(pixels.end(), row, row + area.w);
    }
    return pixels;
}

} // namespace viewer_bazaar
