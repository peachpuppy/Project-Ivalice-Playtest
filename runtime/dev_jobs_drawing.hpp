#pragma once
// The Change Jobs pages: where the list and the buttons stand on our page, and what the page is drawn with (panels,
// words, meters, the two buttons). The pages of a chosen unit, of its abilities and of its equipment use these too.
#include "dev_fitting_cards.hpp"
#include "dev_game_language.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>

namespace viewer_jobs_cards {

using viewer_clan::DrawData;
using viewer_clan::Layout;
using viewer_fitting_room::Tracker;
using viewer_jobs::UnitMenuPage;
using viewer_layout::Rect;
using viewer_shop::px;
using viewer_shop_cards::Canvas;

constexpr int width = viewer_clan::width;
constexpr int height = viewer_clan::height;
// Keep the buttons beside the portrait and the list to the right of the selection crystal.
constexpr Rect help_button{130, 195, 76, 16};
constexpr Rect back_button{214, 195, 49, 16};
// The game's word for Back is wider in French and Spanish: the button grows to the left.
constexpr int back_wider = 3;

constexpr Rect back_place(dev_game_language::Language language) {
    return language == dev_game_language::Language::english
               ? back_button
               : Rect{back_button.x - back_wider, back_button.y, back_button.w + back_wider, back_button.h};
}

constexpr Rect jobs_list{138, 25, 123, 103};
constexpr Rect list_area{jobs_list.x, jobs_list.y, jobs_list.w + 1, jobs_list.h + 2}; // Include the shadow.
constexpr int list_pixels_count = list_area.w * list_area.h;
constexpr int list_row_width = 109;
constexpr int first_job_row = jobs_list.y + 20;
constexpr int job_step = 15;
constexpr int bar_column = jobs_list.x + jobs_list.w - 7; // the middle of the scroll bar
constexpr int help_top = 134;                             // of the box with the Help

inline void box(Canvas& canvas, int x, int y, int w, int h, uint32_t rim, uint32_t light, uint32_t fill) {
    viewer_clan::rounded(canvas, x + 1, y + 2, w, h, 3, 0x0c1826);
    viewer_clan::rounded(canvas, x, y, w, h, 3, rim);
    viewer_clan::rounded(canvas, x + 1, y + 1, w - 2, h - 2, 2, light);
    viewer_clan::rounded(canvas, x + 2, y + 2, w - 4, h - 4, 2, fill);
}

inline void text(Canvas& canvas, const DrawData& data, int x, int y, const std::string& words,
                 uint32_t colour = 0xcfe7df, uint32_t outline = 0x182038) {
    viewer_clan::label(canvas, data, x, y, words, outline, outline, colour);
}

// The words end left of column x.
inline void right(Canvas& canvas, const DrawData& data, int x, int y, const std::string& words, uint32_t colour) {
    text(canvas, data, x - viewer_shop_cards::advance(data, words), y, words, colour);
}

inline void meter(Canvas& canvas, int x, int y, int w, int value, int capacity, uint32_t colour) {
    viewer_clan::rounded(canvas, x, y, w, 5, 2, 0x142434);
    viewer_clan::band(canvas, x + 1, y + 1, w - 2, 3, 0x1c455d);
    if (capacity > 0 && value > 0) {
        viewer_clan::band(canvas, x + 1, y + 1, std::clamp((value * (w - 2) + capacity - 1) / capacity, 1, w - 2), 3,
                          colour);
    }
}

// The eight stats' words in the page's order, in the game's language.
using StatWords = std::array<const char*, 8>;
using viewer_shop_cards::stat_word;

inline StatWords stat_words(const DrawData& data) {
    StatWords words{};
    for (size_t i = 0; i < words.size(); ++i) {
        words[i] = stat_word(data, viewer_fitting_room::page_stats[i]);
    }
    return words;
}

// Its round mark is the game's own, taken from the lower screen.
inline void help_pill(Canvas& canvas, const DrawData& data, const uint32_t* lower, bool is_open) {
    viewer_shop_cards::button_body(canvas, help_button.x, help_button.y, help_button.w);
    const char* label = data.word(is_open ? viewer_words::close_help : viewer_words::help);
    const int group_width = 16 + viewer_shop_cards::advance(data, label);
    int x = help_button.x + (help_button.w - group_width) / 2;
    viewer_shop_cards::ink(lower, canvas, {167, 177, 12, 13}, x, help_button.y + 1, [](uint32_t colour) {
        return colour == 0 || colour == 0x6d6d5d || colour == 0xaeae96 || colour == 0xffffef;
    });
    viewer_clan::label(canvas, data, x + 16, help_button.y, label, 0xe7a634, 0xcf8e3c, 0x382818);
}

inline void back_pill(Canvas& canvas, const DrawData& data, Rect place = back_button) {
    viewer_shop_cards::button_body(canvas, place.x, place.y, place.w);
    viewer_clan::draw_badge(canvas, data, place.x + 5, place.y + 2, "B");
    viewer_clan::label(canvas, data, place.x + 20, place.y, data.word(viewer_words::back), 0xe7a634, 0xcf8e3c,
                       0x382818);
}

} // namespace viewer_jobs_cards
