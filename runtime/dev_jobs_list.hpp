#pragma once
// Draws the list of jobs on our Change Jobs page. The names and the meters come from game memory
// (dev_jobs_in_list.hpp), the round marks from the game's own list on the lower screen. Called by dev_jobs_cards.hpp
// for every picture on which that list stands.
#include "dev_jobs_drawing.hpp"
#include "dev_jobs_in_list.hpp"
#include "dev_jobs_row_marks.hpp"

namespace viewer_jobs_cards {

// Where the marks stand on the DS screen. In Spanish the whole list is 4 columns further right.
inline int mark_column(dev_game_language::Language language) {
    return language == dev_game_language::Language::spanish ? 75 : 71;
}

inline void draw_list_panel(Canvas& canvas, const DrawData& data) {
    constexpr int x = jobs_list.x;
    constexpr int top = jobs_list.y;
    box(canvas, x, top, jobs_list.w, jobs_list.h, 0x123449, 0x68c3ce, 0x2486a6);
    viewer_clan::rounded(canvas, x + 4, top + 4, 10, 10, 5, 0x0c3445);
    viewer_clan::rounded(canvas, x + 5, top + 5, 8, 8, 4, 0x5edbd3);
    viewer_clan::rounded(canvas, x + 6, top + 6, 6, 6, 3, 0x2cefb6);
    text(canvas, data, x + 18, top + 1, data.word(viewer_words::jobs), 0x9affdf, 0x123449);
}

inline void draw_scroll_bar(Canvas& canvas, const viewer_jobs::UnitMenuState& page) {
    constexpr int top = jobs_list.y + 24;
    constexpr int height = 63;
    const int rows = visible_jobs(page);
    const int thumb = std::max(4, height * rows / std::max(1, page.length));
    const int thumb_offset = (height - thumb) * page.first / std::max(1, page.length - rows);
    viewer_clan::band(canvas, bar_column - 1, top, 3, height, 0x003451);
    viewer_clan::band(canvas, bar_column - 1, top + thumb_offset, 3, thumb, 0x00d7df);
    for (int i = 0; i < 3; ++i) { // the two arrows
        viewer_clan::band(canvas, bar_column - i, top - 4 + i, 2 * i + 1, 1, 0xffa62c);
        viewer_clan::band(canvas, bar_column - 2 + i, top + height + 2 + i, 5 - 2 * i, 1, 0xffa62c);
    }
}

// The mark, the name and the meter of one job.
inline void draw_job(Canvas& canvas, const DrawData& data, const viewer_jobs_list::Job& job, int row, bool is_chosen,
                     const RowMarks& marks) {
    constexpr int x = jobs_list.x;
    constexpr int name_x = x + 17;
    const int y = first_job_row + row * job_step;
    const int name_y = y - 1;
    marks.draw(canvas, x + 4, y + 2, is_chosen);
    if (job.is_own) {
        text(canvas, data, name_x, name_y, job.name, 0xcfe700, 0x1c2400);
    } else if (job.can_be_chosen) {
        text(canvas, data, name_x, name_y, job.name, 0xcfe7df, 0x1c243c);
    } else {
        text(canvas, data, name_x, name_y, job.name, 0x65716d, 0x0c101c);
    }
    // A name is never cut. Only the meter gives way to a long one.
    const int meter_start = std::max(x + 74, name_x + viewer_shop_cards::advance(data, job.name) + 1);
    meter(canvas, meter_start, y + 5, x + 112 - meter_start, job.percent_mastered, 100, 0x2cb696);
}

// `jobs`: those in the rows on the screen.
inline void draw_list(Canvas& canvas, const DrawData& data, Layout& hits, const viewer_jobs::UnitMenuState& page,
                      const std::vector<viewer_jobs_list::Job>& jobs, const RowMarks& marks, bool takes_touch) {
    constexpr int x = jobs_list.x;
    draw_list_panel(canvas, data);
    for (int row = 0; row < visible_jobs(page); ++row) {
        const int y = first_job_row + row * job_step;
        const bool is_chosen = page.row == page.first + row;
        if (is_chosen) {
            viewer_clan::rounded(canvas, x + 3, y + 1, list_row_width, 14, 4, 0x0cc7b6);
            viewer_clan::rounded(canvas, x + 4, y + 2, list_row_width - 2, 12, 3, 0x2cefb6);
        }
        if (row < static_cast<int>(jobs.size())) {
            draw_job(canvas, data, jobs[static_cast<size_t>(row)], row, is_chosen, marks);
        }
        if (takes_touch) {
            hits.map({83, ds_first_job_row + ds_job_step * row, list_row_width, job_step}, x + 3, y);
        }
    }
    draw_scroll_bar(canvas, page);
    if (takes_touch) { // the arrows
        hits.map({246, 51, 10, 10}, bar_column - 4, jobs_list.y + 16);
        hits.map({246, 122, 10, 10}, bar_column - 4, jobs_list.y + 86);
    }
}

} // namespace viewer_jobs_cards
