#pragma once
// The Fitting Room's list and its Item Info (R) with the jobs table (L) beside them, and on the way there and back. The
// card grows as in the shop: what only the page without the table has goes up with it and is gone before the table
// comes. Called by dev_fitting_cards.hpp.
#include "dev_fitting_list_page.hpp"
#include "dev_fitting_list_rows.hpp"
#include "dev_item_cards.hpp"
#include "dev_list_with_jobs.hpp"
#include <algorithm>
#include <string>

namespace viewer_fitting_cards {

// Where the page is drawn, and what it has from the pictures before.
struct CardWithJobs {
    Canvas& canvas;
    Layout& hits;
    const DrawData& draw;
    const viewer_list_with_jobs::Motion& motion;
    const Canvas& paper; // the background without the card
    const Canvas& paper_with_card;
    const Canvas& list_picture; // the stock list as it was last seen, without a window over it; may be empty

    viewer_item_cards::Painter painter() const { return {canvas, hits, draw.assets}; }
};

inline viewer_item_cards::Painter::DescriptionPlace description_place(const uint32_t* list) {
    const int total_y = find_total_y(list);
    return {{4, total_y + 11, ds_kind_width, 15},
            {4, total_y + 28, 246, 39},
            13,
            false,
            viewer_element_sign::is_colour_of_a_sign};
}

// The list with everything it says, the jobs table beside it and the description under both: the page the owner
// approved for the shop on 2026-12-23. The page without the table is drawn first. What only that page has is copied
// from it: the item worn, the unit, and the description in the panel.
class ListWithJobs {
public:
    // shown: the list without a window over it. lower: the lower screen now.
    ListWithJobs(const CardWithJobs& card_now, const ListShown& list_shown, const uint32_t* lower_screen)
        : card(card_now),
          shown(list_shown),
          lower(lower_screen),
          is_buying(viewer_shop_cards::quantity(lower_screen)),
          closed(card_now.paper_with_card),
          rows(list_shown.lower, card_now.draw, card_now.motion) {
        Layout not_used;
        draw_list_page(closed, not_used, card.draw, shown);
        description_y = find_description_line();
        set_rows();
        now = viewer_list_with_jobs::between(rows.places, card.motion);
    }

    void draw() {
        namespace jobs_page = viewer_list_with_jobs;
        card.canvas = card.paper;
        viewer_item_cards::Painter painter = card.painter();
        painter.draw_card_with_jobs(nullptr, now, card.motion, false);
        const int title_y = now.title_bar.y + 2;
        draw_word(card.canvas, card.draw, 19, title_y, card.draw.word(viewer_words::fitting_room), false);
        viewer_shop_cards::category(lower, card.canvas, card.hits, 112, title_y);
        copy_unit();
        jobs_page::draw_table(card.canvas, shown.upper, card.motion);
        jobs_page::ListPanel(card.canvas, card.hits, rows, card.motion).draw();
        copy_words_in_panel();
        painter.draw_description_under_jobs(shown.upper, lower, card.motion, description_place(lower));
        if (is_buying) {
            viewer_shop_cards::quantity_beside_jobs(lower, card.canvas, card.hits, card.draw);
        }
    }

private:
    static constexpr const viewer_list_with_jobs::Places& closed_places = FittingRows::closed_places;
    static constexpr int full_light = 256;

    const CardWithJobs& card;
    const ListShown& shown;
    const uint32_t* lower;
    bool is_buying;
    Canvas closed; // the page without the table
    FittingRows rows;
    int description_y = 0;
    viewer_list_with_jobs::Places now;

    // The line between the rows and the description on the page without the table.
    int find_description_line() const {
        constexpr int line_x = 16;
        for (int y = closed_places.row_y; y < closed_places.rows_end_y; ++y) {
            if (closed[static_cast<size_t>(y * width + line_x)] == rule_colour) {
                return y;
            }
        }
        return closed_places.rows_end_y;
    }

    void set_rows() {
        // The line may cover the last row's lowest, empty line.
        const int rows_shown = (description_y + 1 - closed_places.row_y) / closed_places.row_step;
        const StockWindow closed_rows(shown.lower, shown.total_y, rows_shown);
        rows.set_rows(closed_rows.native, closed_rows.selected);
        rows.set_closed_page(closed_rows.first, rows_shown);
        if (is_buying) {
            rows.keep_chosen_row_above_quantity(closed_rows.native, closed_rows.selected);
        }
    }

    void copy_unit() {
        constexpr Rect unit_area{228, 45, 143, 134};
        copy_from_closed_page(unit_area, now.panel.y - closed_places.panel.y,
                              viewer_fitting_room::info_light(shown.upper),
                              [&](size_t place) { return closed[place] == card.paper_with_card[place]; });
    }

    // They are gone before the rows need their place.
    void copy_words_in_panel() {
        constexpr int x = closed_places.panel.x + 4;
        constexpr int words_width = closed_places.panel.w - 8;
        const int light = card.motion.early(full_light, -2 * full_light);
        const auto is_panel = [&](size_t place) {
            return closed[place] == FittingRows::colours.panel;
        };
        copy_from_closed_page({x, item_worn_y, words_width, closed_places.heading_band.y - item_worn_y},
                              now.panel.y - closed_places.panel.y, light, is_panel);
        const int rows_down = now.rows_end_y - rows.places.rows_end_y;
        const int end_y =
            std::min(closed_places.panel.y + closed_places.panel.h - 3, now.panel.y + now.panel.h - 3 - rows_down);
        copy_from_closed_page({x, description_y, words_width, end_y - description_y}, rows_down, light, is_panel);
    }

    // The letters, numbers and lines of a part of the page without the table, but not its background.
    template <class IsBackground>
    void copy_from_closed_page(Rect area, int rows_down, int light, IsBackground is_background) {
        viewer_list_with_jobs::draw_with_light(card.canvas, light, full_light, [&] {
            for (int y = area.y; y < area.y + area.h; ++y) {
                for (int x = area.x; x < area.x + area.w; ++x) {
                    const size_t from = static_cast<size_t>(y * width + x);
                    if (!is_background(from)) {
                        card.canvas[static_cast<size_t>((y + rows_down) * width + x)] = closed[from];
                    }
                }
            }
        });
    }
};

// The page Item Info. While the jobs table is open the game has no unit, but it goes on choosing items: then
// `last_known` is the unit from before.
struct InfoShown {
    const Tracker& tracker;
    const Tracker& last_known;
    bool is_unit_known;
    const uint32_t* upper;
    const uint32_t* lower;
    const uint8_t* ram;
};

inline std::string name_of_chosen(const InfoShown& shown) {
    if (shown.is_unit_known) {
        return shown.last_known.shown.name;
    }
    const viewer_shop::Ram memory{shown.ram};
    const auto& text = shown.last_known.text;
    const int item = static_cast<int>(memory.u32(viewer_shop::selected_item_addr));
    char name[viewer_shop::name_cap]{};
    viewer_shop::decode(memory, text.charset, text.item_names, item, name, viewer_shop::name_cap);
    return name;
}

// The words of the list's description. The game's memory has them too, but only while it has loaded them.
inline void copy_description_of_list(const CardWithJobs& card, int y, bool has_effect_line) {
    constexpr int x = 190, text_width = 175, end_y = 176;
    if (card.list_picture.empty()) {
        return;
    }
    const uint32_t* list = card.list_picture.data();
    viewer_item_cards::Painter painter{card.canvas, card.hits, nullptr};
    for (const auto& piece : description_pieces(list, find_total_y(list), text_width, has_effect_line)) {
        const int line_y = y + description_step * piece.line;
        if (line_y + description_step <= end_y) {
            painter.draw_letters(list, piece.source, x + piece.x, line_y, false);
        }
    }
}

inline void draw_info_without_jobs(const CardWithJobs& card, const InfoShown& shown) {
    Canvas& canvas = card.canvas;
    const DrawData& draw = card.draw;
    const viewer_shop::Item& item = shown.tracker.shown;
    draw_word(canvas, draw, 19, 48, draw.word(viewer_words::item_info));
    draw_panel(canvas, 13, 67, 175, 109);
    draw_word(canvas, draw, 20, 68, draw.word(viewer_words::abilities), false);
    draw_abilities_of_item(shown.lower, canvas, card.hits);
    if (!shown.is_unit_known) {
        return;
    }
    if (!item.ability_count) {
        draw_word(canvas, draw, 19, 88, viewer_shop_cards::teaches_none(draw, true), false);
    }
    int y = 68;
    draw_word(canvas, draw, 195, 48, item.name);
    draw_values_of_item(canvas, draw, shown.tracker, 188, y);
    copy_description_of_list(card, y, item.effect != 0);
}

inline void draw_info_beside_jobs(const CardWithJobs& card, const InfoShown& shown) {
    const auto draw_icon = [&](int to_x, int to_y) {
        viewer_shop_cards::copy_chosen_icon(card.list_picture, card.canvas, card.draw, to_x, to_y);
    };
    viewer_item_ability_panel::Panel panel(card.canvas, card.hits, card.draw.assets,
                                           viewer_item_ability_panel::on_tall_card);
    panel.draw(name_of_chosen(shown), shown.lower, draw_icon, viewer_shop_cards::teaches_none(card.draw, true));
}

inline void draw_info_page(const CardWithJobs& card, const InfoShown& shown) {
    namespace jobs_page = viewer_list_with_jobs;
    const jobs_page::Motion& motion = card.motion;
    const jobs_page::Places now = jobs_page::between(FittingRows::closed_places, motion);
    viewer_item_cards::Painter painter = card.painter();
    if (motion.is_closed()) {
        card.canvas = card.paper_with_card;
    } else {
        card.canvas = card.paper;
        painter.draw_card_with_jobs(nullptr, now, motion, false);
    }
    if (shown.is_unit_known || !motion.is_closed()) {
        draw_title_bar(card.canvas, card.draw, shown.last_known, now.title_bar.y + 2);
    } else {
        draw_word(card.canvas, card.draw, 19, 23, card.draw.word(viewer_words::fitting_room), false);
    }
    jobs_page::draw_with_light(card.canvas, motion.light_of_page_without_table(), motion.full_page_light, [&] {
        jobs_page::draw_moved_down(card.canvas, card.hits, now.panel.y - FittingRows::closed_places.panel.y,
                                   [&] { draw_info_without_jobs(card, shown); });
    });
    if (motion.is_closed()) {
        return;
    }
    card.hits.pieces.clear();
    jobs_page::draw_table(card.canvas, shown.upper, motion);
    if (motion.has_full_height()) {
        jobs_page::draw_with_table_light(card.canvas, shown.upper, [&] { draw_info_beside_jobs(card, shown); });
    }
    if (!motion.is_open()) {
        card.hits.pieces.clear();
    }
    const uint32_t* list = card.list_picture.empty() ? nullptr : card.list_picture.data();
    painter.draw_description_under_jobs(shown.upper, list, motion, description_place(list ? list : shown.lower));
}

} // namespace viewer_fitting_cards
