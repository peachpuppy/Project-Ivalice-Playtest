#pragma once
// The page of Buy and Sell: a narrow list of four items on the left, and one place on the right for what belongs to the
// chosen item (approved by the owner, 2026-12-23). L changes only the right part, from the item's values to the jobs
// table. R changes only the left part, from the list to the item's abilities. The card never changes its size.
// This file draws the parts. dev_shop_card_state.hpp decides which of them stand on the page.
#include "dev_item_ability_panel.hpp"
#include "dev_jobs_table.hpp"
#include "dev_list_with_jobs.hpp"
#include "dev_money_line.hpp"
#include "dev_shop_cards.hpp"
#include "dev_text_flow.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace viewer_shop_list_page {

namespace jobs_page = viewer_list_with_jobs;
namespace cards = viewer_shop_cards;
using viewer_clan::DrawData;
using viewer_clan::Layout;
using viewer_clan::Rect;
using viewer_shop::Item;
using Canvas = std::vector<uint32_t>;
using Screen = const uint32_t*; // one DS screen

inline const jobs_page::Motion open_page = jobs_page::Motion::with_open_table(); // the parts stand still
constexpr Rect card = jobs_page::open.card;
constexpr Rect title_bar = jobs_page::open.title_bar;
constexpr uint32_t title_red = 0x813e2c;
constexpr uint32_t line_brown = 0xc39f66;

// The row of buttons, with the party's money before the button of A.
constexpr int buttons_y = 195;
constexpr int shoulders_x = 10;
constexpr int action_x = 267;
constexpr int back_x = 332;
constexpr int money_end_x = 257;

// The values of the chosen item, where the jobs table stands after L.
namespace values {
constexpr int icon_x = 127;
constexpr int name_x = 146;
constexpr int name_y = 30;
constexpr Rect line{126, 47, 246, 1};
constexpr int text_x = 128;
constexpr int end_x = 370;
constexpr int stats_y = 50;
constexpr int stat_step = 13;
constexpr int first_column_end_x = 199;
constexpr int second_column_x = 299;
constexpr int abilities_y = 81; // of the heading, unless more than two rows of values stand over it
constexpr int gap_over_abilities = 3;
constexpr int ability_step = 16;
constexpr int job_end_x = 344;
constexpr int points_x = 347;
constexpr int points_title_end_x = 368;

constexpr int stat_rows(int stat_count) { return (stat_count + 1) / 2; }
constexpr int heading_y(int stat_count) {
    return std::max(abilities_y, stats_y + stat_step * stat_rows(stat_count) + gap_over_abilities);
}
} // namespace values

inline void draw_card(Canvas& canvas, const DrawData& draw, const char* title) {
    viewer_clan::card(canvas, card.x, card.y, card.w, card.h);
    viewer_clan::rounded(canvas, title_bar.x, title_bar.y, title_bar.w, title_bar.h, 4, title_red);
    cards::text(canvas, draw, title_bar.x + 5, title_bar.y + 2, title);
}

// The strip of categories begins where "Buy" and "Sell" leave it room; longer words push it to the right.
inline int categories_x(const DrawData& draw, const char* verb) {
    constexpr int usual_x = 44;
    constexpr int gap = 6; // the strip's arrow begins two columns further right
    return std::max(usual_x, title_bar.x + 5 + cards::advance(draw, verb) + gap);
}

// The two columns of values. A long word moves the end of the first or the beginning of the second.
inline cards::StatColumns stat_columns(const DrawData& draw, const Item& item) {
    std::array<int, 2> widest{};
    int shown = 0;
    for (int stat = 0; stat < viewer_shop::stat_count; ++stat) {
        const int value = item.stat[static_cast<size_t>(stat)];
        if (value != 0) {
            int& column = widest[static_cast<size_t>(shown++ % 2)];
            column = std::max(column, cards::advance(draw, cards::stat_word(draw, stat)) + cards::stat_word_gap +
                                          cards::advance(draw, "+" + std::to_string(value)));
        }
    }
    return {std::max(values::first_column_end_x, values::text_x + widest[0]),
            std::min(values::second_column_x, values::end_x - widest[1])};
}

inline void draw_stats(Canvas& canvas, const DrawData& draw, const Item& item) {
    const cards::StatColumns columns = stat_columns(draw, item);
    int shown = 0;
    for (int stat = 0; stat < viewer_shop::stat_count; ++stat) {
        const int value = item.stat[static_cast<size_t>(stat)];
        if (value == 0) {
            continue;
        }
        const bool is_second = shown % 2 != 0;
        const int y = values::stats_y + values::stat_step * (shown / 2);
        const std::string number = "+" + std::to_string(value);
        cards::text(canvas, draw, is_second ? columns.second : values::text_x, y, cards::stat_word(draw, stat), true);
        cards::text(canvas, draw, (is_second ? values::end_x : columns.first) - cards::advance(draw, number), y, number,
                    true);
        ++shown;
    }
}

// `upper` is the DS page of the item: its signs of the abilities and their AP are copied.
inline void draw_abilities(Canvas& canvas, Screen upper, const DrawData& draw, const Item& item) {
    constexpr int ds_first_row = 96;
    constexpr int ds_row_step = 32;
    constexpr uint32_t ds_ground = 0x10baaa;
    const int heading_y = values::heading_y(cards::stat_count(item));
    if (item.ability_count == 0) {
        if (item.ok && !item.plain) {
            cards::text(canvas, draw, values::text_x, heading_y, cards::teaches_none(draw, false), true);
        }
        return;
    }
    const char* points = draw.word(viewer_words::ap);
    cards::text(canvas, draw, values::text_x, heading_y, draw.word(viewer_words::abilities), true);
    cards::text(canvas, draw, values::points_title_end_x - cards::advance(draw, points), heading_y, points, true);
    if (!viewer_shop::item_top(upper)) {
        return;
    }
    for (int ability = 0; ability < item.ability_count; ++ability) {
        const size_t i = static_cast<size_t>(ability);
        const int ds_y = ds_first_row + ds_row_step * ability;
        const int y = heading_y + values::ability_step * (ability + 1);
        const char* job = item.job_name[i].data();
        cards::ink(upper, canvas, {24, ds_y, 15, 13}, values::icon_x, y,
                   [](uint32_t pixel) { return pixel != ds_ground; });
        cards::text(canvas, draw, values::name_x, y, item.ability_name[i].data(), true);
        cards::text(canvas, draw, values::job_end_x - cards::advance(draw, job), y, job, true);
        cards::paper_ap(upper, canvas, draw, ds_y, values::points_x, y);
    }
}

// `chosen_row` of the DS list has the item's picture; -1: it cannot be seen.
inline void draw_values(Canvas& canvas, Screen upper, Screen list, int chosen_row, const DrawData& draw,
                        const Item& item) {
    if (chosen_row >= 0) {
        const int ds_y = viewer_shop::list_icon_y + viewer_shop::list_row_h * chosen_row;
        cards::stock_icon(list, canvas, *draw.assets, ds_y, values::icon_x, values::name_y);
        if (!item.name[0]) {
            cards::ink(list, canvas, {29, ds_y, 117, 16}, values::name_x, values::name_y, cards::lettering);
        }
    }
    cards::text(canvas, draw, values::name_x, values::name_y, item.name, true);
    viewer_clan::band(canvas, values::line.x, values::line.y, values::line.w, values::line.h, line_brown);
    draw_stats(canvas, draw, item);
    draw_abilities(canvas, upper, draw, item);
}

// The right part goes and comes with the light of the DS upper screen: first the one page fades out, then the other in.
inline void draw_right_part(Canvas& canvas, Screen upper, Screen list, int chosen_row, const DrawData& draw,
                            const Item& item, bool has_values) {
    constexpr int full_light = 256;
    const int light = has_values ? viewer_shop::item_top_light(upper) : 0;
    const Canvas item_page = viewer_shop::item_top_at_full_light(upper, light);
    jobs_page::draw_with_light(canvas, light, full_light,
                               [&] { draw_values(canvas, item_page.data(), list, chosen_row, draw, item); });
    jobs_page::draw_table(canvas, upper, open_page);
}

// The last `rows_covered` of the four rows lie under the box that asks how many: the chosen one stands above it.
inline void draw_list(Canvas& canvas, Layout& hits, cards::StockRows& rows, int row_count, int chosen_row,
                      int rows_covered) {
    const int rows_seen = jobs_page::list_rows - rows_covered;
    rows.set_rows(row_count, chosen_row);
    rows.open_first_row = std::clamp(chosen_row - rows_seen + 1, 0, std::max(0, row_count - rows_seen));
    jobs_page::ListPanel(canvas, hits, rows, open_page).draw();
}

// "Broadsword (2-H) / * Earth" takes two lines under the list.
inline void draw_kind(Canvas& canvas, Screen list, const Item& item, const cards::Description& description) {
    const Rect& line = description.lines[0];
    const int columns = jobs_page::columns_of_kind(list, line, cards::lettering);
    const auto draw_columns = [&](int first, int end, int y) {
        cards::paper_line(list, canvas, {line.x + first, line.y, end - first, line.h}, jobs_page::kind_x, y,
                          item.element != 0, false, description.lift[0]);
    };
    draw_columns(0, columns, jobs_page::description_y);
    if (columns < line.w) {
        draw_columns(columns, line.w, jobs_page::description_y + jobs_page::description_step);
    }
}

// The lines beside the kind are the game's own ones. There is room for three; where the game has more, the words move
// together.
inline std::vector<viewer_text_flow::Piece> text_beside_kind(Screen list, const Item& item,
                                                            const cards::Description& description) {
    constexpr int whole_ds_line = 245;
    constexpr int lines_that_fit = 3;
    const int first_line = viewer_text_flow::first_text_line(item.effect != 0);
    std::vector<Rect> lines; // without the lines that are drawn with their signs: they are empty here
    for (int line = 0; line < description.count; ++line) {
        lines.push_back(line < first_line ? Rect{} : description.lines[static_cast<size_t>(line)]);
    }
    const bool has_room = description.count - 1 <= lines_that_fit;
    return viewer_text_flow::flow(list, lines, whole_ds_line, has_room ? viewer_text_flow::lines_as_on_ds : first_line,
                                  cards::lettering);
}

// Under both parts: what kind of item it is under the list, and the other lines of its description beside that.
inline void draw_description(Canvas& canvas, Screen list, const Item& item, const cards::Description& description) {
    viewer_clan::band(canvas, 13, jobs_page::description_line_y, 358, 1, line_brown);
    if (description.count == 0) {
        return;
    }
    draw_kind(canvas, list, item, description);
    int y = jobs_page::description_y;
    if (item.effect != 0 && description.count > 1) {
        cards::paper_line(list, canvas, description.lines[1], jobs_page::description_x, y, false, true,
                          description.lift[1]);
        y += jobs_page::description_step;
    }
    for (const viewer_text_flow::Piece& piece : text_beside_kind(list, item, description)) {
        cards::paper_line(list, canvas, piece.source, jobs_page::description_x + piece.x,
                          y + jobs_page::description_step * piece.line, false, false, description.lift_of(piece));
    }
}

// The button of L and R is as long as its word: from here on the row is free.
inline int shoulders_end_x(Screen list, bool is_english) {
    constexpr int english_width = 94;
    constexpr int keys_width = 45;
    constexpr int shortest_word = 8;
    const int word = is_english ? 0 : cards::word_width(list, 34, 178, 12, cards::lettering);
    return shoulders_x + (word > shortest_word ? word + keys_width : english_width);
}

inline void draw_money(Canvas& canvas, const DrawData& draw, const viewer_money::Money& money, int first_free_x) {
    const viewer_money::Line line = viewer_money::line_that_fits(draw, money, false, money_end_x - first_free_x);
    viewer_money::draw_line(canvas, draw, money, line, money_end_x - line.width, buttons_y);
}

} // namespace viewer_shop_list_page
