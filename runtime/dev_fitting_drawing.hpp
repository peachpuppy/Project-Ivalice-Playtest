#pragma once
// What all pages of the Fitting Room are drawn with: words, lines, panels, the unit's values, the money and the buttons
// copied from the DS screen. Called by the files of the pages.
#include "dev_fitting_screen.hpp"
#include "dev_money_line.hpp"
#include "dev_picture_limits.hpp"
#include <algorithm>
#include <string>

namespace viewer_fitting_cards {

inline std::string health(int now, int max) { return std::to_string(now) + "/" + std::to_string(max); }

inline void draw_word(Canvas& canvas, const DrawData& draw, int x, int y, const std::string& words,
                      bool on_paper = true) {
    viewer_shop_cards::text(canvas, draw, x, y, words, on_paper);
}

inline void draw_word_before(Canvas& canvas, const DrawData& draw, int end_x, int y, const std::string& words,
                             bool on_paper = true) {
    draw_word(canvas, draw, end_x - viewer_shop_cards::advance(draw, words), y, words, on_paper);
}

inline void draw_rule(Canvas& canvas, int x, int y, int rule_width) {
    viewer_clan::band(canvas, x, y, rule_width, 1, rule_colour);
    viewer_clan::band(canvas, x, y + 1, rule_width, 1, 0xf2dca1);
}

inline void draw_panel(Canvas& canvas, int x, int y, int panel_width, int panel_height) {
    viewer_clan::card(canvas, x, y, panel_width, panel_height);
    viewer_clan::rounded(canvas, x + 2, y + 2, panel_width - 4, panel_height - 4, 3, panel_colour);
}

inline std::string hit_points(const DrawData& draw, const Tracker& tracker) {
    return std::string(draw.word(viewer_words::hp)) + " " + health(tracker.unit.hp, tracker.unit.max_hp);
}

inline std::string magic_points(const DrawData& draw, const Tracker& tracker) {
    return std::string(draw.word(viewer_words::mp)) + " " + health(tracker.unit.mp, tracker.unit.max_mp);
}

inline std::string level_text(const DrawData& draw, const Tracker& tracker) {
    return std::string(draw.word(viewer_words::level)) + " " + std::to_string(tracker.unit.level);
}

inline std::string experience(const DrawData& draw, const Tracker& tracker) {
    return std::string(draw.word(viewer_words::exp)) + " " + std::to_string(tracker.unit.exp);
}

// "01 Luso"
inline std::string number_and_name(const Tracker& tracker) {
    const int number = tracker.unit.unit_number;
    return (number < 10 ? "0" : "") + std::to_string(number) + " " + tracker.name;
}

inline void draw_title_bar(Canvas& canvas, const DrawData& draw, const Tracker& tracker, int y = 23) {
    constexpr int title_x = 19, level_end_x = 302, experience_end_x = 364, gap = 5, before_job = 7, usual_name_x = 106;
    const std::string title = draw.word(viewer_words::fitting_room);
    const std::string name = number_and_name(tracker), level = level_text(draw, tracker);
    const auto width_of = [&](const std::string& words) {
        return viewer_shop_cards::advance(draw, words);
    };
    draw_word(canvas, draw, title_x, y, title, false);
    const int name_and_job_width = width_of(name) + before_job + width_of(tracker.job_name);
    const int name_x = std::clamp(level_end_x - width_of(level) - name_and_job_width - gap,
                                  title_x + width_of(title) + gap, usual_name_x);
    draw_word(canvas, draw, name_x, y, name, false);
    draw_word(canvas, draw, name_x + width_of(name) + before_job, y, tracker.job_name, false);
    draw_word_before(canvas, draw, level_end_x, y, level, false);
    draw_word_before(canvas, draw, experience_end_x, y, experience(draw, tracker), false);
}

inline const viewer_shop::Item* item_worn_in(const Tracker& tracker, int slot) {
    if (slot < 0 || slot >= viewer_fitting_room::equipment_slots) {
        return nullptr;
    }
    const auto& item = tracker.equipment[slot];
    return item.id == tracker.unit.equipment[slot] && (item.id == 0 || item.ok) ? &item : nullptr;
}

inline int change_of_value(const viewer_shop::Item& tried, const viewer_shop::Item& equipped, viewer_shop::Stat stat) {
    // The unit contributes the same base to both totals. Only the one slot
    // being tried changes in the game's additive equipment calculation.
    return tried.stat[stat] - (equipped.ok ? equipped.stat[stat] : 0);
}

inline void copy_change(Canvas& canvas, const uint32_t* upper, int value, int end_x, int y) {
    // A cold snapshot can start inside comparison without the previous slot.
    // Preserve the real signed digits and their outline in that case.
    const int ds_y = viewer_fitting_room::PageDigits::row_y[value];
    constexpr uint32_t positive = 0x28d3e3, negative = 0xeb8271;
    for (int row_below = -1; row_below <= 8; ++row_below) {
        for (int x = 94; x <= 121; ++x) {
            const uint32_t pixel = px(upper, x, ds_y + row_below);
            uint32_t ink = pixel;
            if (pixel == positive) {
                ink = 0xb6ef98;
            } else if (pixel == negative) {
                ink = 0xffb188;
            } else if (pixel == 0x081828) {
                bool adjacent = false;
                for (int down = -1; down <= 1 && !adjacent; ++down) {
                    for (int across = -1; across <= 1 && !adjacent; ++across) {
                        const uint32_t neighbour = px(upper, x + across, ds_y + row_below + down);
                        adjacent = neighbour == positive || neighbour == negative;
                    }
                }
                if (!adjacent) {
                    continue;
                }
                ink = 0x563323;
            } else {
                continue;
            }
            picture_limits::set_page_pixel(canvas, end_x - 121 + x, y + 3 + row_below, ink);
        }
    }
}

inline void draw_values(Canvas& canvas, const DrawData& draw, const Tracker& tracker, int x, int y, int row_step,
                        int end_x, bool with_changes, const uint32_t* upper = nullptr,
                        const viewer_shop::Item* equipped = nullptr) {
    for (int row = 0; row < viewer_shop::stat_count; row++) {
        auto stat = viewer_fitting_room::page_stats[row];
        draw_word(canvas, draw, x, y + row * row_step, viewer_shop_cards::stat_word(draw, stat));
        const int drawn = upper ? tracker.digits.read(upper, row) : -1;
        const int value = drawn >= 0 ? drawn : tracker.value(stat);
        if (value >= 0) {
            draw_word_before(canvas, draw, end_x, y + row * row_step, std::to_string(value));
        }
        if (with_changes && tracker.shown.ok && equipped) {
            const int change = change_of_value(tracker.shown, *equipped, stat);
            if (change) {
                std::string words = (change > 0 ? "+" : "") + std::to_string(change);
                viewer_clan::label(canvas, draw, 366 - viewer_shop_cards::advance(draw, words), y + row * row_step,
                                   words, change > 0 ? 0x30603d : 0x702d1d, change > 0 ? 0x5d885b : 0x9c4a33,
                                   change > 0 ? 0xb6ef98 : 0xffb188);
            }
        } else if (with_changes && upper) {
            copy_change(canvas, upper, row, 366, y + row * row_step);
        }
    }
}

using viewer_money::Money;

// limit: the first column of the buttons. Beside the list the DS shows only TOTAL, so there the party's money goes when
// the row is too short for both; the page with the slots has room for every sum.
inline void draw_money(Canvas& canvas, const DrawData& draw, Money money, int y, int limit) {
    constexpr int first_x = 17;
    constexpr int tight_first_x = 11;
    constexpr int before_buttons = 3;
    if (money.has_total() && !viewer_money::has_room_for_both(draw, money, limit - before_buttons - tight_first_x)) {
        money.party = {};
    }
    const auto line = viewer_money::line_that_fits(draw, money, true, limit - before_buttons - first_x);
    viewer_money::draw_line(canvas, draw, money, line, line.is_tight ? tight_first_x : first_x, y);
}

inline void draw_values_of_item(Canvas& canvas, const DrawData& draw, const Tracker& tracker, int& y) {
    std::string line;
    for (auto stat : viewer_fitting_room::page_stats) {
        int value = tracker.shown.stat[stat];
        if (!value) {
            continue;
        }
        std::string next = std::string(viewer_shop_cards::stat_word(draw, stat)) + " +" + std::to_string(value);
        if (!line.empty() && viewer_shop_cards::advance(draw, line + "   " + next) > 163) {
            draw_word(canvas, draw, 190, y, line);
            y += 13;
            line.clear();
        }
        line += (line.empty() ? "" : "   ") + next;
    }
    if (!line.empty()) {
        draw_word(canvas, draw, 190, y, line);
        y += 13;
    }
}

template <class F>
inline int break_lines(const DrawData& draw, const std::string& value, int text_width, int max_lines, F use_line) {
    size_t start = 0;
    int count = 0;
    while (start < value.size() && count < max_lines) {
        size_t end = start, last_space = start;
        int used_width = 0;
        while (end < value.size()) {
            char letter = value[end];
            int glyph = draw.assets->font.index(viewer_law::codepoint(letter));
            const int advance =
                viewer_law::is_icon(letter) ? viewer_shop_cards::icon_advance : draw.assets->font.advance(glyph);
            if (used_width + advance > text_width) {
                break;
            }
            used_width += advance;
            if (letter == ' ') {
                last_space = end;
            }
            ++end;
        }
        if (end == start) {
            break;
        }
        if (end < value.size() && last_space > start) {
            end = last_space;
        }
        use_line(count++, start, end - start);
        while (end < value.size() && value[end] == ' ') {
            ++end;
        }
        start = end;
    }
    return count;
}

inline int draw_wrapped(Canvas& canvas, const DrawData& draw, const std::string& text, int x, int y, int text_width,
                        int end_y) {
    return y + 13 * break_lines(draw, text, text_width, std::max(0, (end_y - y) / 13),
                                [&](int line, size_t start, size_t length) {
                                    draw_word(canvas, draw, x, y + line * 13, text.substr(start, length));
                                });
}

inline void page_sprite(Canvas& canvas, const viewer_shop::PageArt& art, const viewer_shop::PageSprite& sprite, int x,
                        int y) {
    if (canvas.size() < static_cast<size_t>(width) * height) {
        return;
    }
    for (int row = 0; row < sprite.h; row++) {
        for (int column = 0; column < sprite.w; column++) {
            if (x + column < 0 || x + column >= width || y + row < 0 || y + row >= height) {
                continue;
            }
            const int index = art.at(sprite.tile, sprite.w, column, row);
            if (index) {
                picture_limits::set_page_pixel(canvas, x + column, y + row, art.rgb[sprite.pal * 16 + index]);
            }
        }
    }
}

// The colours of a round key: its face, its shades and its outline.
inline bool is_key_colour(uint32_t pixel) {
    return pixel == 0 || pixel == key_face || pixel == 0x6d6d5d || pixel == 0xaeae96;
}

inline void copy_button(const uint32_t* lower, Canvas& canvas, Layout& hits, Rect content, int x, int button_width) {
    viewer_shop_cards::button_body(canvas, x, buttons_y, button_width);
    viewer_shop_cards::ink(lower, canvas, content, x + 4, 186, [](uint32_t pixel) {
        return is_letter(pixel) || is_dimmed_letter(pixel) || is_key_colour(pixel);
    });
    viewer_item_cards::Painter{canvas, hits, nullptr}.map_touch(content, x, buttons_y, button_width, 16);
}

// The original Y Help badge slides in independently of the blue Item Info
// page. Resolve its live coordinates only once the full native label fits.
inline bool copy_help_button(const uint32_t* lower, Canvas& canvas, Layout& hits, Rect* place = nullptr) {
    for (int ds_x = 150; ds_x + 36 <= 256; ++ds_x) {
        if (px(lower, ds_x + 5, 178) != 0xaeae96 || px(lower, ds_x + 6, 178) != key_face ||
            px(lower, ds_x + 7, 178) != key_face || px(lower, ds_x + 8, 178) != 0xaeae96 ||
            px(lower, ds_x + 4, 177) != 0 || px(lower, ds_x + 2, 182) != key_face ||
            px(lower, ds_x + 10, 181) != key_face) {
            continue;
        }
        if (place) { // French and Spanish: the button is as long as its word
            const int ds_word_width = viewer_shop_cards::word_width(lower, ds_x + 13, 177, 13, is_letter),
                      button_width = std::max(65, ds_word_width + 27);
            if (ds_x + 13 + ds_word_width >= 255) {
                return false;
            }
            *place = {369 - button_width, buttons_y, button_width, 16};
            viewer_shop_cards::button_body(canvas, place->x, buttons_y, button_width);
            viewer_shop_cards::ink(lower, canvas, {ds_x, 177, 13, 13}, place->x + 7, 185, is_key_colour);
            viewer_shop_cards::ink(lower, canvas, {ds_x + 13, 177, ds_word_width, 13}, place->x + 20, 185, is_letter);
            viewer_item_cards::Painter{canvas, hits, nullptr}.map_touch({ds_x, 177, 13 + ds_word_width, 13}, place->x,
                                                                        buttons_y, button_width, 16);
            return true;
        }
        viewer_shop_cards::button_body(canvas, 304, buttons_y, 65);
        viewer_shop_cards::ink(lower, canvas, {ds_x, 177, 13, 13}, 318, 185, is_key_colour);
        viewer_shop_cards::ink(lower, canvas, {ds_x + 13, 177, 23, 13}, 331, 185, is_letter);
        viewer_item_cards::Painter{canvas, hits, nullptr}.map_touch({ds_x, 177, 36, 13}, 304, buttons_y, 65, 16);
        return true;
    }
    return false;
}

// light: 0 to 256
inline void dim_page(Canvas& canvas, int light) {
    for (uint32_t& pixel : canvas) {
        const unsigned red = ((pixel >> 16) & 255) * light >> 8;
        const unsigned green = ((pixel >> 8) & 255) * light >> 8;
        const unsigned blue = (pixel & 255) * light >> 8;
        pixel = (red << 16) | (green << 8) | blue;
    }
}

} // namespace viewer_fitting_cards
