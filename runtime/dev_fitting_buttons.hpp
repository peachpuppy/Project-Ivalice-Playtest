#pragma once
// The buttons at the lower edge of the Fitting Room's card. The game's own buttons slide in and out and a message
// covers them, so their pictures are kept from when they were last whole. Called by dev_fitting_cards.hpp.
#include "dev_fitting_drawing.hpp"
#include "dev_fitting_resume.hpp"
#include "dev_input.h"
#include <algorithm>
#include <array>
#include <vector>

namespace viewer_fitting_cards {

class Buttons {
public:
    bool is_english = true;
    int left_x = width; // where the first button begins; the money line ends before it

    void reset() {
        places.clear();
        info_picture = {};
        back_picture = {};
    }

    void clear() { places.clear(); }

    void remember_back_for_save(fitting_resume::Back& saved, uint64_t frame) const {
        if (frame && is_known(back_picture)) {
            saved.ink = back_picture;
            saved.shown = frame;
        }
    }

    void restore_back(fitting_resume::Back& saved, uint64_t frame) {
        const uint64_t loaded = saved.loaded;
        saved.loaded = 0;
        if (!loaded || frame < loaded || frame - loaded > 1) return;
        int bright = 0;
        for (uint32_t pixel : saved.ink) {
            if (pixel && ((pixel >> 24) != 1 || !is_back_ink(pixel & 0xffffffu))) return;
            bright += pixel == (is_drawn | key_face);
        }
        if (bright >= 20) back_picture = saved.ink;
    }

    uint32_t key_at(int x, int y) const {
        for (const Button& button : places) {
            if (button.area.contains(x, y)) {
                return button.key;
            }
        }
        return 0;
    }

    void remember_pictures(const uint32_t* lower) {
        remember_info(lower);
        // The kept picture starts three rows below the rim. Leave the last whole one in place if cut off.
        for (int y = 0; y + 3 + back_height <= 192; ++y) {
            const bool can_be_there = y <= 3 || y >= 170;
            if (can_be_there && is_back_button(lower, y)) {
                remember_back(lower, y);
                break;
            }
        }
    }

    // Beside the list. The money line has the same room with the purchase window and with Item Info as beside the list.
    // Otherwise the party's money would come and go with every window.
    void draw_beside_list(Canvas& canvas, const DrawData& draw, bool has_item_info) {
        const int buy_x = left_of_buy(draw);
        if (has_item_info) {
            draw_info(canvas, draw, is_english ? 161 : buy_x - 5 - 85, 85);
        }
        left_x = left_of_info(draw);
        viewer_shop_cards::action(canvas, draw, buy_x, buttons_y, draw.word(viewer_words::buy));
        places.push_back({{buy_x, buttons_y, is_english ? 51 : right_end - buy_x, 16}, DEV_BUTTON_A});
        draw_back(canvas, draw);
    }

    void draw_beside_item_info(Canvas& canvas, Layout& hits, const uint32_t* lower, const DrawData& draw) {
        Rect help{304, buttons_y, 65, 16};
        const bool has_help = copy_help_button(lower, canvas, hits, is_english ? nullptr : &help);
        draw_info(canvas, draw, std::min(164, help.x - 51 - 89), 89);
        left_x = std::min(left_x, left_of_info(draw));
        if (has_help) {
            places.push_back({help, DEV_BUTTON_Y});
        }
    }

    // "Remove Equipment" and "Help" beside the unit's items. Only an item can be taken off.
    void draw_beside_slots(Canvas& canvas, Layout& hits, const uint32_t* lower, const DrawData& draw, bool has_item) {
        const Rect ds_remove = find_button(lower, {157, 129, 96, 13}, !is_english);
        const Rect ds_help = find_button(lower, {167, 145, 35, 13}, !is_english);
        Rect help{276, buttons_y, 46, 16}, remove{168, buttons_y, 105, 16};
        if (!is_english) {
            help = {right_end - ds_help.w - beside_word, buttons_y, ds_help.w + beside_word, 16};
            remove = {help.x - 3 - ds_remove.w - beside_word, buttons_y, ds_remove.w + beside_word, 16};
        }
        copy_button(lower, canvas, hits, ds_remove, remove.x, remove.w);
        copy_button(lower, canvas, hits, ds_help, help.x, help.w);
        left_x = remove.x;
        if (has_item) {
            places.push_back({remove, DEV_BUTTON_X});
        }
        places.push_back({help, DEV_BUTTON_Y});
        draw_back(canvas, draw);
    }

    void draw_back(Canvas& canvas, const DrawData& draw, int y = buttons_y) {
        constexpr int button_x = 328, button_width = 40, picture_x = 334;
        viewer_shop_cards::button_body(canvas, button_x, y, button_width);
        if (is_known(back_picture)) {
            draw_picture(canvas, back_picture, back_width, back_width, back_height, picture_x, y + 1);
        } else {
            viewer_clan::draw_badge(canvas, draw, picture_x, y + 2, "B");
            viewer_clan::label(canvas, draw, 348, y, draw.word(viewer_words::back), 0xe7a634, 0xcd8e3c, 0x392419);
        }
        places.push_back({{button_x, y, button_width, 16}, DEV_BUTTON_B});
    }

    // Draws buttons, and moves the places that can be touched as many rows down as the picture.
    template <class Draw>
    void draw_moved_down(Canvas& canvas, Layout& hits, int rows_down, Draw draw_buttons) {
        const size_t first = places.size();
        viewer_list_with_jobs::draw_moved_down(canvas, hits, rows_down, draw_buttons);
        for (size_t i = first; i < places.size(); ++i) {
            places[i].area.y += rows_down;
        }
    }

private:
    struct Button {
        Rect area;
        uint32_t key;
    };

    static constexpr int right_end = 322; // of the buttons to the left of Back
    static constexpr int beside_word = 9; // of a button's width
    static constexpr int max_info_width = 110, info_height = 12, back_width = 25, back_height = 13;
    static constexpr uint32_t is_drawn = 0x1000000; // marks the pixels of a kept picture

    std::vector<Button> places;
    std::array<uint32_t, max_info_width * info_height> info_picture{};
    int info_width = 76; // the L and R keys with their word: 76 columns in English, up to 110 in French and Spanish
    fitting_resume::Ink back_picture{};

    template <class Picture>
    static bool is_known(const Picture& picture) {
        return std::any_of(picture.begin(), picture.end(), [](uint32_t pixel) { return pixel != 0; });
    }

    template <class Picture>
    static void draw_picture(Canvas& canvas, const Picture& picture, int line_width, int picture_width,
                             int picture_height, int x, int y) {
        for (int row = 0; row < picture_height; ++row) {
            for (int column = 0; column < picture_width; ++column) {
                if (const uint32_t pixel = picture[row * line_width + column]) {
                    canvas[(y + row) * width + x + column] = pixel & 0xffffffu;
                }
            }
        }
    }

    void remember_info(const uint32_t* lower) {
        int white = 0;
        for (int y = 179; y <= 187; ++y) {
            for (int x = 3; x < 34; ++x) {
                white += px(lower, x, y) == key_face;
            }
        }
        const bool has_outline = px(lower, 6, 178) == 0 || px(lower, 24, 178) == 0;
        if (white <= 120 || !has_outline) {
            return;
        }
        if (is_english) {
            info_width = 76;
        } else {
            const int word_width = viewer_shop_cards::word_width(lower, 34, 178, info_height, is_letter);
            info_width = std::clamp(32 + word_width, 32, max_info_width);
        }
        for (int row = 0; row < info_height; ++row) {
            for (int column = 0; column < info_width; ++column) {
                const uint32_t pixel = px(lower, column + 2, row + 178);
                const bool is_ink = pixel == 0 || pixel == key_face || pixel == 0x6d6d5d || is_letter(pixel);
                info_picture[row * max_info_width + column] = is_ink ? is_drawn | pixel : 0;
            }
        }
    }

    static bool is_back_button(const uint32_t* lower, int y) {
        if (px(lower, 250, y) != 0x652c0c || px(lower, 251, y) != 0x652c0c || px(lower, 250, y + 1) != button_rim) {
            return false;
        }
        int bright = 0;
        for (int row = 3; row < 14; ++row) {
            for (int x = 230; x < 246; ++x) {
                bright += px(lower, x, y + row) == key_face;
            }
        }
        // The key's disc begins at column 230. Further right the button still slides in, and its own rim would be taken
        // along.
        return bright >= 20 && px(lower, 230, y + 9) == 0 && px(lower, 229, y + 9) == 0xe7a634;
    }

    static bool is_back_ink(uint32_t pixel) {
        return is_key_colour(pixel) || pixel == 0xae5d14 || pixel == 0x7d2c14 || pixel == 0xc75d24 ||
               pixel == 0xdf7d14 || pixel == 0xbe6514;
    }

    void remember_back(const uint32_t* lower, int y) {
        for (int row = 0; row < back_height; ++row) {
            for (int column = 0; column < back_width; ++column) {
                const uint32_t pixel = px(lower, 230 + column, y + 3 + row);
                back_picture[row * back_width + column] = is_back_ink(pixel) ? is_drawn | pixel : 0;
            }
        }
    }

    int left_of_buy(const DrawData& draw) const {
        return is_english ? 252 : right_end - 23 - viewer_shop_cards::advance(draw, draw.word(viewer_words::buy));
    }

    int left_of_info(const DrawData& draw) const {
        constexpr int gap = 5;
        return is_english ? 161 : left_of_buy(draw) - gap - (info_width + beside_word);
    }

    // "Item Info" with L and R. In other languages the button is as long as its word, to the left.
    void draw_info(Canvas& canvas, const DrawData& draw, int x, int button_width) {
        if (!is_english) {
            const int end_x = x + button_width;
            button_width = info_width + beside_word;
            x = end_x - button_width;
        }
        left_x = x;
        viewer_shop_cards::button_body(canvas, x, buttons_y, button_width);
        if (is_known(info_picture)) {
            draw_picture(canvas, info_picture, max_info_width, info_width, info_height, x + 4, buttons_y + 2);
        } else {
            viewer_clan::label(canvas, draw, x + 5, buttons_y, std::string("L/R ") + draw.word(viewer_words::item_info),
                               0xe7a634, 0xcd8e3c, 0x392419);
        }
        const int half = button_width / 2;
        places.push_back({{x, buttons_y, half, 16}, DEV_BUTTON_L});
        places.push_back({{x + half, buttons_y, button_width - half, 16}, DEV_BUTTON_R});
    }
};

} // namespace viewer_fitting_cards
