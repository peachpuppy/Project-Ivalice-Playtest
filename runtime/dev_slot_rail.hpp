#pragma once
// The rail below the two slot cards: the line of instructions, the game's messages and its questions.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

#include "dev_picture_limits.hpp"
#include "dev_slot_page_ink.hpp"
#include "dev_slot_page_state.hpp"
#include "dev_window_clan.hpp"

namespace viewer_system_slots {

// The rows of a question's box: its lines and the two answers, 16 rows each.
constexpr int text_row_step = 16;
constexpr int text_rows = 14;
constexpr int answer_text_x = 15; // from the box's left side; the game's cursor stands before it

// The question on our page: its text begins here and ends before the B button.
constexpr int question_x = 22;

// A question that does not fit on one line with its answers: its lines (0..2) and the two answers (3, 4).
struct TallQuestion {
    int lines = 0;
    std::array<Span, 5> span{};

    const Span& answer(int n) const { return span[static_cast<size_t>(3 + n)]; }
};

inline TallQuestion find_tall_question(const uint32_t* lower, const Rect& box) {
    TallQuestion tall;
    const int lines = box.h == 84 ? 3 : box.h == 68 ? 2 : 0;
    if (!lines) {
        return tall; // one line and two answers always fit
    }
    for (int part = 0; part < lines + 2; ++part) {
        const bool is_answer = part >= lines;
        const int left = is_answer ? answer_text_x : 3;
        tall.span[static_cast<size_t>(is_answer ? 3 + part - lines : part)] =
            find_ink(lower, {box.x + left, box.y + 3 + text_row_step * part, box.w - 3 - left, text_rows}, modal_ink);
    }
    // The one-line rail holds 228 columns of question, then an answer of up to 110 columns and one of 46.
    const int end = question_x + tall.span[0].w + 4 + tall.span[1].w;
    const int first_answer_end = std::max(150, end + 4) + 5 + 18 + tall.answer(0).w;
    if (lines == 3 || end > 250 || first_answer_end > 285 || tall.answer(1).w > 46) {
        tall.lines = lines;
    }
    return tall;
}

// Save is brown, Load is green.
struct PageColours {
    uint32_t heading;
    uint32_t heading_line;
    uint32_t rail_edge;
    uint32_t rail;
    uint32_t divider;
};

inline PageColours colours_of(Page page) {
    constexpr PageColours save{0x813e2c, 0xb77b48, 0xb77955, 0x884931, 0xb77b48};
    constexpr PageColours load{0x385852, 0x73917c, 0x92a792, 0x48695e, 0x80978c};
    return page == Page::load ? load : save;
}

// The rail for messages and questions; the tall one begins higher and has more rows.
constexpr int rail_x = 15;
constexpr int rail_width = 354;
constexpr int tall_rail_y = 137;

inline void draw_rail(Canvas& canvas, const PageColours& colours) {
    viewer_clan::rounded(canvas, rail_x + 1, 142, rail_width - 2, 28, 3, colours.rail);
}

// The game's message in the rail. The box spans the centre: one DS column wider than in the old picture. width+1 keeps
// its left part where it was (runtime/dev_wide_clip.hpp).
inline void draw_message(const State& state, const PageColours& colours, const uint32_t* lower, const uint32_t* wide,
                         int stride, Canvas& canvas, Layout& hits) {
    const Rect& box = state.dialog;
    if (state.wide_message && wide && stride > 256) {
        // Rasterise the game's two or three lines uncut into a taller message rail.
        viewer_clan::rounded(canvas, rail_x, tall_rail_y, rail_width, box.h + 2, 4, colours.rail);
        for (int row = 2; row < box.h - 1; ++row) {
            for (int column = 3; column < box.w - 2; ++column) {
                const auto colour = wide[(box.y + row) * stride + box.x + column] & 0xffffffu;
                if (colour != modal_ground) {
                    picture_limits::set_page_pixel(canvas, (viewer_clan::width + 1 - box.w) / 2 + column,
                                                   tall_rail_y + row, colour);
                }
            }
        }
    } else if (box.w) {
        const Rect text{box.x + 3, box.y + 2, box.w - 6, box.h - 4};
        const int x = (viewer_clan::width + 1 - box.w + 6) / 2;
        copy_ink(lower, canvas, text, x, 148, modal_ink);
        hits.map(text, x, 148);
    }
}

// "Which slot do you want to save to?" and so on, from the strip at the top of the DS page: only the text, in the
// player's language.
inline void draw_instructions(const uint32_t* page, Canvas& canvas) {
    const auto line_ink = [](uint32_t colour) { return colour != 0x964534; };
    const int top = 9 + std::max(0, strip_drop(page));
    const Span line = find_ink(page, {15, top, 226, 12}, line_ink);
    if (line.w) {
        copy_ink(page, canvas, {line.x, top, line.w, 12}, 23, 151, line_ink);
    }
}

// Touching the text goes to the same row of the game's box, in pieces of at most 40 columns.
inline void map_answer_touches(Layout& hits, const Rect& box, int native_y, int x, int y, int width) {
    constexpr int piece_width = 40;
    for (int done = 0; done < width; done += piece_width) {
        hits.map({box.x + 5, native_y, std::min(piece_width, width - done), text_rows}, x + done, y);
    }
}

// Too long for one line ("If you return to the title screen without saving, ..."): the tall rail of "Saving
// data", the question as the game breaks it, both answers side by side below.
inline void draw_tall_question(const uint32_t* lower, const Rect& box, const TallQuestion& tall,
                               const PageColours& colours, Canvas& canvas, Layout& hits) {
    viewer_clan::rounded(canvas, rail_x, tall_rail_y, rail_width, 54, 4, colours.rail);
    int x = question_x;
    int row = 0;
    for (int n = 0; n < tall.lines; ++n) {
        const Span& line = tall.span[static_cast<size_t>(n)];
        // A third line goes behind the second one (Spanish).
        if (n > 1 && x + 4 + line.w <= 362) {
            x += 4;
        } else if (n) {
            x = question_x;
            ++row;
        }
        copy_ink(lower, canvas, {line.x, box.y + 3 + text_row_step * n, line.w, text_rows}, x,
                 140 + text_row_step * row, modal_ink);
        x += line.w;
    }
    viewer_clan::band(canvas, rail_x + 2, 170, rail_width - 4, 1, colours.divider);

    constexpr int answers_y = 172;
    constexpr int cursor_width = 14;
    constexpr int right = 329; // the B button stands from here on
    const int gap = std::clamp(right - question_x - 2 * cursor_width - tall.answer(0).w - tall.answer(1).w, 4, 28);
    int left = question_x;
    for (int n = 0; n < 2; ++n) {
        const Span& answer = tall.answer(n);
        const int native_y = box.y + 3 + text_row_step * (tall.lines + n);
        copy_ink(lower, canvas, {box.x + 3, native_y, 12, text_rows}, left, answers_y, modal_ink);
        copy_ink(lower, canvas, {answer.x, native_y, answer.w, text_rows}, left + cursor_width, answers_y, modal_ink);
        map_answer_touches(hits, box, native_y, left, answers_y, cursor_width + answer.w);
        left += cursor_width + answer.w + gap;
    }
}

// On the DS the lines of a question that needs only our normal rail begin in this row, its answers follow.
constexpr int native_question_y = 69;
constexpr int question_y = 149; // on our page

// The question on one line, also when the game broke it in two. Returns where it ends.
inline int draw_question_line(const uint32_t* lower, const Rect& box, int lines, Canvas& canvas) {
    int end = question_x;
    for (int line = 0; line < lines; ++line) {
        const int native_y = native_question_y + text_row_step * line;
        const Span found = find_ink(lower, {box.x + 3, native_y, box.w - 6, text_rows}, modal_ink);
        if (!found.w) {
            continue;
        }
        const int first = line ? found.x : box.x + 3;
        const int x = line ? end + 4 : question_x;
        const int width = std::min(found.x + found.w - first, 250 - x);
        if (width <= 0) {
            continue;
        }
        copy_ink(lower, canvas, {first, native_y, width, text_rows}, x, question_y, modal_ink);
        end = x + width;
    }
    return end;
}

// Save uses the live answer glyphs, including the orange ink that follows the game's cursor. Load keeps its neutral
// labels.
inline void draw_answer(const uint32_t* lower, const Rect& from, bool is_load, Canvas& canvas, int x, int y) {
    for (int row = 0; row < from.h; ++row) {
        for (int column = 0; column < from.w; ++column) {
            auto colour = pixel(lower, from.x + column, from.y + row);
            if (colour == modal_ground) {
                continue;
            }
            if (is_load && colour == 0xff4d0c) {
                colour = 0x3c1c1c;
            }
            if (is_load && colour == 0xffcf6d) {
                colour = 0xdfd7cf;
            }
            picture_limits::set_page_pixel(canvas, x + column, y + row, colour);
        }
    }
}

// Question, divider and both answers on one line. The divider and the first answer move right only for a question that
// needs the room (the French ones).
inline void draw_question(const State& state, const PageColours& colours, const uint32_t* lower, Canvas& canvas,
                          Layout& hits) {
    const Rect& box = state.dialog;
    const int lines = box.h == 68 ? 2 : 1;
    const int divider_x = std::max(150, draw_question_line(lower, box, lines, canvas) + 4);
    viewer_clan::band(canvas, divider_x, 145, 1, 21, colours.divider);
    // Both choices are vertical in the original dialog.
    for (int n = 0; n < 2; ++n) {
        const bool is_second = n == 1;
        const int left = is_second ? 289 : divider_x + 5;
        const int max_width = is_second ? 46 : std::min(110, 266 - left);
        const int native_y = native_question_y - 1 + text_row_step * (lines + n);
        copy_ink(lower, canvas, {box.x + 3, native_y, 12, text_rows}, left + 4, question_y, modal_ink);
        draw_answer(lower, {box.x + answer_text_x, native_y, std::min(max_width, box.w - 18), text_rows},
                    state.page == Page::load, canvas, left + 18, question_y);
        map_answer_touches(hits, box, native_y, left, question_y, is_second ? 63 : 277 - left);
    }
}

} // namespace viewer_system_slots
