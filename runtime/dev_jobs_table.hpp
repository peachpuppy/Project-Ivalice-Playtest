#pragma once
// The table of the jobs that can wear an item, which L opens on the upper DS screen: is it there, how bright is it, and
// how it is drawn on our pages. The Item List, the shop, the Fitting Room and Change Equipment use it.
#include "dev_picture_limits.hpp"
#include "dev_window_clan.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace viewer_jobs_table {

using Canvas = std::vector<uint32_t>;
using Screen = const uint32_t*;

constexpr int rows = 14;
constexpr int columns = 4;

// The table on the DS screen.
namespace ds {
constexpr int column_step = 64;
constexpr int row_step = 12;
constexpr int first_row_y = 6;
constexpr int words_y = 175; // "HIGHLIGHTED JOBS CAN EQUIP THIS ITEM."
constexpr int words_height = 14;
constexpr uint32_t ground = 0x001841;
constexpr uint32_t line = 0x184159;
constexpr uint32_t job = 0x41829a;
constexpr uint32_t marked_job_ground = 0xd35138;
constexpr uint32_t marked_job = 0xfbdb79; // the words under the table have the same colour
} // namespace ds

// The table on our pages: the letters keep their size, the rows stand closer together.
constexpr int row_height = 8;
constexpr int words_y = 116;
constexpr int height = 130;

inline uint32_t pixel_at(Screen screen, int x, int y) {
    return picture_limits::ds_pixel(screen, x, y);
}

struct JobPalette {
    int light = 0; // the red of the words under the table: 251 at full light, 0 without a table
    uint32_t legend = 0;

    bool matches_shade(uint32_t pixel, uint32_t base) const {
        constexpr int full_light = 251;
        for (const int shift : {0, 8, 16}) {
            const int expected = (static_cast<int>((base >> shift) & 255) * light + 125) / full_light;
            if (std::abs(static_cast<int>((pixel >> shift) & 255) - expected) > 5) {
                return false;
            }
        }
        return true;
    }
};

inline JobPalette job_palette(Screen upper) {
    // Both eligibility and native fade change the colors of the cells. The
    // legend is a fixed, two-ink line, independent of the highlighted jobs.
    JobPalette palette;
    const uint32_t ground = pixel_at(upper, 0, 183);
    if ((ground >> 16) > 8 || (ground & 255) > 80 || (ground & 255) < 20) {
        return palette;
    }
    int dots = 0;
    for (int y = 177; y < 189; y += 2) {
        for (int x = 18; x < 238; x += 3) {
            const uint32_t ink = pixel_at(upper, x, y);
            if (ink == ground) {
                continue;
            }
            if (!dots) {
                palette.legend = ink;
                palette.light = static_cast<int>(ink >> 16);
            }
            if (ink != palette.legend) {
                return {};
            }
            ++dots;
        }
    }
    if (dots < 24 || palette.light < 75 || !palette.matches_shade(palette.legend, ds::marked_job) ||
        !palette.matches_shade(ground, ds::ground)) {
        return {};
    }
    // The gap behind a highlighted job is the dark ground, behind any other the lighter line. Counting only the lighter
    // ones left the list out for every item that most jobs can wear (a brigandine).
    int seams = 0;
    for (const int y : {80, 120}) {
        for (const int x : {63, 127, 191}) {
            const uint32_t gap = pixel_at(upper, x, y);
            seams += palette.matches_shade(gap, ds::line) || palette.matches_shade(gap, ds::ground);
        }
    }
    return seams < 4 ? JobPalette{} : palette;
}

// colour_of gives the colour a DS pixel has on our page, or -1 for none.
template <class ColourOf>
void copy_ink(Canvas& canvas, Screen screen, viewer_clan::Rect area, int left, int top, ColourOf colour_of) {
    for (int y = 0; y < area.h; ++y) {
        for (int x = 0; x < area.w; ++x) {
            const int colour = colour_of(pixel_at(screen, area.x + x, area.y + y));
            const bool is_on_page = left + x < viewer_clan::width && top + y < viewer_clan::height;
            if (colour >= 0 && is_on_page) {
                picture_limits::set_page_pixel(canvas, left + x, top + y, static_cast<uint32_t>(colour));
            }
        }
    }
}

// words_raised: how many rows the words under the table stand higher than on most pages.
inline void draw(Canvas& canvas, Screen upper, int left, int top, int words_raised = 0) {
    constexpr int marked_brown = 0xae593a;
    constexpr int marked_letter = 0xffe8ac;
    constexpr int letter = 0x674b36;
    constexpr int words_brown = 0x63402c;
    const JobPalette palette = job_palette(upper);
    if (!palette.light) {
        return;
    }
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            const viewer_clan::Rect cell{column * ds::column_step, ds::first_row_y + row * ds::row_step,
                                         ds::column_step, row_height};
            const int x = left + cell.x;
            const int y = top + row * row_height;
            // A long name can cover one of the two places.
            const bool is_marked = palette.matches_shade(pixel_at(upper, cell.x + 2, cell.y + 1), ds::marked_job_ground) ||
                                   palette.matches_shade(pixel_at(upper, cell.x + 50, cell.y + 1), ds::marked_job_ground);
            if (is_marked) {
                viewer_clan::band(canvas, x, y, ds::column_step - 1, row_height, marked_brown);
            }
            copy_ink(canvas, upper, cell, x, y, [&](uint32_t pixel) {
                if (pixel == palette.legend) {
                    return marked_letter;
                }
                return palette.matches_shade(pixel, ds::job) ? letter : -1;
            });
        }
    }
    const viewer_clan::Rect words{0, ds::words_y, 256, ds::words_height};
    copy_ink(canvas, upper, words, left, top + words_y - words_raised, [&](uint32_t pixel) {
        return pixel == palette.legend ? words_brown : -1;
    });
}

} // namespace viewer_jobs_table
