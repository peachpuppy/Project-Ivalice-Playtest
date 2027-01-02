#pragma once
// The upper part of the placement card (dev_window_roster.hpp): the battle's objective and its law.
#include <algorithm>
#include <cstdint>
#include "dev_window_roster_canvas.hpp"
#include "dev_window_strip.hpp"

namespace viewer_roster {

// The card inside its frame.
constexpr int in_x = 80;
constexpr int in_w = 239;
constexpr int in_h = 70;

constexpr uint32_t c_rim = 0x55bfdb;
constexpr uint32_t c_bar = 0xb23028;
constexpr uint32_t c_bar_edge = 0x822818;
constexpr uint32_t c_paper = 0xdbc371;
constexpr uint32_t c_rule = 0xcbaa59;
constexpr uint32_t c_mark = 0xf3d382;
constexpr uint32_t c_mark_shade = 0xb29a59;

constexpr int header_h = 27; // the line under it is row 27

// The law's crossed mark for the narrow row.
constexpr int small_mark_size = 11;
constexpr const char* small_mark[small_mark_size] = {".x.......x.", "xXx.....xXx", ".xXx...xXx.", "..xXx.xXx..",
                                                     "...xXxXx...", "....xXx....", "...xXxXx...", "..xXx.xXx..",
                                                     ".xXx...xXx.", "xXx.....xXx", ".x.......x."};

struct HeaderLook {
    bool law = false;
    bool rows = false;    // the objective above the law, not beside it
    int split = 0;        // the first column of the law, if it stands beside
    int red_h = header_h; // the height of the objective's row
    int extra = 0;        // how much higher than header_h it is
};

inline HeaderLook header_look(const viewer_strip::Header& header) {
    HeaderLook look;
    look.law = !header.label.empty() || !header.law.empty();
    if (!look.law) {
        return look;
    }
    const int law_right =
        std::max({header.mark.x + header.mark.w, header.label.x + header.label.w, header.law.x + header.law.w});
    look.split = header.objective.w + 12;
    if (look.split + law_right - header.mark.x + 8 <= in_w) {
        return look;
    }
    look.rows = true;
    const int objective_h = header.objective.h;
    const int law_h = std::max(header.law.h, header.label.h);
    look.extra = std::max(0, objective_h + law_h + 3 - header_h);
    look.red_h = std::min(objective_h + 2, header_h + look.extra - law_h - 1);
    return look;
}

inline void draw_objective_alone(Canvas& canvas, const viewer_strip::Header& header) {
    const Bits& objective = header.objective;
    canvas.rect(0, 0, in_w, header_h - 2, c_bar);
    canvas.rect(0, header_h - 2, in_w, 2, c_bar_edge);
    canvas.bits(objective, (in_w - objective.w) / 2, (header_h - 2 - objective.h) / 2);
}

inline void draw_law_beside(Canvas& canvas, const viewer_strip::Header& header, int split) {
    canvas.rect(0, 0, split, header_h - 2, c_bar);
    canvas.rect(0, header_h - 2, split, 2, c_bar_edge);
    canvas.rect(split, 0, in_w - split, header_h - 2, c_paper);
    canvas.rect(split, header_h - 2, in_w - split, 2, c_rule);
    canvas.bits(header.objective, 6, (header_h - 2 - header.objective.h) / 2);
    // As the DS sets it: the label over the law, the mark beside the two.
    const int x = split + 4 - header.mark.x;
    const int y = 2 - header.label.y;
    for (const Bits* part : {&header.mark, &header.label, &header.law}) {
        canvas.bits(*part, x + part->x, y + part->y);
    }
}

inline void draw_small_mark(Canvas& canvas, int x, int y) {
    for (int row = 0; row < small_mark_size; ++row) {
        for (int column = 0; column < small_mark_size; ++column) {
            const char kind = small_mark[row][column];
            if (kind != '.') {
                canvas.put(x + column, y + row, kind == 'X' ? c_mark : c_mark_shade);
            }
        }
    }
}

inline void draw_law_below(Canvas& canvas, const viewer_strip::Header& header, const HeaderLook& look) {
    const int top = look.red_h;
    const int row_h = header_h + look.extra - top;
    canvas.rect(0, 0, in_w, top, c_bar);
    canvas.rect(0, top, in_w, row_h, c_paper);
    canvas.bits(header.objective, (in_w - header.objective.w) / 2, 1);
    const int width = small_mark_size + 4 + header.label.w + 5 + header.law.w;
    int x = std::max(1, (in_w - width) / 2);
    draw_small_mark(canvas, x, top + (row_h - small_mark_size) / 2);
    x += small_mark_size + 4;
    canvas.bits(header.label, x, top + (row_h - header.label.h) / 2);
    x += header.label.w + 5;
    canvas.bits(header.law, x, top + (row_h - header.law.h) / 2);
}

inline void draw_header(Canvas& canvas, const viewer_strip::Header& header) {
    const HeaderLook look = header_look(header);
    if (!look.law) {
        draw_objective_alone(canvas, header);
    } else if (!look.rows) {
        draw_law_beside(canvas, header, look.split);
    } else {
        draw_law_below(canvas, header, look);
    }
    canvas.rect(0, header_h + look.extra, in_w, 1, c_rim);
}

} // namespace viewer_roster
