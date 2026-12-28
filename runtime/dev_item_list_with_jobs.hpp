#pragma once
// The Item List and Item Info with the jobs table open beside them (L), and on the way there and back.
#include "dev_item_list_description.hpp"
#include "dev_item_list_parts.hpp"

namespace viewer_item_cards {

// The rows of the Item List for the page with the jobs table beside it (dev_list_with_jobs.hpp).
class ItemRows {
public:
    ItemRows(Screen list_screen, Painter& page_painter)
        : screen(list_screen),
          ds_scroll_bar{viewer_scroll_bar::left_column(list_screen, 43, 229), 37, 12, 73},
          painter(page_painter) {
        const viewer_clan::DrawData draw{painter.assets};
        const auto width_of = [&](viewer_words::Word word) {
            return viewer_shop_cards::advance(draw, painter.word(word));
        };
        const auto english_end = [&](int x, viewer_words::Word word) {
            return x + viewer_shop_cards::advance(draw, viewer_words::places[word].english);
        };
        const int worn_width = width_of(viewer_words::worn);
        const int held_width = width_of(viewer_words::held);
        closed_heading_x = {19, 0, english_end(102, viewer_words::worn) - worn_width,
                            english_end(164, viewer_words::held) - held_width};
        constexpr int words_end_x = 113;
        constexpr int words_apart = 5;
        const int held_x = words_end_x - held_width;
        open_heading_x = {11, 0, held_x - words_apart - worn_width, held_x};
    }

    bool has_row(int row) const {
        return row < viewer_list_with_jobs::list_rows &&
               has_pixel(screen, {46, ds_row_y(row), 109, 16}, is_name_letter);
    }

    bool is_chosen(int row) const { return has_pixel(screen, {19, ds_row_y(row), 11, 16}, is_pointer); }

    Rect ds_row(int row) const { return {19, ds_row_y(row), 206, 16}; }

    void draw_name(Canvas&, int row, int x, int y) const { painter.draw_name(screen, ds_row_y(row), 110, x, y, true); }

    void draw_picture(Canvas&, int row, int x, int y) const { painter.draw_icon(screen, 30, ds_row_y(row), x, y); }

    void draw_number(Canvas&, int row, int column, int x, int y) const {
        constexpr int worn_column = 1, held_column = 2; // the Item List has no prices
        if (column == worn_column) {
            painter.draw_letters(screen, {163, ds_row_y(row), 29, 16}, x, y, true);
        } else if (column == held_column) {
            painter.draw_letters(screen, {199, ds_row_y(row), 29, 16}, x, y, true);
        }
    }

    void draw_heading(Canvas&, int heading, int x, int y) const {
        constexpr std::array<viewer_words::Word, 4> words{viewer_words::name, viewer_words::price, viewer_words::worn,
                                                          viewer_words::held};
        const viewer_words::Word word = words[static_cast<size_t>(heading)];
        if (word != viewer_words::price) {
            painter.draw_text(x, y, painter.word(word), true);
        }
    }

    Screen screen;
    static constexpr viewer_list_with_jobs::Places places{
        .card = {7, 17, 370, 185},
        .title_bar = {11, 21, 362, 24},
        .panel = {12, 47, 190, 132},
        .rows_end_y = 176,
        .heading_band = {17, 68, 180, 1}, // a line under the headings; beside the table a band behind them
        .row_y = 73,
        .row_step = 22,
        .mark_x = 17,
        .mark_width = 177,
        .mark_above = 1,
        .mark_height = 17,
        .name_x = 37,
        .picture_x = 19,
        .picture_y = 0,
        .number_y = 0,
        .scroll_bar = {187, 72, 12, 73},
        .arrow_height = 8,
    };
    static constexpr int first_row = 0;
    static constexpr int open_first_row = 0;
    static constexpr viewer_list_with_jobs::Colours colours{
        .panel = 0xa55e40,
        .heading_band = 0xce9363,
        .mark = 0xc97445,
        .scroll_thumb = 0x00ffff,
        .scroll_track = 0x143c55,
    };
    Rect ds_scroll_bar;
    std::array<int, 4> closed_heading_x{};
    std::array<int, 4> open_heading_x{};
    static constexpr int closed_heading_y = 51;
    static constexpr int open_heading_y = 28;
    static constexpr std::array<int, 3> closed_number_x{0, 127, 158};
    static constexpr std::array<int, 3> open_number_x{0, 62, 87};

private:
    Painter& painter;
};

constexpr int buttons_rows_down = 11; // while the jobs table is open

// The card while the jobs table is open, and on the way there and back.
inline void Painter::draw_card_with_jobs(Screen list_screen, const viewer_list_with_jobs::Places& now,
                                         const viewer_list_with_jobs::Motion& motion, bool with_arrows) {
    constexpr int title_rows_up = 17;
    const Rect& card = now.card;
    viewer_clan::rounded(canvas, card.x, card.y + 2, card.w, card.h, 7, 0x795637);
    viewer_clan::card(canvas, card.x, card.y, card.w, card.h);
    const Rect& bar = now.title_bar;
    viewer_clan::rounded(canvas, bar.x, bar.y, bar.w, bar.h, 5, 0x813e2c);
    viewer_clan::band(canvas, bar.x + 5, bar.y + bar.h - 2, bar.w - 10, 1, motion.early_colour(0xb77b48, 0x813e2c));
    if (list_screen) {
        const auto draw_title_bar = [&] {
            draw_header(list_screen, with_arrows);
        };
        viewer_list_with_jobs::draw_moved_down(canvas, hits, motion.early(0, -title_rows_up), draw_title_bar);
    }
}

inline void Painter::draw_list_with_jobs(Screen upper, Screen list_screen, const viewer_shop::Item& item,
                                         const viewer_list_with_jobs::Motion& motion) {
    namespace jobs_page = viewer_list_with_jobs;
    constexpr int full_light = 256;
    const ItemRows rows(list_screen, *this);
    const jobs_page::Places now = jobs_page::between(rows.places, motion);
    draw_card_with_jobs(list_screen, now, motion, true);
    const int page_light = viewer_shop::item_top_light(upper);
    jobs_page::draw_with_light(canvas, page_light, full_light, [&] {
        const int rows_down = now.panel.y - rows.places.panel.y;
        jobs_page::draw_moved_down(canvas, hits, rows_down, [&] { draw_description(list_screen, item); });
    });
    jobs_page::draw_table(canvas, upper, motion);
    jobs_page::ListPanel(canvas, hits, rows, motion).draw();
    draw_description_under_jobs(upper, list_screen, motion);
    jobs_page::draw_moved_down(canvas, hits, motion.early(0, buttons_rows_down),
                               [&] { draw_footer(list_screen, false); });
}

// Item Info: only the panel on the left differs from the page with the list. Without the table the abilities stand on
// the right; that page goes up with the card and is gone before the table comes.
inline void Painter::draw_info_with_jobs(Screen upper, Screen list_screen, Screen item_info, Screen lower,
                                         const viewer_shop::Item& item, const viewer_list_with_jobs::Motion& motion) {
    namespace jobs_page = viewer_list_with_jobs;
    const jobs_page::Places now = jobs_page::between(ItemRows::places, motion);
    draw_card_with_jobs(list_screen, now, motion, false);
    jobs_page::draw_with_light(canvas, motion.light_of_page_without_table(), motion.full_page_light, [&] {
        const int rows_down = now.panel.y - ItemRows::places.panel.y;
        jobs_page::draw_moved_down(canvas, hits, rows_down, [&] {
            draw_chosen_item_or_rows(list_screen, item);
            draw_abilities(item_info, item);
        });
    });
    hits.pieces.clear();
    jobs_page::draw_table(canvas, upper, motion);
    if (motion.has_full_height()) {
        jobs_page::draw_with_table_light(canvas, upper,
                                         [&] { draw_abilities_beside_jobs(list_screen, item_info, item); });
    }
    if (!motion.is_open()) {
        hits.pieces.clear();
    }
    draw_description_under_jobs(upper, list_screen, motion);
    jobs_page::draw_moved_down(canvas, hits, motion.early(0, buttons_rows_down), [&] { draw_footer(lower, true); });
}

inline void Painter::draw_description_under_jobs(Screen upper, Screen list_screen,
                                                 const viewer_list_with_jobs::Motion& motion,
                                                 const DescriptionPlace& ds_place) {
    namespace jobs_page = viewer_list_with_jobs;
    const int line_y = motion.early(181, jobs_page::description_line_y);
    viewer_clan::band(canvas, motion.early(17, 13), line_y, motion.early(350, 358), 1, 0xc39f66);
    viewer_clan::band(canvas, 17, line_y + 1, 350, 1, motion.early_colour(0xf2dca1, 0xe8cc90));
    if (list_screen && motion.has_full_height()) {
        jobs_page::draw_with_table_light(canvas, upper, [&] { copy_description_under_jobs(list_screen, ds_place); });
    }
}

inline void Painter::copy_description_under_jobs(Screen list_screen, const DescriptionPlace& ds_place) {
    namespace jobs_page = viewer_list_with_jobs;
    constexpr int ds_kind_lower = 2; // its letters begin two rows lower in their line than those of the text
    const Rect& ds_kind = ds_place.kind;
    const Rect& ds_text = ds_place.text;
    const int ds_line_step = ds_place.line_step;
    const int kind_y = jobs_page::description_y - ds_kind_lower;
    const int kind_columns = jobs_page::columns_of_kind(list_screen, ds_kind, is_letter);
    const Rect first_line{ds_kind.x, ds_kind.y, kind_columns, ds_kind.h};
    draw_letters(list_screen, first_line, jobs_page::kind_x, kind_y, false);
    draw_sign_between_words(list_screen, first_line, jobs_page::kind_x, kind_y, ds_place.is_sign);
    if (kind_columns < ds_kind.w) {
        const Rect second_line{ds_kind.x + kind_columns, ds_kind.y, ds_kind.w - kind_columns, ds_kind.h};
        draw_letters(list_screen, second_line, jobs_page::kind_x, kind_y + jobs_page::description_step, false);
        draw_sign(list_screen, second_line, jobs_page::kind_x, kind_y + jobs_page::description_step, ds_place.is_sign);
    }
    const int first_y = ds_text.y + (ds_place.has_moving_lines ? find_line_cut(list_screen, ds_text) : 0);
    for (int line = 0; line < ds_text.h / ds_line_step; ++line) {
        const Rect area{ds_text.x, first_y + line * ds_line_step, ds_text.w, ds_line_step};
        draw_letters(list_screen, area, jobs_page::description_x,
                     jobs_page::description_y + jobs_page::description_step * line, false);
        if (line == 0) { // the effect of the item: "[Immunité : * Élément lumière]"
            draw_sign_between_words(list_screen, area, jobs_page::description_x, jobs_page::description_y,
                                    ds_place.is_sign);
        }
    }
}

inline void jobs(Canvas& canvas, Screen upper, int x = 115, int y = 48) {
    if (!upper || x < 0 || y < 0 || x + 256 > width || y + 130 > viewer_clan::height ||
        canvas.size() != static_cast<size_t>(width * viewer_clan::height)) {
        return;
    }
    viewer_jobs_table::draw(canvas, upper, x, y);
}

} // namespace viewer_item_cards
