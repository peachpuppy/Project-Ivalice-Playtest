#pragma once
// v0.4.7 (owner, Dec 22: "Layout B"): Sort Units in the Unit Menu's own panel. The DS slides its command list out, SORT
// BY in, and asks "Change unit order?" in a third window; here the words of one panel change in the same pictures. The
// panel is taller meanwhile and the row of units makes room for it (dev_scene_room.hpp), so all of them stay in sight.
#include "dev_scene_room.hpp"
#include "dev_selected_unit_cards.hpp"

namespace viewer_selected_unit {
constexpr int sort_pitch = 12;
constexpr int sort_heading = 18;
constexpr int sort_grown = sort_heading + 4 * sort_pitch + 2 - menu_box.h; // with four rows
static_assert(sort_grown == scene_room::first_rows);

// All fourteen names in columns, filled downwards like the Unit Menu's commands: four rows, or five where a language's
// names are wider. Up and Down run through a column and on to the next, as the game's one list does.
struct SortGrid {
    int rows = 0; // 0: the names do not fit
    std::array<int, 4> x{};
    std::array<int, 4> w{};

    int grown() const { return rows ? sort_heading + rows * sort_pitch + 2 - menu_box.h : 0; }
};

inline SortGrid sort_grid(const DrawData& d, const std::array<std::string, Layer::rows>& names) {
    for (const int rows : {4, 5}) {
        SortGrid g;
        g.rows = rows;
        const int columns = (Layer::rows + rows - 1) / rows;
        int used = 0;
        for (int k = 0; k < Layer::rows; ++k) {
            if (names[static_cast<size_t>(k)].empty()) {
                return {};
            }
            auto& w = g.w[static_cast<size_t>(k / rows)];
            w = std::max(w, viewer_shop_cards::advance(d, names[static_cast<size_t>(k)]) + 14);
        }
        for (const int w : g.w) {
            used += w;
        }
        const int spare = menu_box.w - 8 - used;
        if (spare < 0) {
            continue;
        }
        int x = menu_box.x + 4;
        for (int k = 0; k < columns; ++k) {
            g.w[static_cast<size_t>(k)] += spare / columns;
            g.x[static_cast<size_t>(k)] = x;
            x += g.w[static_cast<size_t>(k)];
        }
        return g;
    }
    return {};
}

inline void sort_mark(Canvas& c, int x, int y, int w, bool chosen) {
    if (!chosen) {
        viewer_clan::rounded(c, x + 3, y + 4, 5, 5, 1, 0x103e52);
        return;
    }
    viewer_clan::rounded(c, x, y, w, sort_pitch, 3, 0x34dfbc);
    viewer_clan::rounded(c, x + 2, y + 2, 8, 8, 4, 0xff940e);
    viewer_clan::band(c, x + 5, y + 3, 2, 1, 0xffe8a3);
}

inline void draw_sort(Canvas& c, const DrawData& d, const Layer& s, const std::array<std::string, Layer::rows>& names,
                      const SortGrid& g) {
    text(c, d, menu_box.x + 9, menu_box.y + 4, d.word(viewer_words::sort_by), 0x92f1dd, 0x123b52);
    for (int k = 0; k < Layer::rows; ++k) {
        const size_t column = static_cast<size_t>(k / g.rows);
        const int x = g.x[column];
        const int y = menu_box.y + sort_heading + sort_pitch * (k % g.rows);
        sort_mark(c, x, y, g.w[column], k == s.row);
        text(c, d, x + 12, y - 2, names[static_cast<size_t>(k)], k == s.row ? 0xffe882 : 0xf2e8d7,
             k == s.row ? 0x5d491b : 0x133047);
    }
}

// The game takes a tap only on the eight names its own window shows (rows 16 high from y 56).
inline void map_sort(Layout& hits, const Layer& s, const SortGrid& g) {
    if (!s.interactive || s.shift) {
        return;
    }
    for (int i = 0; i < Layer::shown; ++i) {
        const int k = s.first + i;
        const size_t column = static_cast<size_t>(k / g.rows);
        const int x = g.x[column];
        const int y = menu_box.y + sort_heading + sort_pitch * (k % g.rows);
        for (int off = 0; off < g.w[column]; off += 64) {
            hits.map({s.rest + 8, 58 + 16 * i, std::min(64, g.w[column] - off), sort_pitch}, x + off, y);
        }
    }
}

// "Change unit order?" and its two answers (words: the game's own texts), as SORT BY's names are drawn. The question
// stands in the panel's heading; one too wide for the room left of the buttons, or of two lines, in the rows below it.
struct OrderPlace {
    bool ok = false;
    bool heading = false;
    int lines = 0;
    int w = 0;
};

inline OrderPlace order_place(const DrawData& d, const Layer& q, const std::array<std::string, Layer::rows>& words,
                              int full) {
    OrderPlace p;
    p.lines = q.texts - 2;
    p.w = 74;
    if (p.lines < 1) {
        return p;
    }
    int widest = 0;
    for (int k = 0; k < p.lines; ++k) {
        widest = std::max(widest, viewer_shop_cards::advance(d, words[static_cast<size_t>(k)]));
    }
    for (int k = 0; k < 2; ++k) {
        p.w = std::max(p.w, viewer_shop_cards::advance(d, words[static_cast<size_t>(p.lines + k)]) + 16);
    }
    // Keep the same text budget that fit beside the original button legends.
    constexpr int heading_room = 142;
    p.heading = p.lines == 1 && widest <= heading_room;
    const int rows = (menu_box.h + full - sort_heading - 2) / sort_pitch;
    p.ok = (p.heading || (widest <= menu_box.w - 18 && p.lines + 2 <= rows)) && p.w <= menu_box.w - 8;
    return p;
}

inline int order_row(const OrderPlace& p, int answer) {
    return menu_box.y + sort_heading + sort_pitch * ((p.heading ? 0 : p.lines) + answer);
}

inline void draw_order(Canvas& c, const DrawData& d, const Layer& q, const std::array<std::string, Layer::rows>& words,
                       const OrderPlace& p) {
    for (int k = 0; k < p.lines; ++k) {
        text(c, d, menu_box.x + 9, p.heading ? menu_box.y + 4 : menu_box.y + sort_heading - 2 + sort_pitch * k,
             words[static_cast<size_t>(k)], 0x92f1dd, 0x123b52);
    }
    for (int i = 0; i < 2; ++i) {
        const int x = menu_box.x + 4;
        const int y = order_row(p, i);
        sort_mark(c, x, y, p.w, i == q.row);
        text(c, d, x + 12, y - 2, words[static_cast<size_t>(p.lines + i)], i == q.row ? 0xffe882 : 0xf2e8d7,
             i == q.row ? 0x5d491b : 0x133047);
    }
}

inline void map_order(Layout& hits, const Layer& q, const OrderPlace& p) {
    if (!q.interactive) {
        return;
    }
    const int step = std::max(8, q.box.w - 28); // no wider than an answer's own place in the game's box
    for (int i = 0; i < 2; ++i) {
        for (int off = 0; off < p.w; off += step) {
            hits.map({q.box.x + 8, q.box.y + 4 + 16 * (p.lines + i), std::min(step, p.w - off), sort_pitch},
                     menu_box.x + 4 + off, order_row(p, i));
        }
    }
}
} // namespace viewer_selected_unit
