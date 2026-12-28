#pragma once
// The words and values of the chosen item, beside the list. The card is narrower than the DS panel, so the lines are
// broken again.
#include "dev_item_list_painter.hpp"
#include "dev_text_baseline.hpp"

namespace viewer_item_cards {

// The lines follow each other every 14 rows, but stand a row or so lower in their panel in French. A cut at fixed
// rows went through p, g and commas there, and their last row was drawn as words of its own on the next line.
// The cut with the fewest letters through it; the letters keep their rows on the card.
inline int Painter::find_line_cut(Screen screen, Rect area) {
    int best_shift = 0, fewest_letters = 1 << 30;
    for (int shift : {0, 1, -1, 2, -2}) {
        int letters_cut = 0;
        for (int y = area.y + shift; y <= area.y + area.h + shift && y < 192; y += 14) {
            for (int x = area.x; x < area.x + area.w; ++x) {
                letters_cut += is_letter(pixel_at(screen, x, y)) && is_letter(pixel_at(screen, x, y - 1));
            }
        }
        if (letters_cut < fewest_letters) {
            fewest_letters = letters_cut;
            best_shift = shift;
        }
    }
    return best_shift;
}

// The next word of a line from from_x on, with its outline: up to two empty columns may be inside.
inline Painter::Word Painter::find_word(Screen screen, Rect line, int from_x, bool (*is_ink)(uint32_t)) {
    constexpr int empty_columns_after_word = 3;
    Word word;
    for (int column = from_x; column < line.x + line.w; ++column) {
        if (has_pixel(screen, {column, line.y, 1, line.h}, is_ink)) {
            if (word.first_x < 0) {
                word.first_x = column;
            }
            word.last_x = column;
        } else if (word.first_x >= 0 && column - word.last_x >= empty_columns_after_word) {
            break;
        }
    }
    return word;
}

// The letters stay as the game has drawn them; only the line breaks are ours. A word across the screen centre is one
// column wider than in the picture the lines were approved on (dev_wide_clip.hpp). Its line may end one column later,
// so the breaks stay.
inline int Painter::draw_wrapped(Screen screen, Rect area, int left, int y, int right, bool has_sign, int line_step) {
    constexpr int ds_line_step = 14, word_space = 3, centre_x = 128;
    bool (*const is_ink)(uint32_t) = has_sign ? is_letter_or_sign : is_letter;
    const int cut = find_line_cut(screen, area);
    const int area_end = area.y + cut + area.h;
    int x = left, limit = right;
    int first_baseline = -1; // of the first line, from the top of its cut
    for (int ds_y = area.y + cut; ds_y < area_end; ds_y += ds_line_step) {
        const Rect line{area.x, ds_y, area.w, std::min(ds_line_step, area_end - ds_y)};
        const int baseline = viewer_text_baseline::find(screen, line.x, line.y, line.w, line.h);
        if (first_baseline < 0 && baseline >= 0) {
            first_baseline = baseline - ds_y;
        }
        const int lower_by = baseline < 0 ? 0 : std::clamp(first_baseline - (baseline - ds_y), -2, 2);
        for (Word word = find_word(screen, line, line.x, is_ink); word.first_x >= 0;
             word = find_word(screen, line, word.last_x + 1, is_ink)) {
            const int word_width = word.last_x - word.first_x + 1;
            const int centre_column = word.first_x <= centre_x && word.last_x >= centre_x ? 1 : 0;
            limit = std::max(limit, right + centre_column);
            if (x > left && x + word_width > limit) {
                x = left;
                y += line_step;
                limit = right + centre_column;
            }
            if (y + std::min(line.h, line_step) > card_end_y) {
                return no_room;
            }
            const Rect ds_word{word.first_x, ds_y, std::min(word_width, limit - x), line.h};
            draw_letters(screen, ds_word, x, y + cut + lower_by, false);
            if (has_sign) {
                draw_sign(screen, ds_word, x, y + cut + lower_by);
            }
            x += word_width + word_space;
        }
    }
    return y + line_step;
}

// The kind of the item, on one line or two: French "Gant de combat (1M) / * Élément ténèbres" is longer than the
// card is wide. Returns how many rows farther down the rest of the card begins.
inline int Painter::draw_kind(Screen lower, const DescriptionRows& rows) {
    constexpr int kind_x = 208, room = 161;
    const int kind_y = rows.kind_y;
    const Rect& ds_kind = in_item_list.kind;
    const int ds_rows = ds_kind.h + 1; // with the dark edge under a g
    const int columns = viewer_list_with_jobs::columns_of_kind(lower, ds_kind, is_letter, room);
    const Rect first_line{ds_kind.x, ds_kind.y, std::min(columns, room), ds_rows};
    draw_letters(lower, first_line, kind_x, kind_y, false);
    draw_sign_between_words(lower, first_line, kind_x, kind_y);
    if (columns == ds_kind.w) {
        return 0;
    }
    const int line_step = rows.kind_step;
    const Rect second_line{ds_kind.x + columns, ds_kind.y, ds_kind.w - columns, ds_rows};
    draw_letters(lower, second_line, kind_x, kind_y + line_step, false);
    draw_sign(lower, second_line, kind_x, kind_y + line_step);
    return line_step;
}

inline void Painter::draw_description(Screen lower, const viewer_shop::Item& item) {
    draw_description(lower, item, rows_for(lower, item));
}

inline void Painter::draw_description(Screen lower, const viewer_shop::Item& item, const DescriptionRows& rows) {
    const int chosen_row = find_chosen_row(lower);
    if (chosen_row >= 0) {
        const int ds_y = ds_row_y(chosen_row);
        draw_icon(lower, 30, ds_y, 208, 48);
        draw_name(lower, ds_y, 113, 228, 48, false);
    } else if (item.ok) {
        draw_text(209, 48, item.name);
    }
    draw_words_and_values(lower, item, rows);
}

inline Painter::DescriptionRows Painter::rows_for(Screen lower, const viewer_shop::Item& item) {
    const Canvas without_words = canvas;
    const bool has_room = draw_words_and_values(lower, item, usual_rows);
    canvas = without_words;
    return has_room ? usual_rows : narrow_rows;
}

// The rows on their way from the usual to the final ones. part: 0 to viewer_prompt::full.
inline Painter::DescriptionRows Painter::rows_between(const DescriptionRows& final_rows, int part) {
    const auto between = [part](int from, int to) {
        return from + (to - from) * part / viewer_prompt::full;
    };
    return {
        between(usual_rows.kind_y, final_rows.kind_y),       between(usual_rows.kind_step, final_rows.kind_step),
        between(usual_rows.rule_y, final_rows.rule_y),       between(usual_rows.text_y, final_rows.text_y),
        between(usual_rows.line_step, final_rows.line_step), between(usual_rows.values_gap, final_rows.values_gap),
    };
}

// False: not everything found room.
inline bool Painter::draw_words_and_values(Screen lower, const viewer_shop::Item& item, const DescriptionRows& rows) {
    constexpr int left = 209, right = 366, values_apart = 82;
    const int kind_down = draw_kind(lower, rows);
    draw_rule(208, rows.rule_y + kind_down, 153);
    int end = rows.text_y + kind_down;
    if (item.ok && item.effect) {
        // Effect and flavor occupy separate lines on the original page.
        // A new wrap must never attach the next sentence to "Remove Doom".
        end = draw_wrapped(lower, {6, 130, 246, 14}, left, end, right, true, rows.line_step);
        end = draw_wrapped(lower, {6, 144, 246, 28}, left, end, right, false, rows.line_step);
    } else {
        end = draw_wrapped(lower, {6, 130, 246, 42}, left, end, right, false, rows.line_step);
    }
    if (end >= no_room) {
        return false;
    }
    int index = 0;
    for (int i = 0; i < viewer_shop::stat_count; ++i) {
        if (!item.ok || !item.stat[i]) {
            continue;
        }
        const int y = end + rows.values_gap + index / 2 * rows.line_step;
        if (y + rows.line_step > card_end_y) {
            return false;
        }
        draw_text(left + index % 2 * values_apart, y, stat_text(i, " ", item.stat[i]));
        ++index;
    }
    return true;
}

} // namespace viewer_item_cards
