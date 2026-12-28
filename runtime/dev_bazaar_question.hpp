#pragma once
// The windows over the Bazaar's page: its own questions, and any other message of the game.
#include <algorithm>

#include "dev_bazaar_drawing.hpp"
#include "dev_prompt_motion.hpp"
#include "dev_text_rows.hpp"

namespace viewer_bazaar {

constexpr Rect question_area{12, 104, 203, 68};

// The bare window on its way open or shut, at the size the game gives its own.
inline void draw_moving_question(Painter& painter, int size) {
    const Rect area = viewer_prompt::grown(question_area, size);
    if (area.w >= 16 && area.h >= 5) {
        painter.draw_box(area, window_edge, window_background);
    }
}

// Any other window of the game: its own size and its own picture inside our frame, about the same rows as on
// the DS. Nothing in it is read or left out, so no language and no text needs to be known.
inline Rect notice_area(Rect box) {
    constexpr int middle_x = 113;
    constexpr int middle_y = 138;
    return {std::max(12, middle_x - box.w / 2), std::clamp(middle_y - box.h / 2, 2, viewer_clan::height - 2 - box.h),
            box.w, box.h};
}

inline void draw_notice(Painter& painter, Screen lower, Notice notice) {
    const Rect whole_area = notice_area(notice.box);
    const Rect area = viewer_prompt::grown(whole_area, notice.size);
    if (area.w >= 16 && area.h >= 5) {
        painter.draw_box(area, window_edge, window_background);
    }
    if (notice.size < viewer_prompt::full) {
        return;
    }
    painter.copy(lower, {notice.box.x + 3, notice.box.y + 3, notice.box.w - 6, notice.box.h - 6}, whole_area.x + 3,
                 whole_area.y + 3,
                 [](uint32_t colour) { return colour == ds_window_background ? not_drawn : int(colour); });
    painter.hits.map(notice.box, whole_area.x, whole_area.y);
}

// Where the two answers stand in the question's window on the lower screen, with the round pointer in front of them.
struct AnswersOnScreen {
    static constexpr int count = 2;
    static constexpr int row_height = viewer_text_rows::line_height;
    static constexpr int pointer_width = 13;
    int first_y;
    int pointer_x;

    explicit AnswersOnScreen(Rect window)
        : first_y(viewer_text_rows::line_top(window, 1)), pointer_x(window.x + 6) {}

    Rect pointer(int answer) const {
        return {pointer_x, first_y + answer * row_height, pointer_width, row_height};
    }
};

// The answer with the pointer beside it. Memory is one picture ahead, so it is not always the marked one.
inline int find_answer_with_pointer(Screen lower, const AnswersOnScreen& answers, int marked_answer) {
    int found = marked_answer;
    for (int answer = 0; answer < AnswersOnScreen::count; ++answer) {
        const Rect area = answers.pointer(answer);
        for (int y = area.y; y < area.y + area.h; ++y) {
            for (int x = area.x; x < area.x + area.w; ++x) {
                if (pixel(lower, x, y) == ds_pointer) {
                    found = answer;
                }
            }
        }
    }
    return found;
}

inline int as_marked_answer(uint32_t colour) {
    if (colour == ds_text_shadow || colour == ds_marked_answer_shadow) {
        return marked_answer_shadow;
    }
    return colour == ds_text || colour == ds_marked_answer ? int(ds_marked_answer) : not_drawn;
}

inline int as_other_answer(uint32_t colour) {
    if (colour == ds_text_shadow || colour == ds_marked_answer_shadow) {
        return light_text_shadow;
    }
    return colour == ds_text || colour == ds_marked_answer ? int(light_text) : not_drawn;
}

inline void draw_question(Painter& painter, Screen lower, Rect window, int marked_answer) {
    constexpr int question_y = 112;
    constexpr int first_answer_y = 129;
    constexpr int answer_step = 18;
    constexpr int answer_x = 36;
    constexpr int row_height = AnswersOnScreen::row_height;
    painter.draw_box(question_area, window_edge, window_background);
    painter.copy(lower, {window.x + 4, viewer_text_rows::line_top(window, 0), window.w - 4, row_height}, 19,
                 question_y, as_light_text);

    // The words of an answer reach from behind the pointer to the window's frame, or to the end of our marked row.
    constexpr Rect marked_row{20, first_answer_y - 1, 185, row_height + 1};
    constexpr int frame = 5;
    const AnswersOnScreen answers(window);
    const int ds_answer_x = answers.pointer_x + AnswersOnScreen::pointer_width;
    const int answer_width =
        std::min(window.x + window.w - frame - ds_answer_x, marked_row.x + marked_row.w - answer_x);

    const int answer_with_pointer = find_answer_with_pointer(lower, answers, marked_answer);
    painter.hits.pieces.clear();
    for (int answer = 0; answer < AnswersOnScreen::count; ++answer) {
        const bool is_marked = answer == marked_answer;
        const int y = first_answer_y + answer * answer_step;
        if (is_marked) {
            viewer_clan::rounded(painter.canvas, marked_row.x, y - 1, marked_row.w, marked_row.h, 3,
                                 marked_answer_background);
        }
        // The two round marks change places until the pointer stands beside the marked answer.
        const int mark_of = is_marked ? answer_with_pointer : 1 - answer_with_pointer;
        painter.copy(lower, answers.pointer(mark_of), 23, y, as_round_mark);
        const int ds_y = answers.pointer(answer).y;
        painter.copy(lower, {ds_answer_x, ds_y, answer_width, row_height}, answer_x, y,
                     is_marked ? as_marked_answer : as_other_answer);
        painter.hits.map({answers.pointer_x, ds_y, 143, row_height}, 20, y);
    }
}

} // namespace viewer_bazaar
