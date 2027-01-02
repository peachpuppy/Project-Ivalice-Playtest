#pragma once
// The round marks in front of the jobs in the game's list, and where that list stands on the DS screen. The game draws
// one mark for the chosen job and another for all the others. Its Help window can cover the row of the chosen one, so
// both are kept. They look the same for every unit.

#include "dev_shop_cards.hpp"
#include "dev_window_jobs.hpp"
#include "dev_window_layout.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace viewer_jobs_cards {
using viewer_layout::Rect;
using viewer_shop_cards::Canvas;

constexpr int ds_first_job_row = 54;
constexpr int ds_job_step = 16;
constexpr int ds_job_row_width = 167; // from the mark to the end of the meter
constexpr int most_visible_jobs = 5;

inline int visible_jobs(const viewer_jobs::UnitMenuState& page) {
    return std::clamp(page.length - page.first, 0, most_visible_jobs);
}

// `window` is a message window of the game on the DS screen; no width: there is none.
inline bool covers_job_row(Rect window, int row, int first_column) {
    const int y = ds_first_job_row + ds_job_step * row;
    return window.w && window.y < y + ds_job_step && y < window.y + window.h &&
           window.x < first_column + ds_job_row_width && first_column < window.x + window.w;
}

class RowMarks {
public:
    static constexpr int size = 10;

    // Once for every picture on which the list stands.
    void follow(const uint32_t* lower, int rows, int first_column, Rect help_window) {
        for (int row = 0; row < rows; ++row) {
            if (covers_job_row(help_window, row, first_column)) {
                continue;
            }
            constexpr int rows_above_mark = 3;
            const Canvas mark = take(lower, first_column, ds_first_job_row + ds_job_step * row + rows_above_mark);
            if (std::any_of(mark.begin(), mark.end(), is_glowing)) {
                chosen = mark;
            } else if (std::any_of(mark.begin(), mark.end(), is_dark)) {
                other = mark;
            }
        }
    }

    void draw(Canvas& canvas, int x, int y, bool is_chosen) const {
        const Canvas& mark = is_chosen ? chosen : other;
        for (size_t i = 0; i < mark.size(); ++i) {
            if (is_glowing(mark[i]) || is_dark(mark[i])) {
                const int at = static_cast<int>(i);
                picture_limits::set_page_pixel(canvas, x + at % size, y + at / size, mark[i]);
            }
        }
    }

private:
    Canvas chosen, other;

    static bool is_glowing(uint32_t colour) {
        return colour == 0xdf4500 || colour == 0xff8600 || colour == 0xffcf55 || colour == 0xffffa6;
    }

    static bool is_dark(uint32_t colour) { return colour == 0x002445 || colour == 0x00456d || colour == 0x00345d; }

    static Canvas take(const uint32_t* lower, int x, int y) {
        Canvas mark;
        for (int row = y; row < y + size; ++row) {
            for (int column = x; column < x + size; ++column) {
                mark.push_back(viewer_shop::px(lower, column, row));
            }
        }
        return mark;
    }
};

} // namespace viewer_jobs_cards
