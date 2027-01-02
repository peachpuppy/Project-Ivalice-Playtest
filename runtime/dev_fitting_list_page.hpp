#pragma once
// The shop's list in the Fitting Room, with the unit's values beside it and what each item would change. And the
// abilities on the page Item Info. Called by dev_fitting_cards.hpp.
#include "dev_element_sign.hpp"
#include "dev_fitting_drawing.hpp"
#include "dev_fitting_purchase.hpp"
#include "dev_item_ability_panel.hpp"
#include "dev_text_flow.hpp"
#include "dev_unit_monument.hpp"
#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace viewer_fitting_cards {

inline void copy_item_name(const uint32_t* lower, Canvas& canvas, int ds_y, int to_x, int to_y, int max_width) {
    constexpr int ds_x = 29;
    int end = 0;
    std::array<bool, 107> has_letter{};
    for (int column = 0; column < static_cast<int>(has_letter.size()); ++column) {
        for (int y = ds_y; y < ds_y + 15; ++y) {
            if (is_row_letter(px(lower, ds_x + column, y))) {
                has_letter[column] = true;
                end = column + 1;
                break;
            }
        }
    }
    if (end <= max_width) {
        viewer_shop_cards::ink(lower, canvas, {ds_x, ds_y, end, 16}, to_x, to_y, is_row_letter);
        return;
    }
    // In the narrow job-grid pane, wrap the real raster at an empty inter-word
    // column. Every inked column, including the outline, is retained.
    int split = max_width;
    const int min_split = std::max(2, end - max_width);
    for (int column = max_width - 1; column >= min_split; --column) {
        if (!has_letter[column] && !has_letter[column - 1]) {
            split = column;
            break;
        }
    }
    if (split == max_width) {
        for (int column = max_width - 1; column >= min_split; --column) {
            if (!has_letter[column]) {
                split = column;
                break;
            }
        }
    }
    viewer_shop_cards::ink(lower, canvas, {ds_x, ds_y, split, 16}, to_x, to_y, is_row_letter);
    while (split < end && !has_letter[split]) {
        ++split;
    }
    viewer_shop_cards::ink(lower, canvas, {ds_x + split, ds_y, end - split, 16}, to_x, to_y + 12, is_row_letter);
}

inline void copy_number(const uint32_t* lower, Canvas& canvas, int ds_x, int ds_width, int ds_y, int end_x, int to_y) {
    int number_width = ds_width;
    auto is_digit = [](uint32_t pixel) {
        return viewer_shop_cards::number(pixel) || pixel == 0x7d7d71;
    };
    while (number_width) {
        bool has_digit = false;
        for (int y = ds_y; y < ds_y + 16; ++y) {
            has_digit |= is_digit(px(lower, ds_x + number_width - 1, y));
        }
        if (has_digit) {
            break;
        }
        --number_width;
    }
    viewer_shop_cards::ink(lower, canvas, {ds_x, ds_y, number_width, 16}, end_x - number_width, to_y, is_digit);
}

inline void copy_scroll_bar(const uint32_t* lower, Canvas& canvas, Layout& hits, const StockWindow& rows, int x, int y,
                            int bar_height) {
    if (!rows.native || !bar_height) {
        return;
    }
    const int ds_height = 17 * rows.native;
    const auto is_bar_colour = [](uint32_t pixel) {
        return pixel == 0xffef6d || pixel == 0xf7961c || pixel == 0x552424;
    };
    bool scrollable = false;
    for (int row = 0; row < ds_height && !scrollable; ++row) {
        for (int column = 0; column < 14 && !scrollable; ++column) {
            scrollable = px(lower, 237 + column, 37 + row) == 0xf7961c;
        }
    }
    if (!scrollable) {
        return;
    }
    // The arrows keep their original pixel sizes; compress only the track.
    constexpr int arrow_height = 8;
    for (int row = 0; row < bar_height; ++row) {
        const int ds_y = 37 + (row < arrow_height ? row
                               : row >= bar_height - arrow_height
                                   ? ds_height - bar_height + row
                                   : arrow_height + (row - arrow_height) * (ds_height - 2 * arrow_height) /
                                                        (bar_height - 2 * arrow_height));
        viewer_shop_cards::ink(lower, canvas, {237, ds_y, 14, 1}, x, y + row, is_bar_colour);
        hits.map({237, ds_y, 14, 1}, x, y + row);
    }
}

// The description of the chosen item, as the DS shows it under the list, in lines of another width.
constexpr int description_step = 13;

inline std::vector<viewer_text_flow::Piece> description_pieces(const uint32_t* list, int total_y, int text_width,
                                                               bool has_effect_line) {
    constexpr int panel_end_y = 178;
    std::vector<Rect> lines;
    for (int y = total_y + 28; y + description_step <= panel_end_y; y += description_step) {
        lines.push_back({4, y, 246, description_step});
    }
    const int text_line = viewer_text_flow::first_text_line(has_effect_line) - 1; // the item's kind is not in `lines`
    constexpr int max_lines = 4; // more leave no room for the purchase window above them
    return viewer_text_flow::flow_within(list, lines, text_width, text_line, max_lines, is_letter);
}

// The kind of the item stands on the DS line above it. The longest one, French "Gant de combat (1M) / * Élément
// ténèbres", ends in column 201. This is all the room that our panel has.
constexpr int ds_kind_width = 202;

inline void copy_headings(const uint32_t* lower, Canvas& canvas, const DrawData& draw) {
    constexpr int top = viewer_fitting_purchase::heading_top;
    viewer_clan::band(canvas, 16, top, 204, 10, heading_band_colour);
    if (draw.language() != dev_game_language::Language::english) {
        viewer_shop_cards::stock_words(lower, canvas, 26, top, 168, 187, 214);
        return;
    }
    const auto is_label = [](uint32_t pixel) {
        return pixel == 0xc78665;
    };
    viewer_shop_cards::ink(lower, canvas, {15, 25, 25, 10}, 26, top, is_label);
    viewer_shop_cards::ink(lower, canvas, {146, 25, 26, 10}, 121, top, is_label);
    viewer_shop_cards::ink(lower, canvas, {174, 25, 40, 10}, 148, top, is_label);
    viewer_shop_cards::ink(lower, canvas, {216, 25, 24, 10}, 190, top, is_label);
}

// The panel of the list, and in it the line with the item worn. A capital with an accent is 15 rows high with its tail
// and its outline: just the room between the panel's border and the band with the headings.
constexpr Rect list_panel{12, 46, 213, 132};
constexpr int item_worn_y = 48;

// What the page with the list shows: the unit whose values stand beside it, and the slot that the chosen item would go
// into (-1: not known).
struct ListShown {
    const Tracker& tracker;
    bool is_unit_known;
    int slot;
    const uint32_t* upper;
    const uint32_t* lower;
    int total_y;
    // The lower screen from before the purchase window lay over the list; null while that window is closed.
    const uint32_t* covered_list = nullptr;

    const viewer_shop::Item* worn() const { return is_unit_known ? item_worn_in(tracker, slot) : nullptr; }

    const uint32_t* list() const { return covered_list ? covered_list : lower; }
};

// The item in the slot now. It may be one that is only tried on, so it is not the unit's original equipment.
inline void draw_item_worn(Canvas& canvas, const DrawData& draw, const viewer_shop::Item* worn) {
    if (!worn || !worn->ok || !worn->name[0]) {
        return;
    }
    const bool is_in_spanish = draw.language() == dev_game_language::Language::spanish;
    const auto heading = is_in_spanish ? viewer_words::worn : viewer_words::equipment;
    draw_word(canvas, draw, 18, item_worn_y, draw.word(heading), false);
    draw_word_before(canvas, draw, 218, item_worn_y, worn->name, false);
}

// Returns how many rows down to the last one with an item.
inline int draw_list_rows(Canvas& canvas, Layout& hits, const DrawData& draw, const uint32_t* list,
                          const StockWindow& rows) {
    int rows_used = 0;
    for (int row = 0; row < rows.count; ++row) {
        const int ds_y = rows.source(row);
        const int y = viewer_fitting_purchase::first_row_top + row * viewer_fitting_purchase::row_height;
        if (!has_stock_name(list, ds_y)) {
            continue;
        }
        rows_used = row + 1;
        if (rows.selected == row + rows.first) {
            viewer_clan::rounded(canvas, 15, y, 203, 16, 3, chosen_row_colour);
        }
        viewer_shop_cards::stock_icon(list, canvas, *draw.assets, ds_y, 22, y);
        viewer_shop_cards::NewItemSign::draw(list, canvas, ds_y, 22, y);
        copy_item_name(list, canvas, ds_y, 39, y, 107);
        copy_number(list, canvas, 137, 40, ds_y, 168, y);
        copy_number(list, canvas, 180, 32, ds_y, 185, y);
        copy_number(list, canvas, 212, 25, ds_y, 207, y);
        hits.map({13, ds_y, 201, 16}, 15, y);
    }
    return rows_used;
}

// The kind of the chosen item with the sign of its element, and its description under it.
inline void copy_kind_and_description(Canvas& canvas, const ListShown& shown,
                                      const std::vector<viewer_text_flow::Piece>& description, int rule_y) {
    constexpr int panel_end_y = 178, words_x = 18;
    const auto is_letter_or_sign = [](uint32_t pixel) {
        return is_letter(pixel) || viewer_element_sign::is_colour_of_a_sign(pixel);
    };
    viewer_shop_cards::ink(shown.lower, canvas, {4, shown.total_y + 11, ds_kind_width, 15}, words_x, rule_y + 1,
                           is_letter_or_sign);
    for (const auto& piece : description) {
        const int y = rule_y + 13 + description_step * piece.line;
        if (y + description_step > panel_end_y) {
            break;
        }
        viewer_shop_cards::ink(shown.lower, canvas, piece.source, words_x + piece.x, y, is_letter);
    }
}

// Keep the stat changes free. Use the gap between the two headings only if the actual words leave room.
inline bool draw_list_plate(Canvas& canvas, const DrawData& draw, int left, int right, int y) {
    constexpr int gap = 4;
    if (!draw.assets || right - left < viewer_monument::plate_w + 2 * gap) return false;
    viewer_monument::draw_plate(canvas, *draw.assets, draw.language(), (left + right - viewer_monument::plate_w) / 2, y);
    return true;
}

inline void draw_unit_beside_list(Canvas& canvas, const DrawData& draw, const ListShown& shown) {
    constexpr int x = 234, end_x = 366, first_y = 46, line_step = 12;
    const Tracker& tracker = shown.tracker;
    const std::string name = number_and_name(tracker), level = level_text(draw, tracker);
    const std::string exp = experience(draw, tracker);
    if (viewer_shop_cards::advance(draw, name) + viewer_shop_cards::advance(draw, tracker.job_name) + 4 > end_x - x) {
        constexpr int long_x = 233, long_end_x = 370;
        draw_word(canvas, draw, long_x, first_y, name);
        draw_word_before(canvas, draw, long_end_x, first_y, level);
        draw_word(canvas, draw, long_x, first_y + line_step, tracker.job_name);
        draw_word_before(canvas, draw, long_end_x, first_y + line_step, exp);
        if (!draw_list_plate(canvas, draw, long_x + viewer_shop_cards::advance(draw, tracker.job_name),
                             long_end_x - viewer_shop_cards::advance(draw, exp), first_y + line_step + 3)) {
            draw_list_plate(canvas, draw, long_x + viewer_shop_cards::advance(draw, name),
                            long_end_x - viewer_shop_cards::advance(draw, level), first_y + 3);
        }
    } else {
        draw_word(canvas, draw, x, first_y, name);
        draw_word_before(canvas, draw, end_x, first_y, tracker.job_name);
        draw_word(canvas, draw, x, first_y + line_step, level);
        draw_word_before(canvas, draw, end_x, first_y + line_step, exp);
        draw_list_plate(canvas, draw, x + viewer_shop_cards::advance(draw, level),
                        end_x - viewer_shop_cards::advance(draw, exp), first_y + line_step + 3);
    }
    draw_word(canvas, draw, x, first_y + 2 * line_step, hit_points(draw, tracker));
    draw_word_before(canvas, draw, end_x, first_y + 2 * line_step, magic_points(draw, tracker));
    draw_rule(canvas, 233, 84, 134);
    const uint32_t* values = has_item_sheet(shown.upper) ? shown.upper : nullptr;
    draw_values(canvas, draw, tracker, x, 85, 11, 328, true, values, shown.is_unit_known ? shown.slot : -1);
}

inline void draw_list_page(Canvas& canvas, Layout& hits, const DrawData& draw, const ListShown& shown) {
    namespace places = viewer_fitting_purchase;
    draw_word(canvas, draw, 19, 23, draw.word(viewer_words::fitting_room), false);
    viewer_shop_cards::category(shown.lower, canvas, hits, 112, 23);
    draw_panel(canvas, list_panel.x, list_panel.y, list_panel.w, list_panel.h);
    draw_item_worn(canvas, draw, shown.worn());
    const auto description = description_pieces(shown.lower, shown.total_y, 200, shown.tracker.shown.effect != 0);
    const int lines = viewer_text_flow::line_count(description);
    const places::Places purchase = places::places(lines);
    if (!shown.covered_list || purchase.rows) {
        copy_headings(shown.lower, canvas, draw);
    }
    // Each line of the description takes room from the rows. The rows still follow the cursor of the game.
    const int room_for_rows = places::description_end - places::first_row_top - places::line_height * (lines + 1);
    const int max_rows = shown.covered_list ? purchase.rows : std::clamp(room_for_rows / places::row_height, 1, 4);
    const StockWindow rows(shown.list(), shown.total_y, max_rows);
    const int rows_used = draw_list_rows(canvas, hits, draw, shown.list(), rows);
    int rule_y = std::min(137, places::first_row_top + places::row_height * rows_used);
    if (shown.covered_list) {
        hits.pieces.clear(); // the list and the kinds of items do not answer behind the window
        const viewer_shop_cards::PurchaseCard card{shown.lower, shown.list(), draw, places::card_shift, is_letter};
        card.draw_at(canvas, hits, purchase.card_top);
        rule_y = purchase.rule_top;
    } else {
        copy_scroll_bar(shown.lower, canvas, hits, rows, 209, places::first_row_top, rows.count * places::row_height);
    }
    draw_rule(canvas, 16, rule_y, 201);
    copy_kind_and_description(canvas, shown, description, rule_y);
    if (shown.is_unit_known) {
        draw_unit_beside_list(canvas, draw, shown);
    }
}

// The abilities on the page Item Info, as the game's panel shows them: the chosen one is marked, and each has the AP it
// takes with its meter. Rows are 26 high, the panel is 175 wide.
inline void draw_abilities_of_item(const uint32_t* lower, Canvas& canvas, Layout& hits) {
    namespace shown = viewer_item_ability_panel;
    constexpr int first_y = 83;
    constexpr int row_step = 29;
    constexpr int text_x = 19;
    constexpr int job_end_x = 182;
    constexpr Rect mark{16, -1, 169, 28};
    int y = first_y;
    for (const shown::Ability& ability : shown::read_abilities(lower, shown::on_tall_card)) {
        if (ability.is_marked) {
            viewer_clan::rounded(canvas, mark.x, y + mark.y, mark.w, mark.h, 3, shown::marked_brown);
        }
        const shown::Columns whole_name{ability.name.front().x, ability.name.back().end() - ability.name.front().x};
        shown::copy_name(canvas, lower, ability, whole_name, text_x, y);
        shown::copy_points(canvas, lower, ability, text_x, y + 17);
        shown::copy_job(canvas, lower, ability, job_end_x - ability.job.width, y + 12);
        hits.map(shown::moved_down(shown::ds::touch, ability.ds_y), mark.x, y + mark.y);
        y += row_step;
    }
}

} // namespace viewer_fitting_cards
