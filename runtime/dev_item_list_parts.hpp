#pragma once
// The parts of the Item List's page: the heading with the categories, the rows, the buttons, and the page Item Info.
#include "dev_item_ability_panel.hpp"
#include "dev_item_list_painter.hpp"
#include "dev_scroll_bar.hpp"

namespace viewer_item_cards {

// On the DS, left and right change the kind of item only in the list. While Item Info is open they do nothing, so
// the two arrows are left out of our heading there.
inline void Painter::draw_header(Screen screen, bool with_arrows) {
    namespace bar = viewer_kind_bar;
    const bar::KindBar kinds(screen);
    constexpr int left_shift = 18, name_shift = 22, right_shift = 105; // from the DS columns to the card's
    draw_letters(screen, {bar::name_begin, 5, bar::name_end - bar::name_begin, 14}, bar::name_begin + name_shift, 24,
                 true);
    copy_kind_bar_parts(screen, kinds, kinds.first_icon(), bar::icons_end, right_shift);
    if (with_arrows) {
        copy_kind_bar_parts(screen, kinds, 0, bar::left_arrow_end, left_shift);
        copy_kind_bar_parts(screen, kinds, bar::right_arrow_begin, bar::ds_width, right_shift);
        map_touch({0, 2, 18, 16}, 17, 20, 24, 22);
        map_touch({236, 2, 20, 16}, 341, 20, 24, 22);
    }
    if (kinds.has_icons()) {
        const int icons_width = bar::icons_end - kinds.first_icon();
        map_touch({kinds.first_icon(), 2, icons_width, 16}, kinds.first_icon() + right_shift, 20, icons_width, 22);
    }
}

// Arrows and icons go onto the card without the game's bar behind them.
inline void Painter::copy_kind_bar_parts(Screen screen, const viewer_kind_bar::KindBar& kinds, int first_x, int end_x,
                                         int shift) {
    constexpr int card_top = 19;
    for (int y = 0; y <= viewer_kind_bar::lower_rim_row; ++y) {
        for (int x = first_x; x < end_x; ++x) {
            if (kinds.is_part(x, y)) {
                picture_limits::set_page_pixel(canvas, x + shift, card_top + y, pixel_at(screen, x, y));
            }
        }
    }
}

inline Painter::HelpButton Painter::find_help_button(Screen lower_screen) {
    constexpr Rect word{181, 177, 74, 13};
    constexpr int free_columns_behind_word = 2;
    HelpButton button;
    for (int column = word.x; column < word.x + word.w; ++column) {
        if (!has_pixel(lower_screen, {column, word.y, 1, word.h}, is_letter)) {
            continue;
        }
        const int columns = column + 1 + free_columns_behind_word - HelpButton::ds_x;
        const int more = std::max(0, columns - button.ds_columns);
        button.ds_columns += more;
        button.width += more;
        button.x -= more;
    }
    return button;
}

// The button with the round L and R. Its words are longer in other languages, and ours grows with them, but only as far
// as the game's button goes: while the page comes in, the last line of the description stands on the same rows right
// beside it.
inline int Painter::find_info_button_width(Screen screen) {
    constexpr int english_width = 76, search_end = 151, lower_rim_y = 189, widest_word_space = 6;
    const Rect& ds_button = ds_info_button;
    int last_x = ds_button.x + english_width - 1;
    int button_end = last_x;
    for (int column = last_x + 1; column < search_end; ++column) {
        if (pixel_at(screen, column, lower_rim_y) == pixel_at(screen, 60, lower_rim_y)) {
            button_end = column;
        }
    }
    for (int column = last_x + 1; column <= button_end && column - last_x <= widest_word_space; ++column) {
        if (has_pixel(screen, {column, ds_button.y, 1, ds_button.h}, is_letter)) {
            last_x = column;
        }
    }
    return last_x + 1 - ds_button.x;
}

// The round keys tell whether the button is there.
inline bool Painter::has_button(Screen screen, bool is_help) {
    constexpr uint32_t key_face = 0xffffef, key_outline = 0;
    if (is_help) {
        return pixel_at(screen, 172, 177) == key_outline && pixel_at(screen, 169, 182) == key_face &&
               pixel_at(screen, 176, 181) == key_face;
    }
    return pixel_at(screen, 4, 179) == key_face && pixel_at(screen, 20, 179) == key_face &&
           pixel_at(screen, 2, 179) == key_outline && pixel_at(screen, 18, 179) == key_outline;
}

inline void Painter::draw_button(Screen screen, bool is_help) {
    constexpr int button_y = 184;
    if (!has_button(screen, is_help)) {
        return;
    }
    Rect ds_button = ds_info_button;
    int x = 15, button_width = 97, keys_end = 32;
    if (is_help) {
        const HelpButton help = find_help_button(screen);
        ds_button = {HelpButton::ds_x, 177, help.ds_columns, 13};
        x = help.x;
        button_width = help.width;
        keys_end = 178;
    } else {
        ds_button.w = find_info_button_width(screen);
        button_width += ds_button.w - ds_info_button.w;
    }
    viewer_clan::rounded(canvas, x, button_y, button_width, 15, 6, 0x714114);
    viewer_clan::rounded(canvas, x + 1, button_y + 1, button_width - 2, 13, 5, 0xe7a634);
    for (int row = 0; row < ds_button.h; ++row) {
        for (int column = 0; column < ds_button.w; ++column) {
            const uint32_t pixel = pixel_at(screen, ds_button.x + column, ds_button.y + row);
            const bool is_key = ds_button.x + column <= keys_end &&
                                (pixel == 0 || pixel == 0xffffef || pixel == 0xaeae96 || pixel == 0x6d6d5d);
            if (is_letter(pixel) || is_key) {
                picture_limits::set_page_pixel(canvas, x + (button_width - ds_button.w) / 2 + column,
                                               button_y + 1 + row, pixel);
            }
        }
    }
    map_touch({ds_button.x, 178, ds_button.w, 12}, x, button_y, button_width, 15);
}

inline void Painter::draw_footer(Screen screen, bool with_help) {
    draw_button(screen, false);
    if (with_help) {
        draw_button(screen, true);
    } else {
        viewer_clan::clan_back_pill(screen, canvas, hits);
    }
}

inline void Painter::draw_rows(Screen screen) {
    const int panel_width = 190;
    viewer_clan::card(canvas, 12, 47, panel_width, 132);
    viewer_clan::rounded(canvas, 15, 50, panel_width - 6, 126, 3, 0xa55e40);
    draw_text(19, 51, word(viewer_words::name), true);
    draw_number_heading(102, viewer_words::worn);
    draw_number_heading(164, viewer_words::held);
    viewer_clan::band(canvas, 17, 68, panel_width - 10, 1, 0xce9363);
    for (int row = 0; row < list_rows; ++row) {
        const int ds_y = ds_row_y(row), row_y = 73 + row * 22;
        if (!has_pixel(screen, {46, ds_y, 109, 16}, is_name_letter)) {
            continue;
        }
        if (has_pixel(screen, {19, ds_y, 11, 16}, is_pointer)) {
            viewer_clan::rounded(canvas, 17, row_y - 1, panel_width - 13, 17, 2, 0xc97445);
        }
        draw_icon(screen, 30, ds_y, 19, row_y);
        draw_name(screen, ds_y, 110, 37, row_y, true);
        draw_letters(screen, {163, ds_y, 29, 16}, 127, row_y, true);
        draw_letters(screen, {199, ds_y, 29, 16}, 158, row_y, true);
        map_touch({19, ds_y, 206, 16}, 17, row_y - 1, panel_width - 15, 18);
    }
    draw_scroll_bar(screen);
}

// Only a list that is longer than its box has one.
inline void Painter::draw_scroll_bar(Screen screen) {
    constexpr uint32_t arrow = 0xf7961c, thumb = 0x00ffff, track = 0x143c55;
    constexpr int bar_x = 187, bar_y = 72;
    const Rect ds_column{234, 37, 1, 72};
    if (!has_pixel(screen, ds_column, [](uint32_t pixel) { return pixel == arrow || pixel == thumb; })) {
        return;
    }
    const Rect ds_bar{viewer_scroll_bar::left_column(screen, 43, 229), 37, 12, 73};
    copy_colours(screen, ds_bar, bar_x, bar_y, [](uint32_t pixel) -> int {
        const int red = pixel >> 16, green = (pixel >> 8) & 255, blue = pixel & 255;
        const bool is_orange = red > 160 && green > 68 && blue < 95;
        const bool is_bright_blue = red < 25 && green > 120 && blue > 175;
        return is_orange || is_bright_blue || pixel == track ? static_cast<int>(pixel) : -1;
    });
    map_touch(ds_bar, bar_x, bar_y, ds_bar.w, ds_bar.h);
}

inline void Painter::draw_item_summary(Screen lower, const viewer_shop::Item& item) {
    viewer_clan::card(canvas, 12, 47, 190, 132);
    viewer_clan::rounded(canvas, 15, 50, 184, 126, 3, 0xa55e40);
    draw_text(19, 51, word(viewer_words::item), true);
    int chosen_row = -1;
    if (lower) {
        for (int row = 0; row < list_rows; ++row) {
            if (has_pixel(lower, {19, ds_row_y(row), 11, 16}, is_pointer)) {
                chosen_row = row;
            }
        }
    }
    if (chosen_row >= 0) {
        const int ds_y = ds_row_y(chosen_row);
        draw_icon(lower, 30, ds_y, 21, 72);
        draw_name(lower, ds_y, 111, 42, 72, true);
    } else {
        draw_text(21, 72, item.name, true);
    }
    viewer_clan::band(canvas, 19, 92, 173, 1, 0xce9363);
    draw_text(19, 95, word(viewer_words::effects), true);
    int position = 0;
    for (int stat_index = 0; stat_index < viewer_shop::stat_count; ++stat_index) {
        if (item.stat[stat_index]) {
            draw_text(20 + 86 * (position % 2), 112 + 15 * (position / 2),
                      stat_text(stat_index, " +", item.stat[stat_index]), true);
            ++position;
        }
    }
}

// The left side of the page with Item Info, without the table.
inline void Painter::draw_chosen_item_or_rows(Screen list_screen, const viewer_shop::Item& item) {
    if (!list_screen || count_stats(item) > 2) {
        draw_item_summary(list_screen, item);
    } else {
        draw_rows(list_screen);
    }
}

inline void Painter::draw_abilities(Screen screen, const viewer_shop::Item& item) {
    if (count_stats(item) > 2) {
        draw_text(208, 54, item.name);
    } else {
        draw_text(208, 47, word(viewer_words::effects));
        int position = 0;
        for (int index = 0; index < viewer_shop::stat_count; ++index) {
            if (item.ok && item.stat[index]) {
                draw_text(208 + position * 81, 62, stat_text(index, " +", item.stat[index]));
                ++position;
            }
        }
    }
    draw_rule(208, 80, 154);
    draw_text(209, 82, word(viewer_words::abilities));
    for (int index = 0; index < 3; ++index) {
        const int ds_y = 64 + index * 36, row_y = 101 + index * 26;
        if (!has_pixel(screen, {124, ds_y, 107, 14}, is_letter)) {
            continue;
        }
        if (has_pixel(screen, {112, ds_y, 12, 13}, is_pointer)) {
            viewer_clan::rounded(canvas, 206, row_y - 1, 159, 25, 3, 0xeabc77);
        }
        copy_colours(screen, {124, ds_y, 119, 14}, 210, row_y,
                     [](uint32_t pixel) -> int { return is_letter(pixel) ? static_cast<int>(pixel) : -1; });
        // Value, progress and job are original pixels. AP and mastery
        // values come from the actual unit, never an inferred stat.
        copy_colours(screen, {138, ds_y + 12, 26, 12}, 208, row_y + 13, [](uint32_t pixel) -> int {
            return pixel == 0xffffef ? 0x563323 : pixel == 0x002c4d ? 0xe3c581 : -1;
        });
        if (has_pixel(screen, {138, ds_y + 12, 26, 12}, [](uint32_t pixel) { return pixel == 0xffffef; })) {
            viewer_ap_gauge::draw(canvas, screen, viewer_ap_gauge::on_item_info, ds_y + 15, 235, row_y + 16,
                                  viewer_item_ability_panel::is_panel_ground);
        }
        copy_colours(screen, {188, ds_y + 19, 65, 12}, 300, row_y + 12,
                     [](uint32_t pixel) -> int { return pixel == 0xdfcf75 ? 0x563323 : -1; });
        map_touch({113, ds_y, 137, 34}, 206, row_y - 1, 159, 26);
    }
}

// Item Info beside the jobs table: the list gives its place to the chosen item and its abilities.
inline void Painter::draw_abilities_beside_jobs(Screen list_screen, Screen item_info, const viewer_shop::Item& item) {
    viewer_item_ability_panel::Panel panel(canvas, hits, assets, viewer_item_ability_panel::on_tall_card);
    panel.draw(item.name, item_info, [&](int to_x, int to_y) {
        constexpr int ds_icon_x = 30, first_row_y = 39, row_step = 18;
        const int row = list_screen ? find_chosen_row(list_screen) : -1;
        if (row >= 0) {
            draw_icon(list_screen, ds_icon_x, first_row_y + row_step * row, to_x, to_y);
        }
    });
}

} // namespace viewer_item_cards
