#pragma once
// The list of items while the jobs table (L) stands beside it: four rows with everything the list says about an item,
// the table, and the item's description across the page under both (approved by the owner, 2026-12-23). Item Info (R)
// stands in the list's place and leaves the rest as it is (dev_item_ability_panel.hpp).
// The card grows to this page when L opens the table and shrinks back when L closes it. The Shop's page has this size
// all the time. Called by the Shop (Buy and Sell, dev_shop_list_page.hpp), by the Item List (dev_item_cards.hpp) and by
// the Fitting Room (dev_fitting_cards.hpp); each of them says how its rows are drawn.
#include "dev_jobs_table.hpp"
#include "dev_picture_limits.hpp"
#include "dev_scroll_bar.hpp"
#include "dev_window_clan.hpp"
#include "dev_window_shop.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace viewer_list_with_jobs {

using viewer_clan::Rect;
using Canvas = std::vector<uint32_t>;
using Screen = const uint32_t*;

constexpr int list_rows = 4;    // that stand beside the table
constexpr int most_ds_rows = 6; // a stock list over a short description has more
constexpr int heading_count = 4; // item, price, equipped, held
constexpr int number_count = 3;  // price, equipped, held

// How far the card has grown. The game takes the item's page away, leaves its upper screen dark and then lets the table
// come, or the other way round. The card moves by one step a picture all that time: first everything that changes the
// height, then everything that changes the width.
class Motion {
public:
    void follow(Screen upper) { follow(upper, viewer_shop::item_top_light(upper)); }

    // page_light: of the upper page that the table takes the place of.
    void follow(Screen upper, int page_light) {
        const int table_light = viewer_jobs_table::job_palette(upper).light;
        if (table_light > 0) {
            choose_direction(table_light, last_table_light, full_table_light, true);
        } else if (page_light > 0) {
            choose_direction(page_light, last_page_light, full_page_light, false);
        }
        last_table_light = table_light;
        last_page_light = page_light;
        step = std::clamp(step + (is_opening ? 1 : -1), 0, 2 * half_steps);
        if (step > 0) {
            is_away = true;
        } else if (page_light >= full_page_light) {
            is_away = false;
        }
    }

    // For a page that has this size all the time (dev_shop_list_page.hpp).
    static Motion with_open_table() {
        Motion open;
        open.step = 2 * half_steps;
        open.is_opening = open.is_away = true;
        return open;
    }

    bool is_closed() const { return step == 0; }
    // The card is back at its size before the item's page above has all its light again.
    bool is_at_rest_without_table() const { return !is_away; }
    bool is_open() const { return step == 2 * half_steps; }
    bool is_moving() const { return !is_closed() && !is_open(); }
    bool has_full_height() const { return step >= half_steps; } // before that the table has no room

    // How much is left of what stands in the table's place without it, of full_page_light. It goes before the table comes.
    int light_of_page_without_table() const {
        constexpr int last_full_step = 13;
        constexpr int first_dark_step = 21;
        return full_page_light * std::clamp(first_dark_step - step, 0, first_dark_step - last_full_step) /
               (first_dark_step - last_full_step);
    }

    // A place, size or colour on the way: `early` moves in the first half when the card grows, `late` in the second.
    int early(int closed, int open) const { return closed + (open - closed) * std::min(step, half_steps) / half_steps; }
    int late(int closed, int open) const {
        return closed + (open - closed) * std::max(0, step - half_steps) / half_steps;
    }
    uint32_t early_colour(uint32_t closed, uint32_t open) const {
        return mixed(closed, open, [this](int from, int to) { return early(from, to); });
    }
    uint32_t late_colour(uint32_t closed, uint32_t open) const {
        return mixed(closed, open, [this](int from, int to) { return late(from, to); });
    }

    static constexpr int full_page_light = 248;

private:
    static constexpr int half_steps = 15; // the game's own change takes 31 pictures
    static constexpr int full_table_light = 245;

    template <class Between>
    static uint32_t mixed(uint32_t closed, uint32_t open, Between between_values) {
        uint32_t colour = 0;
        for (const int shift : {0, 8, 16}) {
            const int from = static_cast<int>((closed >> shift) & 255);
            const int to = static_cast<int>((open >> shift) & 255);
            colour |= static_cast<uint32_t>(between_values(from, to)) << shift;
        }
        return colour;
    }

    void choose_direction(int light, int last_light, int full_light, bool toward_table) {
        const bool is_coming = light > last_light || light >= full_light;
        if (is_coming) {
            is_opening = toward_table;
        } else if (light < last_light) {
            is_opening = !toward_table;
        }
    }

    int step = 0;
    bool is_opening = false;
    bool is_away = false; // from the page without the table
    int last_table_light = 0;
    int last_page_light = 0;
};

// Where the parts of the page stand. The page without the table says its own places, `open` has those beside the table.
struct Places {
    Rect card;
    Rect title_bar;
    Rect panel;
    int rows_end_y = 0; // the first row of the panel under its list
    Rect heading_band;
    int row_y = 0; // of the first item: its name's first row
    int row_step = 0;
    int mark_x = 0; // the bar behind the chosen item
    int mark_width = 0;
    int mark_above = 0;
    int mark_height = 0;
    int name_x = 0;
    int picture_x = 0;
    int picture_y = 0; // from the name's first row
    int number_y = 0;
    Rect scroll_bar; // with its arrows
    int arrow_height = 0; // with the free row between an arrow and the track
    int track_width = 8;
};

constexpr Places open{
    .card = {3, 2, 378, 212},
    .title_bar = {7, 5, 370, 21},
    .panel = {7, 28, 113, 124},
    .rows_end_y = 149, // four rows
    .heading_band = {10, 30, 107, 10},
    .row_y = 41,
    .row_step = 27,
    .mark_x = 10,
    .mark_width = 100,
    .mark_above = 0,
    .mark_height = 27,
    .name_x = 12,
    .picture_x = 17, // the shop's "!" stands before it
    .picture_y = 11,
    .number_y = 11,
    .scroll_bar = {110, 42, 8, 108},
    .arrow_height = 6,
    .track_width = 4,
};
constexpr int table_x = 122;
constexpr int table_y = open.panel.y;

// The description under both. The kind of the item stands under the list, the rest under the table.
constexpr int description_line_y = 152;
constexpr int description_y = 154;
constexpr int description_step = 13;
constexpr int kind_x = 14;
constexpr int kind_end_x = 126;
constexpr int description_x = 130;

// How many columns of the item's kind stand on one line under the list: "Broadsword (2-H) / * Earth" takes two. The
// sign of an element belongs to the word behind it. is_letter tells the letters of the DS line from its ground.
// kind_columns: the room on our page.
template <class IsLetter>
int columns_of_kind(Screen screen, Rect line, IsLetter is_letter, int kind_columns = kind_end_x - kind_x) {
    constexpr int word_space = 3;
    const auto has_letter = [&](int column) {
        for (int row = 0; row < line.h; ++row) {
            if (is_letter(viewer_shop::px(screen, line.x + column, line.y + row))) {
                return true;
            }
        }
        return false;
    };
    int end_of_last_word = 0;
    int columns_that_fit = 0;
    for (int column = 0; column < line.w; ++column) {
        if (!has_letter(column)) {
            continue;
        }
        if (column - end_of_last_word >= word_space && end_of_last_word <= kind_columns) {
            columns_that_fit = end_of_last_word;
        }
        end_of_last_word = column + 1;
    }
    const bool is_one_line = end_of_last_word <= kind_columns || columns_that_fit == 0;
    return is_one_line ? line.w : columns_that_fit;
}

struct Colours {
    uint32_t panel;
    uint32_t heading_band;
    uint32_t mark;
    uint32_t scroll_thumb;
    uint32_t scroll_track;
};
constexpr uint32_t open_heading_band = 0x793b29;
constexpr uint32_t open_scroll_thumb = 0xffdf5d;
constexpr uint32_t open_scroll_track = 0x4d1c1c;

inline Places between(const Places& closed, const Motion& motion) {
    const auto early_rect = [&](Rect from, Rect to) {
        return Rect{motion.early(from.x, to.x), motion.early(from.y, to.y), motion.early(from.w, to.w),
                    motion.early(from.h, to.h)};
    };
    const auto wide_late = [&](Rect from, Rect to) {
        return Rect{motion.late(from.x, to.x), motion.early(from.y, to.y), motion.late(from.w, to.w),
                    motion.early(from.h, to.h)};
    };
    Places now;
    now.card = early_rect(closed.card, open.card);
    now.title_bar = early_rect(closed.title_bar, open.title_bar);
    now.panel = wide_late(closed.panel, open.panel);
    now.rows_end_y = motion.early(closed.rows_end_y, open.rows_end_y);
    now.heading_band = wide_late(closed.heading_band, open.heading_band);
    now.row_y = motion.early(closed.row_y, open.row_y);
    now.row_step = motion.early(closed.row_step, open.row_step);
    now.mark_x = motion.late(closed.mark_x, open.mark_x);
    now.mark_width = motion.late(closed.mark_width, open.mark_width);
    now.mark_above = motion.early(closed.mark_above, open.mark_above);
    now.mark_height = motion.early(closed.mark_height, open.mark_height);
    now.name_x = motion.late(closed.name_x, open.name_x);
    now.picture_x = motion.late(closed.picture_x, open.picture_x);
    now.picture_y = motion.early(closed.picture_y, open.picture_y);
    now.number_y = motion.early(closed.number_y, open.number_y);
    now.scroll_bar = wide_late(closed.scroll_bar, open.scroll_bar);
    now.arrow_height = motion.late(closed.arrow_height, open.arrow_height);
    now.track_width = motion.late(closed.track_width, open.track_width);
    return now;
}

// A piece of the page is as clear as the DS page it belongs to: drawn over `canvas`, then mixed with what was there.
template <class Draw>
void draw_with_light(Canvas& canvas, int light, int full_light, Draw draw) {
    if (light <= 0) {
        return;
    }
    if (light >= full_light) {
        draw();
        return;
    }
    const Canvas before = canvas;
    draw();
    for (size_t place = 0; place < canvas.size(); ++place) {
        if (canvas[place] == before[place]) {
            continue;
        }
        uint32_t mixed = 0;
        for (const int shift : {0, 8, 16}) {
            const int from = static_cast<int>((before[place] >> shift) & 255);
            const int to = static_cast<int>((canvas[place] >> shift) & 255);
            mixed |= static_cast<uint32_t>(from + (to - from) * light / full_light) << shift;
        }
        canvas[place] = mixed;
    }
}

// Draws something with its touch areas, but `rows` rows farther down than it does by itself.
template <class Draw>
void draw_moved_down(Canvas& canvas, viewer_clan::Layout& hits, int rows, Draw draw) {
    const Canvas before = canvas;
    const size_t first_hit = hits.pieces.size();
    draw();
    const Canvas drawn = canvas;
    canvas = before;
    for (int y = 0; y < viewer_clan::height; ++y) {
        const int to_y = y + rows;
        if (to_y < 0 || to_y >= viewer_clan::height) {
            continue;
        }
        for (int x = 0; x < viewer_clan::width; ++x) {
            const size_t place = static_cast<size_t>(y * viewer_clan::width + x);
            if (drawn[place] != before[place]) {
                picture_limits::set_page_pixel(canvas, x, to_y, drawn[place]);
            }
        }
    }
    for (size_t i = first_hit; i < hits.pieces.size(); ++i) {
        hits.pieces[i].y += rows;
    }
}

template <class Draw>
void draw_with_table_light(Canvas& canvas, Screen upper, Draw draw) {
    constexpr int full_light = 251;
    draw_with_light(canvas, viewer_jobs_table::job_palette(upper).light, full_light, draw);
}

inline void draw_table(Canvas& canvas, Screen upper, const Motion& motion) {
    if (!motion.has_full_height()) {
        return;
    }
    constexpr int words_raised = 5; // the words under the table stand nearer to it than on the other pages
    draw_with_table_light(canvas, upper,
                          [&] { viewer_jobs_table::draw(canvas, upper, table_x, table_y, words_raised); });
}

// Draws the panel with the list. `Source` is the shop's or the Item List's way to its rows. It has
//   places, colours                 of the page without the table
//   screen                          the DS lower screen with the list
//   first_row, open_first_row       its row that stands first without the table and beside it
//   closed_heading_x, open_heading_x, closed_heading_y, open_heading_y, closed_number_x, open_number_x
//   ds_row(row), ds_scroll_bar      the touch areas on the DS screen
//   has_row, is_chosen, draw_name, draw_picture, draw_number, draw_heading
template <class Source>
class ListPanel {
public:
    ListPanel(Canvas& target, viewer_clan::Layout& touch_areas, const Source& rows, const Motion& card_motion)
        : canvas(target), hits(touch_areas), source(rows), motion(card_motion),
          now(between(rows.places, card_motion)) {}

    void draw() {
        const Rect& place = now.panel;
        viewer_clan::card(canvas, place.x, place.y, place.w, place.h);
        viewer_clan::rounded(canvas, place.x + 2, place.y + 2, place.w - 4, place.h - 4, 4, source.colours.panel);
        draw_headings();
        draw_rows();
        draw_scroll_bar();
    }

private:
    void draw_headings() {
        const Rect& band = now.heading_band;
        const uint32_t colour = motion.early_colour(source.colours.heading_band, open_heading_band);
        viewer_clan::band(canvas, band.x, band.y, band.w, band.h, colour);
        for (int heading = 0; heading < heading_count; ++heading) {
            const size_t i = static_cast<size_t>(heading);
            const int x = motion.late(source.closed_heading_x[i], source.open_heading_x[i]);
            source.draw_heading(canvas, heading, x, motion.early(source.closed_heading_y, source.open_heading_y));
        }
    }

    // Without the table fewer rows may fit. The others come out from under the panel's edges as the card grows.
    void draw_rows() {
        const Canvas empty = canvas;
        const int scrolled_height = motion.early(source.first_row, source.open_first_row) * now.row_step;
        for (int row = 0; row < most_ds_rows; ++row) {
            if (source.has_row(row)) {
                draw_row(row, now.row_y + row * now.row_step - scrolled_height);
            }
        }
        const int rows_begin_y = std::max(now.row_y - now.mark_above, now.heading_band.y + now.heading_band.h);
        const auto row_begin = [](int y) { return y * viewer_clan::width; };
        std::copy(empty.begin(), empty.begin() + row_begin(rows_begin_y), canvas.begin());
        std::copy(empty.begin() + row_begin(now.rows_end_y), empty.end(), canvas.begin() + row_begin(now.rows_end_y));
    }

    void draw_row(int row, int y) {
        const int mark_y = y - now.mark_above;
        if (source.is_chosen(row)) {
            viewer_clan::rounded(canvas, now.mark_x, mark_y, now.mark_width, now.mark_height, 3, source.colours.mark);
        }
        source.draw_picture(canvas, row, now.picture_x, y + now.picture_y);
        source.draw_name(canvas, row, now.name_x, y);
        for (int number = 0; number < number_count; ++number) {
            const size_t i = static_cast<size_t>(number);
            const int x = motion.late(source.closed_number_x[i], source.open_number_x[i]);
            source.draw_number(canvas, row, number, x, y + now.number_y);
        }
        const bool can_be_seen = y >= now.row_y && y < now.rows_end_y;
        if (motion.is_open() && can_be_seen) {
            map_row(source.ds_row(row), mark_y);
        }
    }

    // A row is higher here than on the DS screen: the rows it has more belong to it too.
    void map_row(Rect ds_row, int y) {
        for (int done = 0; done < now.mark_height; done += ds_row.h) {
            const int mapped_height = std::min(ds_row.h, now.mark_height - done);
            hits.map({ds_row.x, ds_row.y, now.mark_width, mapped_height}, now.mark_x, y + done);
        }
    }

    // The DS bar is 12 columns wide with its arrows. Beside the table both are smaller.
    void draw_scroll_bar() {
        constexpr int arrow_columns = 12;
        constexpr int track_x = 2; // from the arrows' first column
        constexpr int track_columns = 8;
        const Rect& bar = now.scroll_bar;
        const Rect& ds_bar = source.ds_scroll_bar;
        const auto ds_pixel = [&](int column, int row) {
            return viewer_shop::px(source.screen, ds_bar.x + column, ds_bar.y + row);
        };
        if (ds_pixel(arrow_columns / 2, viewer_scroll_bar::arrow_rows - 1) != viewer_scroll_bar::arrow_colour) {
            return; // all items fit in the list
        }
        const int arrow_width = std::min(bar.w, arrow_columns);
        const int middle_x = bar.x + bar.w / 2;
        for (int row = 0; row < bar.h; ++row) {
            const int y = bar.y + row;
            const int ds_row = viewer_scroll_bar::source_row(row, ds_bar.h, bar.h, now.arrow_height);
            const uint32_t pixel = ds_pixel(track_x + track_columns / 2, ds_row);
            const int first_column = (arrow_columns - arrow_width) / 2;
            for (int column = first_column; column < first_column + arrow_width; ++column) {
                if (ds_pixel(column, ds_row) == viewer_scroll_bar::arrow_colour) {
                    const int x = middle_x - arrow_columns / 2 + column;
                    picture_limits::set_page_pixel(canvas, x, y, viewer_scroll_bar::arrow_colour);
                }
            }
            if (pixel == source.colours.scroll_thumb) {
                const uint32_t colour = motion.late_colour(source.colours.scroll_thumb, open_scroll_thumb);
                viewer_clan::band(canvas, middle_x - now.track_width / 2, y, now.track_width, 1, colour);
            } else if (pixel == source.colours.scroll_track) {
                const uint32_t colour = motion.late_colour(source.colours.scroll_track, open_scroll_track);
                viewer_clan::band(canvas, middle_x - now.track_width / 2, y, now.track_width, 1, colour);
            }
            if (motion.is_open()) {
                hits.map({ds_bar.x + track_x, ds_bar.y + ds_row, bar.w, 1}, bar.x, y);
            }
        }
    }

    Canvas& canvas;
    viewer_clan::Layout& hits;
    const Source& source;
    const Motion& motion;
    const Places now;
};

} // namespace viewer_list_with_jobs
