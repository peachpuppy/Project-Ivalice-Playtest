#pragma once
// The windows the Unit Menu opens over its own page: Sort Units' SORT BY list and its question, Dismiss Unit's
// question and the dismissed unit's farewell. The DS closes the command list, slides or grows its window in on the
// lower screen and leaves the unit's page on the upper one. In 16:9 both screens are one page, so the page stays and
// the window is a layer on it (it used to drop the page for the bare lower screen).
#include "dev_jobs_cards.hpp"
#include "dev_prompt_motion.hpp"
#include "dev_selected_unit_state.hpp"
#include <array>

namespace viewer_selected_unit {
using viewer_clan::DrawData;
using viewer_clan::Layout;
using viewer_layout::Rect;
using viewer_shop_cards::Canvas;

// size: how far the game's window has opened (dev_prompt_motion.hpp, 4096 = settled).
struct Layer {
    enum class Kind { none, sort, question, farewell, other }; // other: any window this page does not know
    Kind kind = Kind::none;
    bool interactive = false;
    int size = 0;
    uint32_t window = 0; // the question and the farewell: the address of the game's window
    bool order = false;  // the question is Sort Units' "Change unit order?"
    int texts = 0;       // how many texts a question has: its lines, then two answers
    Rect box{};          // the question and the farewell: the game's window on its lower screen
    // SORT BY: fourteen names, eight on screen. row: also the chosen answer of a question.
    static constexpr int rows = 14;
    static constexpr int shown = 8;
    int row = 0;
    int first = 0;
    int shift = 0; // rows still to travel after a scroll step, in DS pixels (+ down)
    int rest = 170;                     // where the open list stands
    std::array<uint32_t, rows> label{}; // the game's current, encoded names, or a question's texts
};

// Main RAM of a dual-screen run (private-test 102, 2026-12-21), Unit Menu > Sort Units: a window 86x148 at
// y 40 (as wide as its longest name: 110 in Spanish) that slides from x 256 to 170 in five pictures and back out (mode
// 0x216 focused, 0x206 leaving, 0x200 at rest beyond the edge). +0x68c: 14 names, 8 shown, the chosen name, its place
// on screen; +0x69c: the names' numbers 1..14; +0x274: one line per name, as in the command list, its place on screen
// at line+0x0c. The questions are the message box of the Change Jobs question (0x66 opening, 0x76 waiting and closing):
// Dismiss Unit's at 19,16 218x72, "Change unit order?" after a sort at 79,16 98x56 (23,16 209x56 in Spanish): as wide
// as the words, in the middle of the screen, 16 rows a line. The places of their two answers differ from one run to the
// next (viewer_jobs::is_question_with_two_answers). The words of every window hang in one list from 0x021299d0 (+4 the
// next, +0x0c its row, +0x11c the text, +0x120 its window), those of a window in reading order. Read there, not from
// the picture: in the 16:9 render a letter can lose a column. The farewell: a speech bubble 64 high at 0,128, as wide
// as its words (200 in English, 236 in Spanish), that slides in from the left edge (mode 6).
inline int window_words(const viewer_shop::Ram& r, uint32_t window, std::array<uint32_t, Layer::rows>& text) {
    int n = 0;
    uint32_t line = r.u32(0x021299d0);
    for (int i = 0; line; ++i) {
        if (i >= 128 || line % 4 || !r.ok(line, 0x126)) {
            return 0;
        }
        if (r.u32(line + 0x120) == window) {
            if (n >= Layer::rows || !r.ok(r.u32(line + 0x11c), 1)) {
                return 0;
            }
            text[static_cast<size_t>(n++)] = r.u32(line + 0x11c);
        }
        line = r.u32(line + 4);
    }
    return n;
}

inline Layer read_layer(const viewer_shop::Ram& r) {
    Layer found;
    if (!roster_scene_up(r)) {
        return found;
    }
    const auto manager = r.u32(0x021299ec);
    const auto active = r.u32(0x021299f0);
    if (manager % 4 || !r.ok(manager, 4)) {
        return found;
    }
    uint32_t previous = 0;
    uint32_t node = r.u32(manager);
    for (unsigned i = 0; node; ++i) {
        if (i >= 128 || node % 4 || !r.ok(node, 8) || r.u32(node) != previous) {
            return {};
        }
        const auto mode = r.ok(node, 0x28c) ? r.u32(node + 0x270) : 0u;
        const auto place = r.u32(node + 0x10);
        const auto extent = r.u32(node + 0x14);
        if (mode && r.ok(node, 0x6b8) && (extent >> 16) == 148 && (extent & 0xffffu) >= 60 &&
            (extent & 0xffffu) <= 180 && r.u16(node + 0x68c) == 0x080e && r.u32(node + 0x69c) == 0x00020001 &&
            r.u32(node + 0x6a0) == 0x00040003) {
            Layer s;
            const int x = static_cast<int>(place & 0xffffu);
            const int slot = r.u8(node + 0x68f);
            s.kind = Layer::Kind::sort;
            s.rest = 256 - static_cast<int>(extent & 0xffffu);
            s.row = r.u8(node + 0x68e);
            s.first = s.row - slot;
            if (found.kind != Layer::Kind::none || (place >> 16) != 40 || x < s.rest || x > 256 ||
                s.row >= Layer::rows || slot >= Layer::shown || s.first < 0 || s.first + Layer::shown > Layer::rows) {
                return {Layer::Kind::other};
            }
            s.size = (256 - x) * viewer_prompt::full / (256 - s.rest);
            s.interactive = mode == 0x216 && node == active && x == s.rest;
            for (int k = 0; k < Layer::rows; ++k) {
                const auto line = r.u32(node + 0x274 + 4 * static_cast<uint32_t>(k));
                if (line % 4 || !r.ok(line, 0x126) || r.u32(line + 0x120) != node || !r.ok(r.u32(line + 0x11c), 1)) {
                    return {Layer::Kind::other};
                }
                s.label[static_cast<size_t>(k)] = r.u32(line + 0x11c);
                // The first name on screen stands at y 54; while the list scrolls its lines are still on the way.
                if (k == s.first) {
                    s.shift = static_cast<int16_t>(r.u16(line + 0x0c)) - 54;
                }
            }
            if (s.shift < -16 || s.shift > 16) {
                s.shift = 0;
            }
            found = s;
        } else if (mode && r.ok(node, 0x324) && r.u32(node + 0x274) == node && mode != 0x1066 && mode != 0x1067) {
            if (viewer_message_layer::do_pages_know_nothing()) {
                return {Layer::Kind::other};
            }
            Layer q;
            q.kind = Layer::Kind::question;
            q.box = {static_cast<int>(place & 0xffffu), static_cast<int>(place >> 16),
                     static_cast<int>(extent & 0xffffu), static_cast<int>(extent >> 16)};
            q.size = viewer_prompt::scale(r, node);
            q.window = node;
            const auto phase = r.u32(node + 0x288);
            const int off = 2 * q.box.x + q.box.w - 256;
            const bool known = (place >> 16) == 16 && off >= -2 && off <= 2 && q.box.w >= 60 &&
                               (q.box.h == 56 || q.box.h == 72 || q.box.h == 88);
            if (mode == 6 && q.box.h == 64 && q.box.w >= 100 && q.box.w <= 256 && (place >> 16) == 128 &&
                found.kind == Layer::Kind::none) {
                q.kind = Layer::Kind::farewell;
                q.box.x = static_cast<int16_t>(place & 0xffffu);
                q.interactive = q.box.x == 0;
                q.size = viewer_prompt::full;
                if (q.box.x > 0 || q.box.x < -q.box.w) {
                    return {Layer::Kind::other};
                }
                found = q;
                previous = node;
                node = r.u32(node + 4);
                continue;
            }
            if (found.kind != Layer::Kind::none || (mode != 0x66 && mode != 0x70 && mode != 0x76) ||
                !viewer_jobs::is_question_with_two_answers(r, node) || !known) {
                return {Layer::Kind::other};
            }
            q.row = r.u16(node + 0x31c);
            q.texts = window_words(r, node, q.label);
            q.interactive = mode == 0x76 && phase == 7 && node == active && q.row < 2;
            found = q;
        }
        previous = node;
        node = r.u32(node + 4);
    }
    return found;
}

// The touch targets of the page now on the lower screen, a list of widgets. None while one of the menu's windows is on
// its way; the roster (after B) and the pages the menu opens have theirs at once.
inline bool page_between_windows(const viewer_shop::Ram& r) {
    return r.u32(0x02131178) == 0;
}

// Dismiss Unit's question covers the place of the description whole. SORT BY and "Change unit order?" stand in the Unit
// Menu's own panel (dev_selected_unit_sort.hpp).
constexpr Rect ask_place(const Layer& q) {
    return {49 + (218 - q.box.w) / 2, 98, q.box.w - 1, q.box.h};
} // 217x72 in English

// The bare window on its way open or shut.
inline void moving_layer(Canvas& c, Rect settled, int size, uint32_t rim, uint32_t light, uint32_t fill) {
    const Rect r = viewer_prompt::grown(settled, size);
    if (r.w >= 8 && r.h >= 5) {
        viewer_jobs_cards::box(c, r.x, r.y, r.w, r.h, rim, light, fill);
    }
}

inline void draw_question(Canvas& c, Layout& hits, const uint32_t* lower, const Layer& q) {
    const Rect at = ask_place(q);
    viewer_jobs_cards::box(c, at.x, at.y, at.w, at.h, 0x123449, 0x75dfd7, 0x247d86);
    const Rect from{q.box.x + 2, q.box.y + 2, q.box.w - 4, q.box.h - 4};
    viewer_shop_cards::ink(lower, c, from, at.x + 2, at.y + 2, viewer_jobs_cards::dialog_ink);
    if (!q.interactive) {
        return;
    }
    const int answers = from.h - 2 * 16 - 2;
    for (int i = 0; i < 2; ++i) {
        hits.map({from.x + 4, from.y + answers + 16 * i, from.w - 8, 16}, at.x + 6, at.y + 2 + answers + 16 * i);
    }
}

// The farewell bubble where the game has it: at the picture's left edge, under the portrait, which slides in there too.
// Its rows end at its dark rim.
inline void draw_farewell(Canvas& c, Layout& hits, const uint32_t* lower, const Layer& q) {
    constexpr uint32_t rim = 0x5d341c;
    for (int y = q.box.y; y < 192; ++y) {
        const uint32_t* row = lower + y * 256;
        int end = std::min(q.box.x + q.box.w, 256) - 1;
        while (end >= 0 && (row[end] & 0xffffffu) != rim) {
            --end;
        }
        if (end >= 0) {
            std::copy_n(row, end + 1, c.data() + (y + 24) * viewer_clan::width);
        }
    }
    if (q.interactive) {
        hits.map({0, q.box.y, q.box.w, 56}, 0, q.box.y + 24);
    }
}
} // namespace viewer_selected_unit
