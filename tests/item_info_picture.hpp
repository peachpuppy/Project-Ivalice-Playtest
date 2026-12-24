#pragma once
// Authored pictures of two DS screens for the tests of Item Info beside the jobs table: Item Info below and the jobs
// table above. Places and colours are the game's, the words are bars.
#include "dev_item_ability_panel.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace item_info_picture {

using Canvas = std::vector<uint32_t>;
using viewer_clan::Rect;
namespace ds = viewer_item_ability_panel::ds;

constexpr uint32_t letter = 0xcfe7df;      // of a name in the Item List
constexpr uint32_t shop_letter = 0xdfd7cf; // of a name in the shop
constexpr uint32_t job_plate = 0x2434d7;
constexpr uint32_t job_letter = 0xdfcf75;
constexpr uint32_t meter_ground = 0x142434;
constexpr uint32_t cursor = 0xff8600;
constexpr uint32_t marked_job_brown = 0xae593a; // behind a marked job on our page

inline void paint_area(Canvas& screen, Rect area, uint32_t colour) {
    for (int y = area.y; y < area.y + area.h; ++y) {
        std::fill_n(screen.begin() + y * 256 + area.x, area.w, colour);
    }
}

struct AbilityPicture {
    std::vector<int> word_widths;
    int job_width = 40;
};

// The lower screen with Item Info open.
inline Canvas item_info(const std::vector<AbilityPicture>& abilities, int marked, uint32_t name_colour = letter) {
    Canvas screen(256 * 192, 0xa29a6d);
    paint_area(screen, {103, 23, 1, 153}, 0x0c0c24);
    paint_area(screen, {104, 23, 152, 152}, 0x34beff);
    paint_area(screen, {105, 25, 151, 149}, 0x3c6dd7);
    paint_area(screen, {113, 53, 143, 118}, 0x2496a6);
    for (int i = 0; i < static_cast<int>(abilities.size()); ++i) {
        const AbilityPicture& ability = abilities[static_cast<size_t>(i)];
        const int y = ds::first_row_y + ds::row_step * i;
        if (i == marked) {
            paint_area(screen, {122, y, 130, 33}, 0x2cefb6);
            paint_area(screen, {116, y + 5, 4, 4}, cursor);
        }
        int x = 125;
        for (const int width : ability.word_widths) {
            paint_area(screen, {x, y + 2, width, 10}, name_colour);
            x += width + 5;
        }
        paint_area(screen, {142, y + 14, 12, 7}, 0xffffef); // the AP
        paint_area(screen, {163, y + 15, 64, 5}, meter_ground);
        paint_area(screen, {186, y + 20, 66, 12}, job_plate);
        paint_area(screen, {190, y + 22, ability.job_width, 7}, job_letter);
    }
    return screen;
}

// The upper screen with the jobs that can wear the item.
inline Canvas jobs_table() {
    Canvas screen(256 * 192, 0x001841);
    for (int row = 0; row < 14; ++row) {
        for (int column = 0; column < 4; ++column) {
            paint_area(screen, {64 * column, 6 + 12 * row, 63, 11}, 0x185965);
            paint_area(screen, {64 * column + 63, 6 + 12 * row, 1, 11}, 0x184159);
        }
    }
    for (int y = 177; y < 189; ++y) {
        for (int x = 18; x < 238; x += 3) {
            screen[static_cast<size_t>(y * 256 + x)] = 0xfbdb79;
        }
    }
    return screen;
}

inline Canvas jobs_with_a_marked_one() {
    Canvas screen = jobs_table();
    paint_area(screen, {0, 6, 63, 11}, 0xd35138);
    return screen;
}

// Item Info on its way: `columns` columns to the right of its resting place.
inline Canvas moved_right(const Canvas& info, int columns) {
    Canvas screen(info.size(), 0xa29a6d);
    for (int y = 0; y < 192; ++y) {
        const auto row = info.begin() + y * 256;
        std::copy(row, row + 256 - columns, screen.begin() + y * 256 + columns);
    }
    return screen;
}

inline bool has_jobs_table(const Canvas& page) {
    return std::count(page.begin(), page.end(), marked_job_brown) > 0;
}

} // namespace item_info_picture
