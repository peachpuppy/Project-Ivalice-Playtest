#pragma once
// The rows of the shop's list in the Fitting Room for the page with the jobs table. Called by dev_fitting_cards.hpp.
#include "dev_fitting_list_page.hpp"
#include "dev_list_with_jobs.hpp"
#include <algorithm>
#include <array>

namespace viewer_fitting_cards {

// The rows of the stock list for the page with the jobs table beside it (dev_list_with_jobs.hpp). It is the shop's
// list; only the page without the table has other places, and names and numbers can be dimmed here.
class FittingRows : public viewer_shop_cards::StockRows {
public:
    FittingRows(const uint32_t* list, const DrawData& draw_data, const viewer_list_with_jobs::Motion& card_motion)
        : StockRows(list, list, draw_data, card_motion), rows_motion(card_motion) {
        const bool is_in_english = draw_data.language() == dev_game_language::Language::english;
        open_number_x = {68, is_in_english ? 91 : 85, 109};
        if (is_in_english) {
            ds_headings = {{{15, 25, 25, 10}, {146, 25, 26, 10}, {174, 25, 40, 10}, {216, 25, 24, 10}}};
            closed_heading_x = {26, 121, 148, 190};
            open_heading_x = {9, 33, 58, 98};
            closed_heading_y = closed_places.heading_band.y;
            return;
        }
        constexpr int accents_above = 3;
        const viewer_shop_cards::StockWords found(list);
        if (found.ok()) {
            closed_heading_x = viewer_shop_cards::stock_word_places(found, 26, 168, 187, 214, 5);
            closed_heading_y = closed_places.heading_band.y - accents_above;
        }
    }

    // rows_shown: how many rows stand over the description without the table. first: the first of them.
    void set_closed_page(int first, int rows_shown) {
        first_row = first;
        places = closed_places;
        places.scroll_bar.h = closed_places.row_step * rows_shown;
        places.rows_end_y = closed_places.row_y + places.scroll_bar.h;
    }

    bool has_row(int row) const { return row < row_count && has_stock_name(screen, ds_row_y(row)); }

    void draw_name(Canvas& canvas, int row, int x, int y) const {
        constexpr int closed_width = 107;
        constexpr int open_width = 108; // all columns before the price
        copy_item_name(screen, canvas, ds_row_y(row), x, y, rows_motion.late(closed_width, open_width));
    }

    // x: the first column behind the number.
    void draw_number(Canvas& canvas, int row, int column, int x, int y) const {
        struct Columns {
            int first;
            int count;
        };

        constexpr std::array<Columns, 3> ds_numbers{{{137, 40}, {180, 32}, {212, 25}}};
        const Columns& ds = ds_numbers[static_cast<size_t>(column)];
        copy_number(screen, canvas, ds.first, ds.count, ds_row_y(row), x, y);
    }

    static constexpr viewer_list_with_jobs::Places closed_places{
        .card = {7, 17, 370, 185},
        .title_bar = {11, 21, 362, 24},
        .panel = list_panel,
        .rows_end_y = 138,
        .heading_band = {16, viewer_fitting_purchase::heading_top, 204, 10},
        .row_y = viewer_fitting_purchase::first_row_top,
        .row_step = viewer_fitting_purchase::row_height,
        .mark_x = 15,
        .mark_width = 203,
        .mark_above = 0,
        .mark_height = 16,
        .name_x = 39,
        .picture_x = 22,
        .picture_y = 0,
        .number_y = 0,
        .scroll_bar = {210, viewer_fitting_purchase::first_row_top, 12, 64},
        .arrow_height = 8,
    };
    static constexpr viewer_list_with_jobs::Colours colours{
        .panel = panel_colour,
        .heading_band = heading_band_colour,
        .mark = chosen_row_colour,
        .scroll_thumb = 0xffef6d,
        .scroll_track = 0x552424,
    };
    static constexpr std::array<int, 3> closed_number_x{168, 185, 207};

private:
    const viewer_list_with_jobs::Motion& rows_motion;
};

} // namespace viewer_fitting_cards
