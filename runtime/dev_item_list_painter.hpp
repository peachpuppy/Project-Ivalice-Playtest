#pragma once
// Draws the parts of the Item List's page from the DS screens onto our wide card. Letters, pictures and signs are here;
// the larger parts are in the files named in the class. dev_item_cards.hpp decides which of them the page shows.
#include "dev_item_kind_bar.hpp"
#include "dev_item_list_memory.hpp"
#include "dev_item_list_screen.hpp"
#include "dev_list_with_jobs.hpp"
#include "dev_prompt_motion.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace viewer_item_cards {

struct Painter {
    Canvas& canvas;
    viewer_clan::Layout& hits;
    const viewer_law::Assets* assets;
    static constexpr uint32_t brown = 0x563323, gold = 0xffe5a6;

    void draw_text(int x, int y, const std::string& words, bool is_light = false) {
        viewer_clan::label(canvas, {assets}, x, y, words, is_light ? 0x452620 : 0xf1d798,
                           is_light ? 0x793b29 : 0xd5b576, is_light ? gold : brown);
    }

    const char* word(viewer_words::Word word) const { return viewer_clan::DrawData{assets}.word(word); }

    std::string stat_text(int index, const char* sign, int value) const {
        return std::string(viewer_shop_cards::stat_word({assets}, index)) + sign + std::to_string(value);
    }

    // A heading over a column of numbers: English at its fixed place, other words with the same right end.
    void draw_number_heading(int english_x, viewer_words::Word word) {
        const viewer_clan::DrawData draw{assets};
        draw_text(english_x + viewer_shop_cards::advance(draw, viewer_words::places[word].english) -
                      viewer_shop_cards::advance(draw, draw.word(word)),
                  51, draw.word(word), true);
    }

    void draw_rule(int x, int y, int line_width) {
        viewer_clan::band(canvas, x, y, line_width, 1, 0xc39f66);
        viewer_clan::band(canvas, x, y + 1, line_width, 1, 0xf2dca1);
    }

    // Preserve original stylus semantics throughout a wider or taller hit.
    void map_touch(Rect ds_area, int x, int y, int area_width, int area_height) {
        if (ds_area.w <= 0 || ds_area.h <= 0) {
            return;
        }
        for (int down = 0; down < area_height; down += ds_area.h) {
            for (int right = 0; right < area_width; right += ds_area.w) {
                hits.map({ds_area.x, ds_area.y, std::min(ds_area.w, area_width - right),
                          std::min(ds_area.h, area_height - down)},
                         x + right, y + down);
            }
        }
    }

    template <class ColourFor>
    void copy_colours(Screen screen, Rect from, int to_x, int to_y, ColourFor colour_for) {
        for (int row = 0; row < from.h; ++row) {
            for (int column = 0; column < from.w; ++column) {
                const int colour = colour_for(pixel_at(screen, from.x + column, from.y + row));
                if (colour >= 0) {
                    picture_limits::set_page_pixel(canvas, to_x + column, to_y + row, static_cast<uint32_t>(colour));
                }
            }
        }
    }

    void draw_letters(Screen screen, Rect from, int x, int y, bool is_light) {
        copy_colours(screen, from, x, y, [=](uint32_t pixel) -> int {
            if (pixel == dark_outline || pixel == 0x001c2c) {
                return is_light ? 0x623a2e : 0xdcc08a;
            }
            if (pixel == light_letter || pixel == 0xcff7f7) {
                return is_light ? gold : brown;
            }
            if (pixel == 0x1c1400) {
                return is_light ? 0x4a1c08 : 0xdcc08a;
            }
            if (pixel == 0xcf7900) {
                return is_light ? 0xffa61c : brown;
            }
            return -1;
        });
    }

    // An item's name in the list: the accent on a capital letter stands two rows above the line.
    void draw_name(Screen screen, int row_y, int name_width, int x, int y, bool is_light) {
        draw_letters(screen, {46, row_y - 2, name_width, 18}, x, y - 2, is_light);
    }

    // The list has blue ground behind an item's picture. Only blue that is connected with the picture's border is
    // ground: blue inside an outline, as in a bottle, belongs to the picture.
    static bool is_list_ground(uint32_t pixel) {
        const int red = static_cast<int>(pixel >> 16 & 255);
        const int green = static_cast<int>(pixel >> 8 & 255);
        const int blue = static_cast<int>(pixel & 255);
        return blue > red + 40 && blue > green + 9 && red >= 32 && green >= 43 && blue >= 110;
    }

    // Copies the picture of an item from the row of the list that begins on `row_y`. The picture is 16 pixels high and
    // begins there in English, but one row higher in French and Spanish, so 17 rows are looked at.
    void draw_icon(Screen lower_screen, int source_x, int row_y, int to_x, int to_y) {
        constexpr int columns = 16, rows = 17;
        const int source_y = row_y - 1;
        std::array<bool, columns * rows> is_ground{};
        std::vector<int> to_visit;
        const auto visit = [&](int column, int row) {
            if (column < 0 || column >= columns || row < 0 || row >= rows) {
                return;
            }
            const int place = row * columns + column;
            if (!is_ground[place] && is_list_ground(pixel_at(lower_screen, source_x + column, source_y + row))) {
                is_ground[place] = true;
                to_visit.push_back(place);
            }
        };
        for (int column = 0; column < columns; ++column) {
            visit(column, 0);
            visit(column, rows - 1);
        }
        for (int row = 0; row < rows; ++row) {
            visit(0, row);
            visit(columns - 1, row);
        }
        while (!to_visit.empty()) {
            const int column = to_visit.back() % columns, row = to_visit.back() / columns;
            to_visit.pop_back();
            visit(column - 1, row);
            visit(column + 1, row);
            visit(column, row - 1);
            visit(column, row + 1);
        }
        for (int place = 0; place < columns * rows; ++place) {
            const int column = place % columns, row = place / columns;
            if (!is_ground[place]) {
                picture_limits::set_page_pixel(canvas, to_x + column, to_y - 1 + row,
                                               pixel_at(lower_screen, source_x + column, source_y + row));
            }
        }
    }

    // The Help button at the right end of the footer. It is as wide as its word: "Informations" in French is 35 columns
    // longer than "Help". The right end stays where it is.
    struct HelpButton {
        static constexpr int ds_x = 167; // the round (Y)
        int ds_columns = 36;             // the button and the word "Help"
        int x = 302;
        int width = 68;
    };

    static constexpr Rect ds_info_button{2, 178, 76, 12}; // "Item Info" with the round L and R, in English

    static constexpr int card_end_y = 179;
    static constexpr int no_room = viewer_clan::height; // when some of the words did not fit

    // is_sign tells the colours of a sign from the ground, which is not the same on every DS page.
    using IsSign = bool (*)(uint32_t);

    void draw_sign(Screen screen, Rect from, int x, int y, IsSign is_sign = viewer_element_sign::is_sign) {
        copy_colours(screen, from, x, y, [is_sign](uint32_t pixel) {
            return is_sign(pixel) && !is_letter(pixel) ? static_cast<int>(pixel) : -1;
        });
    }

    // The first line, "Broadsword (2-H) / * Earth": the sign stands in the only wide space between two words.
    void draw_sign_between_words(Screen screen, Rect line, int x, int y,
                                 IsSign is_sign = viewer_element_sign::is_sign) {
        int last_letter = -1;
        for (int column = 0; column < line.w; ++column) {
            if (!has_pixel(screen, {line.x + column, line.y, 1, line.h - 1}, is_letter)) {
                continue;
            }
            const int first = last_letter + 1, columns = column - first;
            if (last_letter >= 0 && columns > viewer_element_sign::widest_word_space) {
                draw_sign(screen, {line.x + first, line.y, columns, line.h}, x + first, y, is_sign);
            }
            last_letter = column;
        }
    }

    // Where the parts of the description stand on the card. An item with much to say, for example Excalibur in French,
    // gets the narrow rows: with the usual ones its values would find no room.
    struct DescriptionRows {
        int kind_y;
        int kind_step; // to the second line of a long kind
        int rule_y;
        int text_y;
        int line_step;
        int values_gap;
    };

    static constexpr DescriptionRows usual_rows{65, 13, 81, 85, 14, 3};
    static constexpr DescriptionRows narrow_rows{60, 12, 75, 76, 13, 0};

    static int count_stats(const viewer_shop::Item& item) {
        return item.ok ? static_cast<int>(
                             std::count_if(item.stat.begin(), item.stat.end(), [](int value) { return value != 0; }))
                       : 0;
    }

    // Where the DS list has the description of the chosen item.
    struct DescriptionPlace {
        Rect kind;
        Rect text;
        int line_step;
        bool has_moving_lines; // they stand up to two rows higher or lower in some languages
        IsSign is_sign;
    };

    static constexpr DescriptionPlace in_item_list{
        {4, 113, 246, 15}, {6, 130, 246, 42}, 14, true, viewer_element_sign::is_sign};

    // dev_item_list_parts.hpp
    void draw_header(Screen screen, bool with_arrows = true);
    void copy_kind_bar_parts(Screen screen, const viewer_kind_bar::KindBar& kinds, int first_x, int end_x, int shift);
    static HelpButton find_help_button(Screen lower_screen);
    static int find_info_button_width(Screen screen);
    static bool has_button(Screen screen, bool is_help);
    void draw_button(Screen screen, bool is_help);
    void draw_footer(Screen screen, bool with_help);
    void draw_rows(Screen screen);
    void draw_scroll_bar(Screen screen);
    void draw_item_summary(Screen lower, const viewer_shop::Item& item);
    void draw_chosen_item_or_rows(Screen list_screen, const viewer_shop::Item& item);
    void draw_abilities(Screen screen, const viewer_shop::Item& item);
    void draw_abilities_beside_jobs(Screen list_screen, Screen item_info, const viewer_shop::Item& item);

    // dev_item_list_description.hpp
    struct Word {
        int first_x = -1; // -1: there is none
        int last_x = -1;
    };

    static int find_line_cut(Screen screen, Rect area);
    static Word find_word(Screen screen, Rect line, int from_x, bool (*is_ink)(uint32_t));
    // Returns the row after the last line, or no_room.
    int draw_wrapped(Screen screen, Rect area, int left, int y, int right, bool has_sign = false, int line_step = 14);
    int draw_kind(Screen lower, const DescriptionRows& rows);
    void draw_description(Screen lower, const viewer_shop::Item& item);
    void draw_description(Screen lower, const viewer_shop::Item& item, const DescriptionRows& rows);
    DescriptionRows rows_for(Screen lower, const viewer_shop::Item& item);
    static DescriptionRows rows_between(const DescriptionRows& final_rows, int part);
    bool draw_words_and_values(Screen lower, const viewer_shop::Item& item, const DescriptionRows& rows);

    // dev_item_list_message.hpp
    void draw_message(Screen lower, Rect box, Page page, int cursor = -1, int size = viewer_prompt::full,
                      bool is_empty = false, bool is_page_dimmed = true);
    static constexpr int pointer_width = 14; // before an answer
    void dim_page(int size);
    void draw_question(Screen lower, Rect box, Rect card, int cursor);
    void draw_answer(Screen lower, Rect answer, int pointer_y, int x, int y, bool is_chosen);

    // dev_item_list_with_jobs.hpp
    void draw_list_with_jobs(Screen upper, Screen list_screen, const viewer_shop::Item& item,
                             const viewer_list_with_jobs::Motion& motion);
    void draw_info_with_jobs(Screen upper, Screen list_screen, Screen item_info, Screen lower,
                             const viewer_shop::Item& item, const viewer_list_with_jobs::Motion& motion);
    void draw_card_with_jobs(Screen list_screen, const viewer_list_with_jobs::Places& now,
                             const viewer_list_with_jobs::Motion& motion, bool with_arrows);
    void draw_description_under_jobs(Screen upper, Screen list_screen, const viewer_list_with_jobs::Motion& motion,
                                     const DescriptionPlace& ds_place = in_item_list);
    void copy_description_under_jobs(Screen list_screen, const DescriptionPlace& ds_place);
};

} // namespace viewer_item_cards
