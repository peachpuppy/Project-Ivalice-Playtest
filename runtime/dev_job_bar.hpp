#pragma once
// The orange bar behind the feet of a job's name: how much of its present job the unit has learned. The upper DS screen
// draws it on every page of a unit. JOBS has the same value beside each job. The game keeps no number of it in memory,
// so it is read from the picture (dev_unit_tracker.hpp) and drawn again under the job's name on our pages.
#include "dev_window_clan.hpp"

#include <algorithm>
#include <cstdint>

namespace viewer_job_bar {

constexpr int columns = 95; // of the whole bar on the DS
constexpr int first_column = 25;
constexpr int first_row = 29; // these three rows have nothing but the bar and the lower ends of letters
constexpr int rows = 3;
constexpr uint32_t empty = 0x003051;
constexpr uint32_t edge = 0x002830;

constexpr bool is_filled(uint32_t pixel) {
    const uint32_t red = pixel >> 16 & 0xff, green = pixel >> 8 & 0xff, blue = pixel & 0xff;
    return (red == 0xe3 || red == 0xeb || red == 0xf3 || red == 0xfb) && green >= 0x59 && green <= 0xdb && blue <= 0x38;
}

constexpr bool is_letter(uint32_t pixel) { return pixel == 0xcbe3db || pixel == 0x182038; }

// How many columns are filled. -1 if the bar does not stand there whole and in its own colours: another page, a page
// that fades, or a window over it.
inline int read(const uint32_t* upper) {
    if (!upper) {
        return -1;
    }
    constexpr int slanted_end = 2; // on both sides
    int filled = 0;
    for (int y = first_row; y < first_row + rows; ++y) {
        for (int i = slanted_end; i < columns - slanted_end; ++i) {
            const uint32_t pixel = upper[y * 256 + first_column + i] & 0xffffff;
            if (is_filled(pixel)) {
                filled = std::max(filled, i + 1);
            } else if (pixel != empty && !is_letter(pixel)) {
                return -1;
            }
        }
        for (int i = 0; i < slanted_end; ++i) { // a very short bar
            filled = std::max(filled, is_filled(upper[y * 256 + first_column + i] & 0xffffff) ? i + 1 : 0);
        }
    }
    return filled >= columns - slanted_end ? columns : filled;
}

// The DS's colours: red at the end of the bar, one step more yellow every four columns before it.
inline uint32_t colour_before_end(int distance) {
    constexpr int step_columns = 4;
    constexpr int most_yellow = 48;
    const int step = distance / step_columns;
    const int green = std::min(22 + 2 * step, most_yellow); // of 63
    const uint32_t red = step ? 0xeb : 0xe3;
    return red << 16 | static_cast<uint32_t>(green << 2 | green >> 4) << 8 | 0x20;
}

template<class Canvas>
void draw(Canvas& canvas, int x, int y, int width, int filled) {
    viewer_clan::band(canvas, x, y, width, rows, edge);
    if (filled <= 0) {
        return;
    }
    const int end = std::clamp((filled * width + columns / 2) / columns, 1, width);
    for (int i = 0; i < end; ++i) {
        viewer_clan::band(canvas, x + i, y, 1, rows, colour_before_end((end - 1 - i) * columns / width));
    }
}

} // namespace viewer_job_bar
