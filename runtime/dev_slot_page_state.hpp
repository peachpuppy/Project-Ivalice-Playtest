#pragma once
// What our Save or Load page shows in this picture: the page as the game's memory has it (dev_slot_pages.hpp), and the
// DS picture its parts are copied from.
//
// Lower-screen columns are DS columns of the corrected 16:9 picture (runtime/dev_wide_clip.hpp,
// tools/prepare_dev_soft3d_source.py); the 3D-drawn slot cards right of the centre arrive one column
// further right than in the old picture (clock and time 163 -> 164, Quests number 208 -> 209,
// name strip end 173 -> 174; measured on the window frames w-n2-save1/save2). Boxes that span the
// centre (the name strip, the dialogs) are one column wider, DS-exact.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "dev_input.h"
#include "dev_picture_limits.hpp"
#include "dev_prompt_motion.hpp"
#include "dev_slot_pages.hpp"
#include "dev_window_clan.hpp"

namespace viewer_system_slots {

using viewer_clan::DrawData;
using viewer_clan::Layout;
using viewer_clan::Rect;
using Canvas = std::vector<uint32_t>;
enum class Page { none, save, load };
enum class Stage { pick, confirm, message };

struct State {
    Page page = Page::none;
    Stage stage = Stage::pick;
    int selected = -1;
    bool visible = false;
    bool wide_message = false;
    // The game darkened the whole page behind a message ("Select a slot to save Game Complete data.").
    bool dimmed = false;
    bool empty[2]{};
    Rect dialog{};
    Canvas cards;   // Unobscured rows of the current page, for modal dialogs.
    Canvas corner;  // The right 256 columns of the wide picture with the B button, from the last page without a box.
    int light = 16; // 1..15: `cards` was rebuilt from a page that is fading in or out at this light.
    // The question still stands, but its pointer is gone: an answer was chosen. The picture before stays.
    bool answer_was_chosen = false;
    viewer_slot_pages::SeenPage memory; // the game's page, as on the screens of this picture
};

inline uint32_t pixel(const uint32_t* src, int x, int y) {
    return picture_limits::ds_pixel(src, x, y);
}

inline bool active(const State& state) {
    return state.visible;
}

// The instruction strip at the top stands two rows lower in Spanish and three in French: how many here (its dark
// lower edge, in the colour `edge`), or -1 without a strip.
inline int strip_drop(const uint32_t* lower, uint32_t edge = 0x141414) {
    for (int drop : {0, 2, 3}) {
        if (pixel(lower, 9, 23 + drop) == edge) {
            return drop;
        }
    }
    return -1;
}

// The page behind a message, where the game darkens it.
inline uint32_t dim(uint32_t color) {
    return viewer_prompt::darkened(color);
}

constexpr uint32_t modal_ground = 0x963c2c;

// The inside of the game's box, without its border.
inline Rect inside_of(const Rect& box) {
    return {box.x + 2, box.y + 2, box.w - 4, box.h - 4};
}

inline Page page_of(viewer_slot_pages::Kind kind) {
    switch (kind) {
    case viewer_slot_pages::Kind::save:
        return Page::save;
    case viewer_slot_pages::Kind::load:
        return Page::load;
    default:
        return Page::none;
    }
}

// Forget the page, but not what memory said for the picture to come.
inline void leave_page(State& state) {
    const auto memory = state.memory;
    state = {};
    state.memory = memory;
}

inline void keep_whole_page(State& state, const uint32_t* lower, const uint32_t* wide, int stride) {
    state.cards.assign(lower, lower + 256 * 192);
    state.corner.clear();
    if (!wide || stride < 256) {
        return;
    }
    state.corner.assign(256 * 192, 0);
    for (int y = 168; y < 192; ++y) {
        std::copy_n(wide + y * stride + stride - 256, 256, state.corner.data() + y * 256);
    }
}

// Behind an open box: takes over what lies beside it, e.g. the newer time after a successful save. A slot that was
// empty until now has other parts everywhere, so its card stays as it was until the box covers none of it.
inline void keep_page_beside(State& state, const uint32_t* lower, const Rect& box) {
    constexpr int first_card = 33;
    constexpr int card_rows = 70; // the rows of a card with the gap above it, in every language
    const int box_end = box.y + box.h;
    bool is_kept[2]{};
    for (int slot = 0; slot < 2; ++slot) {
        const bool is_empty = !state.memory.now.has_game[static_cast<size_t>(slot)];
        const int top = first_card + card_rows * slot;
        is_kept[slot] = is_empty != state.empty[slot] && box.y < top + card_rows && box_end > top;
        if (!is_kept[slot]) {
            state.empty[slot] = is_empty;
        }
    }
    for (int y = 0; y < 192; ++y) {
        const int slot = (y - first_card) / card_rows;
        if (y >= first_card && slot < 2 && is_kept[slot]) {
            continue;
        }
        auto* kept = state.cards.data() + y * 256;
        const auto* live = lower + y * 256;
        if (y < box.y || y >= box_end) {
            std::copy_n(live, 256, kept);
            continue;
        }
        std::copy_n(live, box.x, kept);
        std::copy(live + box.x + box.w, live + 256, kept + box.x + box.w);
    }
}

// The rail for messages ends where our page ends. The game's messages of up to four lines fit (68 rows).
inline bool fits_into_rail(const viewer_message_windows::MessageWindow& window) {
    constexpr int rail_top = 137;
    constexpr int frame = 2;
    return window.has_answers || rail_top + inside_of(window.box).h + frame <= viewer_clan::height;
}

// Which part of our page the game's message or question fills in this picture. `margin`: how much further right the DS
// picture's columns stand in the 16:9 picture; 0 without one.
inline void show_window(State& state, const viewer_message_windows::MessageWindow& window, int margin) {
    const Rect inside = inside_of(window.box);
    state.stage = Stage::message;
    state.dimmed = window.darkens_page;
    state.dialog = {};
    if (window.takes_an_answer() ||
        (window.has_answers && window.is_whole() && window.phase == viewer_message_windows::phase_question_closing)) {
        state.stage = Stage::confirm;
        state.dialog = inside;
        state.answer_was_chosen = !window.takes_an_answer();
    } else if (!window.has_answers && window.shows_words()) {
        constexpr int one_line = 20;
        state.dialog = inside;
        state.wide_message = margin > 0 && inside.h > one_line;
        if (state.wide_message) {
            state.dialog.x += margin; // it is copied from the 16:9 picture
        }
    }
    // Otherwise the box is on its way, or stands without its words: the bar is empty.
}

inline void update(State& state, const uint32_t* lower, const uint32_t* wide = nullptr, int stride = 0,
                   viewer_shop::Ram ram = {}) {
    state.memory.step(viewer_slot_pages::read_page(ram));
    const auto& page = state.memory.now;
    const Page kind = page_of(page.kind);
    if (!lower || kind == Page::none || kind != state.page) {
        leave_page(state);
    }
    if (!lower || kind == Page::none) {
        return;
    }
    state.page = kind;
    state.selected = page.chosen;
    state.visible = false;
    state.wide_message = false;
    state.dimmed = false;
    state.answer_was_chosen = false;
    if (!page.is_fully_lit()) {
        return; // dev_system_transition.hpp draws the page while it fades
    }
    if (!page.window.is_open()) {
        keep_whole_page(state, lower, wide, stride);
        for (int slot = 0; slot < 2; ++slot) {
            state.empty[slot] = !page.has_game[static_cast<size_t>(slot)];
        }
        state.stage = Stage::pick;
        state.dialog = {};
        state.visible = true;
        return;
    }
    if (state.cards.empty()) {
        return; // what lies under the box was never seen: the game's own picture stays
    }
    if (!fits_into_rail(page.window)) {
        return;
    }
    if (!page.window.darkens_page) {
        keep_page_beside(state, lower, page.window.box); // a dark page is not taken over
    }
    show_window(state, page.window, wide ? (stride - 256) / 2 : 0);
    state.visible = true;
}

inline uint32_t directions(const State& state, uint32_t held) {
    if (!active(state) || state.stage == Stage::message) {
        return held;
    }
    uint32_t buttons = held & ~(DEV_BUTTON_LEFT | DEV_BUTTON_RIGHT);
    if (held & DEV_BUTTON_LEFT) {
        buttons |= DEV_BUTTON_UP;
    }
    if (held & DEV_BUTTON_RIGHT) {
        buttons |= DEV_BUTTON_DOWN;
    }
    return buttons;
}

} // namespace viewer_system_slots
