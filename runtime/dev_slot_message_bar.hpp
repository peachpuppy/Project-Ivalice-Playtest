#pragma once
// The text bar under the two save slots while a message or question of the game opens or closes. On the DS its window
// grows out of its middle over a few pictures and shrinks back; the words come when it is whole. Our bar takes the
// place of that window, so it grows and shrinks in the same steps. Both windows call draw() once for each picture,
// after the page of that picture has been chosen. The finished bar with its words is drawn by dev_system_slots.hpp.
#include "dev_message_windows.hpp"
#include "dev_system_slots.hpp"
#include "dev_system_transition.hpp"

namespace viewer_slot_message_bar {
using viewer_clan::Rect;
using viewer_message_windows::MessageWindow;
using viewer_system_slots::Canvas;

// Places on our page, the same as in viewer_system_slots::compose().
constexpr Rect low_bar{15, 141, 354, 30};
constexpr Rect lit_low_bar{16, 142, 352, 28};
constexpr int tall_bar_top = 137;
constexpr int tall_question_height = 54;
constexpr int tall_bar_radius = 4;
constexpr Rect back_button{331, 174, 39, 20};

constexpr uint32_t load_bar_colour = 0x48695e;
constexpr uint32_t save_bar_colour = 0x884931;
constexpr uint32_t back_button_outline = 0x652c0c;

// The height of the game's window tells how many lines it has: 24 is one line, each further line adds 16.
constexpr int one_line_window = 24;
constexpr int four_line_window = 72;
// A question of two lines goes on one line of our bar if it is short enough. In all three languages those that fit
// have windows up to 148 wide, those that do not start at 209.
constexpr int widest_window_for_one_line = 180;

inline bool needs_tall_bar(const MessageWindow& window) {
    if (!window.has_answers) {
        return window.box.h > one_line_window;
    }
    const bool is_long_question = window.box.w > widest_window_for_one_line;
    return window.box.h > four_line_window || (window.box.h == four_line_window && is_long_question);
}

inline Rect finished_bar(const MessageWindow& window) {
    if (!needs_tall_bar(window)) {
        return low_bar;
    }
    const int message_height = window.box.h - 2;
    return {low_bar.x, tall_bar_top, low_bar.w, window.has_answers ? tall_question_height : message_height};
}

// On a bright page the low bar is always there and only its height changes.
inline Rect growing_bar(const MessageWindow& window) {
    const Rect finished = finished_bar(window);
    const int top = low_bar.y + (finished.y - low_bar.y) * window.size / viewer_prompt::full;
    const int bottom_when_low = low_bar.y + low_bar.h;
    const int bottom_when_finished = finished.y + finished.h;
    const int bottom = bottom_when_low + (bottom_when_finished - bottom_when_low) * window.size / viewer_prompt::full;
    return {low_bar.x, top, low_bar.w, bottom - top};
}

// On a darkened page only the message is bright, so it comes out of the middle like the game's window.
inline Rect growing_lit_bar(const MessageWindow& window) {
    const Rect finished = needs_tall_bar(window) ? finished_bar(window) : lit_low_bar;
    return viewer_prompt::grown(finished, window.size);
}

inline bool has_back_button(const Canvas& canvas, bool is_dark_page) {
    const uint32_t outline = is_dark_page ? viewer_system_slots::dim(back_button_outline) : back_button_outline;
    const int middle = back_button.x + back_button.w / 2;
    return canvas[static_cast<size_t>(back_button.y) * viewer_clan::width + middle] == outline;
}

// The B button lies on top of the bar.
inline void draw_under_back_button(Canvas& canvas, const Rect& bar, uint32_t colour, bool is_dark_page) {
    const Canvas page = canvas;
    const int radius = std::min(tall_bar_radius, bar.h / 2);
    viewer_clan::rounded(canvas, bar.x, bar.y, bar.w, bar.h, radius, colour);
    if (!has_back_button(page, is_dark_page)) {
        return;
    }
    for (int row = 0; row < back_button.h; ++row) {
        const int inset = viewer_system_slots::back_button_inset[row];
        const auto start = static_cast<ptrdiff_t>(back_button.y + row) * viewer_clan::width + back_button.x + inset;
        std::copy_n(page.begin() + start, back_button.w - 2 * inset, canvas.begin() + start);
    }
}

// The game's window is open on this picture, but has no words that dev_system_slots.hpp could draw.
inline bool is_without_words(const viewer_system_slots::State& slots, viewer_system_transition::Page page) {
    const bool is_message = page == viewer_system_transition::Page::slots &&
                            slots.stage == viewer_system_slots::Stage::message;
    return is_message && slots.dialog.w == 0 && slots.memory.now.window.is_open();
}

inline void draw(const viewer_system_slots::State& slots, viewer_system_transition::Page page, Canvas& canvas) {
    if (canvas.empty() || !is_without_words(slots, page)) {
        return;
    }
    const MessageWindow& window = slots.memory.now.window;
    const uint32_t colour = slots.page == viewer_system_slots::Page::load ? load_bar_colour : save_bar_colour;
    if (slots.dimmed) {
        draw_under_back_button(canvas, growing_lit_bar(window), colour, true);
    } else if (needs_tall_bar(window)) {
        draw_under_back_button(canvas, growing_bar(window), colour, false);
    }
}

} // namespace viewer_slot_message_bar
