#pragma once
// Along the lower edge of the page: the description, and the buttons "Remove" and "Back".
#include <algorithm>
#include <array>
#include <vector>

#include "dev_bazaar_drawing.hpp"

namespace viewer_bazaar {

constexpr int max_description_lines = 3; // of 12 rows each; more do not fit beside the buttons

struct DescriptionLines {
    std::array<Rect, max_description_lines> lines{}; // on the lower screen
    int count = 0;
};

// In the lowest rows of the screen the two buttons stand beside the words.
inline bool has_letter_in_row(Screen lower, int y) {
    constexpr int first_row_with_buttons = 176;
    const bool has_buttons = y >= first_row_with_buttons;
    const int first_x = has_buttons ? 98 : 7;
    const int end_x = has_buttons ? 224 : 250;
    for (int x = first_x; x < end_x; ++x) {
        if (is_text(pixel(lower, x, y))) {
            return true;
        }
    }
    return false;
}

// Rows with letters in them make a line, an empty row ends it.
inline DescriptionLines find_description_lines(Screen lower, int end_y) {
    constexpr int first_y = 124;
    DescriptionLines found;
    bool is_in_line = false;
    for (int y = first_y; y < end_y; ++y) {
        if (!has_letter_in_row(lower, y)) {
            is_in_line = false;
            continue;
        }
        if (!is_in_line) {
            if (found.count == max_description_lines) {
                break;
            }
            found.lines[size_t(found.count++)] = {7, y, 243, 0};
            is_in_line = true;
        }
        ++found.lines[size_t(found.count - 1)].h;
    }
    return found;
}

// Only whole lines are drawn: a cut one would cut its letters. While the words move, a line is drawn as soon as it has
// cleared the buttons that it comes up between.
inline void draw_description(Painter& painter, Screen lower, bool is_moving) {
    constexpr int page_end_y = 214;
    constexpr int buttons_y = 170;
    const DescriptionLines found = find_description_lines(lower, is_moving ? 191 : 181);
    int y = found.count == max_description_lines ? 175 : 179;
    for (int i = 0; i < found.count; ++i) {
        const Rect& line = found.lines[size_t(i)];
        const bool is_between_buttons = is_moving && line.y + line.h > buttons_y;
        if (y + line.h > page_end_y || is_between_buttons) {
            break;
        }
        painter.copy(lower, line, 14, y, as_text_on_paper);
        y += line.h + 1;
    }
}

// The round badge with the letter of the pad's button, by which a button is found on the lower screen.
struct Badge {
    int x = 0;
    int y = -1;
    bool is_enabled = true;

    bool found() const { return y >= 0; }
};

// `columns`: in how many columns from `first_x` on the badge can begin.
inline Badge find_badge(Screen lower, int first_x, int columns) {
    for (int y = 169; y < 184; ++y) {
        for (int x = first_x; x < first_x + columns; ++x) {
            // Its black cap is six columns wide, with nothing black above it.
            const bool is_cap = pixel(lower, x + 3, y) == 0 && pixel(lower, x + 8, y) == 0 &&
                                pixel(lower, x + 5, y - 1) != 0;
            const uint32_t face = pixel(lower, x + 5, y + 1);
            if (is_cap && (face == ds_badge_face || face == ds_badge_face_grey)) {
                return {x, y, face == ds_badge_face};
            }
        }
    }
    return {};
}

// How many of `height` rows from `ds_y` on are on the screen.
inline int rows_on_screen(int ds_y, int height) {
    return std::min(height, 192 - ds_y);
}

// The pill of a button with its badge. What stands beside the badge is drawn by the two functions after this one.
inline void draw_pill(Painter& painter, Screen lower, const Badge& badge, int x, int width) {
    static constexpr std::array<uint32_t, 7> badge_colours{0x000000, ds_badge_face, 0xaeae96, 0x6d6d5d,
                                                           ds_badge_face_grey, 0x555549, 0x34342c};
    viewer_clan::rounded(painter.canvas, x, 188, width, 17, 6, 0x68401f);
    viewer_clan::rounded(painter.canvas, x + 1, 189, width - 2, 15, 5, badge.is_enabled ? 0xe7a634 : 0xb79556);
    painter.copy(lower, {badge.x, badge.y, 12, rows_on_screen(badge.y, 13)}, x + 3, 190, only(badge_colours));
}

// While a button is on its way in with the list, it is not drawn before its badge is seen.
inline void draw_remove_button(Painter& painter, Screen lower) {
    static constexpr std::array<uint32_t, 6> word_colours{ds_text,        ds_text_shadow,
                                                          ds_darker_text, ds_darker_text_shadow,
                                                          ds_grey_text,   ds_grey_text_shadow};
    constexpr int x = 267;
    const Badge badge = find_badge(lower, 4, 1);
    if (!badge.found()) {
        return;
    }
    draw_pill(painter, lower, badge, x, 66);
    painter.copy(lower, {18, badge.y, 44, rows_on_screen(badge.y, 13)}, x + 18, 190, only(word_colours));
    if (badge.is_enabled) {
        painter.hits.map({badge.x, badge.y, 55, rows_on_screen(badge.y, 15)}, x + 2, 189);
    }
}

// `ds_shift`: how far the button still is to the right of its place on the lower screen.
inline void draw_back_button(Painter& painter, Screen lower, int ds_shift) {
    static constexpr std::array<uint32_t, 8> arrow_colours{0xc75d24, 0x7d2c14, 0xbe6514, 0xdf7d14,
                                                           0x612c10, 0x3c1408, 0x5d3008, 0x6d3c08};
    constexpr int x = 338;
    constexpr int badge_width = 8;
    const int first_badge_x = 230 + ds_shift;
    if (first_badge_x + badge_width > 255) {
        return;
    }
    const Badge badge = find_badge(lower, first_badge_x, 2);
    if (!badge.found()) {
        return;
    }
    draw_pill(painter, lower, badge, x, 34);
    painter.copy(lower, {241, badge.y - 1, 12, rows_on_screen(badge.y - 1, 14)}, x + 17, 189, only(arrow_colours));
    if (badge.is_enabled && !ds_shift) {
        painter.hits.map({badge.x, badge.y, std::min(26, 256 - badge.x), rows_on_screen(badge.y, 15)}, x + 2, 189);
    }
}

// "Remove" as it stands on the card, down to the card's edge.
constexpr Rect remove_button_area{267, 188, 66, 26};

// On the DS the button leaves to the left and is gone after 94 of the 137 pixels of its way. Here the description
// stands on its left, so it goes down, and is gone at the same time.
inline void draw_leaving_remove_button(Painter& painter, const std::vector<uint32_t>& picture, int slide_progress) {
    constexpr int full_slide_offset = 137;
    constexpr int until_gone = 94;
    const int down = distance_left(slide_progress, full_slide_offset) * remove_button_area.h / until_gone;
    for (int y = 0; y < remove_button_area.h - down && !picture.empty(); ++y) {
        const int row = remove_button_area.y + down + y;
        std::copy_n(picture.data() + y * remove_button_area.w, remove_button_area.w,
                    painter.canvas.data() + row * viewer_clan::width + remove_button_area.x);
    }
}

} // namespace viewer_bazaar
