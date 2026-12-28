#pragma once
// The Bazaar in the Widescreen view: the list of recipes or materials, the chart of the marked recipe beside it, the
// description, the two buttons and the questions, all on one page. The windows for Windows and Linux call
// State::update() once for each picture and show `canvas`, or `overlay` while the page is on its way over the shop.
// Start reading at State::update(). dev_bazaar_memory.hpp reads the game's memory; the parts of the page are in
// dev_bazaar_lists.hpp, dev_bazaar_chart.hpp, dev_bazaar_footer.hpp and dev_bazaar_question.hpp.
#include <algorithm>
#include <utility>
#include <vector>

#include "dev_bazaar_resume.hpp"
#include "dev_bazaar_chart.hpp"
#include "dev_bazaar_footer.hpp"
#include "dev_bazaar_lists.hpp"
#include "dev_bazaar_memory.hpp"
#include "dev_bazaar_question.hpp"
#include "dev_message_layer.hpp"
#include "dev_picture_limits.hpp"

namespace viewer_bazaar {

// The category's bar with its black edge, and the list under it.
constexpr Rect list_area{12, 34, 203, 139};
constexpr Rect category_bar{12, 34, 203, 22};
constexpr Rect list_under_bar{12, 56, 203, 117};
constexpr Rect words_area{11, 175, 250, 39};
constexpr Rect buttons_area{264, 186, 112, 21};

// How far the parts are from their places on the lower screen when they set out.
constexpr int category_bar_slide_offset = 32;
constexpr int recipe_words_slide_offset = 49;
constexpr int material_words_slide_offset = 96;
constexpr int back_button_slide_offset = 137;

// How far the list still is from its place: recipes above it, materials below it.
inline int find_list_offset(const Slide& slide, bool is_recipes, int header_y) {
    if (slide.list == Slide::in_place) {
        return 0;
    }
    // The materials' list leaves the game's list of parts long before its picture is gone. So the picture is followed,
    // as long as the list's header can be seen.
    if (header_y == no_header || (is_recipes && !slide.list)) {
        return is_recipes ? -list_area.h : list_area.h;
    }
    if (is_recipes) {
        // The five rows are taller here, so they go a sixth further to be out at the same time.
        const int rows_above = recipes_header_y - header_y;
        return -std::min(rows_above * 7 / 6, list_area.h);
    }
    return std::clamp(header_y - materials_header_y, 0, list_area.h);
}

inline void slide_parts(Painter& painter, const Canvas& empty_card, const Slide& slide, bool is_recipes,
                        int header_y) {
    const int list_offset = find_list_offset(slide, is_recipes, header_y);
    if (is_recipes) {
        slide_part(painter, empty_card, list_area, 0, list_offset);
    } else {
        // As on the DS the bar comes down from the upper edge in one piece, its name, pictures and their shadow on
        // it, while the list comes up. It leaves upwards, row for row as far as the list has gone down.
        const int bar_rows_above =
            slide.is_leaving ? list_offset : distance_left(slide.words, category_bar_slide_offset);
        slide_part(painter, empty_card, category_bar, 0, -std::min(bar_rows_above, category_bar.h));
        slide_part(painter, empty_card, list_under_bar, 0, std::min(list_offset, list_under_bar.h));
    }
    const int words_offset =
        distance_left(slide.words, is_recipes ? recipe_words_slide_offset : material_words_slide_offset);
    slide_part(painter, empty_card, words_area, 0, std::min(words_offset, words_area.h));
    const int back_offset = distance_left(slide.back, back_button_slide_offset);
    slide_part(painter, empty_card, buttons_area, std::min(back_offset, buttons_area.w), 0);
}

// The smallest box around both.
inline Rect box_around(Rect one, Rect other) {
    const int x = std::min(one.x, other.x);
    const int y = std::min(one.y, other.y);
    return {x, y, std::max(one.x + one.w, other.x + other.w) - x, std::max(one.y + one.h, other.y + other.h) - y};
}

// What the two screens show in this picture. Memory is one picture ahead of them, so this is made of what memory said
// for the picture before, and of the screens themselves.
struct OnScreen {
    Screen upper = nullptr;
    Screen lower = nullptr;
    Screen list = nullptr; // the lower screen without the windows over it
    Rect hidden_area{};    // the part of `list` that is under a window and not known
    Slide slide;
    Notices notices;
    int kinds = 0;
    int slot = -1;
    bool is_leaving = false; // the page goes, and we have its last picture to move
    int header_y = no_header;
};

struct State {
    static constexpr uint32_t clear = 0xffffffffu; // of `overlay`: the shop shows there
    bool visible = false;
    Canvas canvas;
    viewer_clan::Layout hits;
    viewer_message_layer::ShownByPage messages; // the question and the notices, in the pictures that show them
    // The card on its way over the shop or off it: how many rows it is still above its place (0: it stands), and the
    // picture of that. It comes down with the first list, on the list's own way, and goes up as the game darkens the
    // chart after the last one. Nothing is timed here.
    int above = 0;
    Canvas overlay;

    // The page is not there, or the player has left it.
    void reset() {
        visible = is_arriving = false;
        above = last_rise = 0;
        previous = {};
        settled_page.clear();
        marked_name.clear();
        remove_picture.clear();
        clean_lower.clear();
        clean_lower_page = Page::none;
        hits.pieces.clear();
        forget_question();
    }

    void update(Screen upper, Screen lower, const uint8_t* ram, const viewer_law::Assets* assets,
                uint64_t frame = 0) {
        const Reading reading = read(ram);
        const bool moving_question = reading.page == Page::transition && reading.question_box.w;
        const bool needs_title = reading.page == Page::materials || reading.page == Page::question || moving_question;
        if (frame && needs_title && upper && lower) {
            if (bazaar_resume::title.take(marked_name, frame, previous, page_without_question)) {
                visible = !moving_question || !page_without_question.empty();
            }
        } else if (frame) {
            bazaar_resume::title = {};
        }
        messages.clear();
        if (!upper || !lower || reading.page == Page::none) {
            reset();
            return;
        }
        hits.pieces.clear();
        if (reading.page == Page::unknown_message) {
            visible = false;
            forget_question();
            return;
        }
        above = 0;
        const int rise_before = std::exchange(last_rise, 0);
        const OnScreen shown = look_at_screens(upper, lower, reading);
        previous = reading;

        Painter painter{canvas, hits, assets};
        const bool has_no_list = shown.header_y == no_header && shown.slide.list == Slide::in_place;
        if (shown.is_leaving && visible) {
            draw_leaving_page(painter, shown, reading.page, rise_before);
        } else if (reading.page == Page::transition || has_no_list) {
            wait_for_list(painter, reading);
        } else {
            draw_page(painter, shown, reading);
        }
        if (frame && needs_title && visible && !above) {
            bazaar_resume::title.remember(marked_name, frame, shown, reading,
                                          moving_question ? &page_without_question : nullptr);
        }
    }

private:
    Reading previous; // what memory said for the picture before
    bool is_arriving = false;
    int last_rise = 0; // how far the darkness of the picture before had lifted the card

    Canvas empty_card;             // our page with nothing in it
    Canvas settled_page;           // the last page with every part in place
    bool is_settled_page_recipes = true;
    Canvas marked_name;            // the marked recipe's name as on the lower screen
    Canvas remove_picture;         // the button "Remove" as it was drawn last at rest

    Canvas page_without_question;  // for the pictures in which the question's window opens and closes
    bool is_page_complete = false; // the canvas is that page, with nothing over it
    bool is_question_drawn = false; // since its window appeared

    Canvas clean_lower; // the lower screen of `clean_lower_page` with no window over it
    Page clean_lower_page = Page::none;
    Canvas repaired_lower;

    void forget_question() {
        page_without_question.clear();
        is_page_complete = is_question_drawn = false;
    }

    static int rows_above(int slide_progress) {
        const int still_to_go = Slide::in_place - std::clamp<int>(slide_progress, 0, Slide::in_place);
        return viewer_clan::height * still_to_go / Slide::in_place;
    }

    void lift_card(int rows) {
        above = std::clamp(rows, 0, viewer_clan::height);
        if (!above) {
            return;
        }
        hits.pieces.clear();
        overlay.assign(canvas.size(), clear);
        std::copy(canvas.begin() + above * viewer_clan::width, canvas.end(), overlay.begin());
    }

    OnScreen look_at_screens(Screen upper, Screen lower, const Reading& reading) {
        OnScreen shown;
        shown.upper = upper;
        shown.lower = lower;
        shown.slide = find_slide(reading);
        shown.notices = previous.notices;
        shown.kinds = std::min(reading.loot_kinds, previous.loot_kinds);
        shown.slot = previous.slot;
        shown.list = without_windows(shown, reading);

        prepare_settled_page(shown.slide, reading.page);
        shown.is_leaving = shown.slide.is_leaving && !settled_page.empty() && !reading.question_box.w;
        const bool is_recipes = shown.is_leaving ? is_settled_page_recipes : reading.page == Page::recipes;
        shown.header_y = find_header_y(shown.list, is_recipes);
        return shown;
    }

    Slide find_slide(const Reading& reading) {
        // The page's first picture: its list is still outside the screen. The card opens empty and the list comes in.
        if (!visible && !reading.slide.is_still() && !reading.slide.is_leaving) {
            is_arriving = true;
            return {0, 0, 0, false};
        }
        return previous.slide;
    }

    // A page on its way in replaces the last one. Left again before it stood still, only the empty card can go.
    void prepare_settled_page(const Slide& slide, Page page) {
        if (!slide.is_still() && !slide.is_leaving) {
            settled_page.clear();
        }
        const bool has_empty_card = empty_card.size() == canvas.size();
        if (slide.is_leaving && page == Page::transition && settled_page.empty() && has_empty_card) {
            settled_page = empty_card;
        }
    }

    // The lower screen without the windows over it. Where nothing is known about it, `hidden_area` is set. With two
    // windows, everything between them counts as unknown too.
    Screen without_windows(OnScreen& shown, const Reading& reading) {
        const Screen lower = shown.lower;
        std::vector<Rect> boxes;
        for (const Notices& notices : {shown.notices, reading.notices}) {
            for (int i = 0; i < notices.count; ++i) {
                const Notice& notice = notices.all[size_t(i)];
                if (notice.size) {
                    boxes.push_back(notice.box);
                }
            }
        }
        if (boxes.empty()) {
            return lower;
        }
        if (clean_lower.empty() || clean_lower_page != reading.page) {
            shown.hidden_area = boxes.front();
            for (const Rect& box : boxes) {
                shown.hidden_area = box_around(shown.hidden_area, box);
            }
            return lower;
        }
        repaired_lower.assign(lower, lower + 256 * 192);
        for (const Rect& box : boxes) {
            for (int y = box.y; y < box.y + box.h; ++y) {
                picture_limits::copy_ds_row(clean_lower.data(), box.x, y, repaired_lower, 256, 192, box.x, y, box.w);
            }
        }
        return repaired_lower.data();
    }

    // The page goes the way it came. Its own last picture moves, so nothing of it is lost at the screen's edge.
    void draw_leaving_page(Painter& painter, const OnScreen& shown, Page page, int rise_before) {
        const uint32_t background = pixel(shown.upper, ds_background_x, ds_first_background_y);
        const int light = shown.kinds ? read_light(background) : full_light;
        const int whiteness = shown.kinds ? read_whiteness(background) : 0;
        canvas = settled_page;
        if (whiteness) {
            whiten_chart(painter, whiteness);
        } else if (light == full_light) {
            draw_chart_panel(painter);
            draw_chart(painter, shown.upper, shown.kinds, shown.slot);
            settled_page = canvas;
        }
        slide_parts(painter, empty_card, shown.slide, is_settled_page_recipes, shown.header_y);
        forget_question();

        // The visit ends: the chart goes dark, or white after a purchase, and the card leaves with it as it was.
        // The game darkens by two steps and by one in turn. Half way between two pictures the card goes evenly.
        const int chart_left = std::min(light, full_light - whiteness);
        const int rise = page == Page::transition ? rows_above(Slide::in_place * chart_left / full_light) : 0;
        lift_card((rise_before + rise) / 2);
        last_rise = rise;
    }

    // There is no list on the lower screen. Before the first one nothing is shown: the card comes with it, never as an
    // empty frame. Later the last picture stays, and a question's window opens or closes over it.
    void wait_for_list(Painter& painter, const Reading& reading) {
        const bool is_question_moving = reading.page == Page::transition && reading.question_box.w;
        if (!visible || !is_question_moving) {
            return;
        }
        keep_page_without_question();
        if (page_without_question.empty()) {
            return;
        }
        // An answered question stays as it is until its window starts to close.
        const bool is_question_whole = is_question_drawn && reading.question_size == viewer_prompt::full;
        if (!is_question_whole) {
            canvas = page_without_question;
            draw_moving_question(painter, reading.question_size);
        }
        messages.add(reading.question_window);
    }

    void keep_page_without_question() {
        if (is_page_complete) {
            page_without_question = canvas;
            is_page_complete = false;
        }
    }

    void draw_page(Painter& painter, const OnScreen& shown, const Reading& reading) {
        const bool has_question = reading.page == Page::question;
        const bool is_recipes = reading.page == Page::recipes;
        const bool is_moving = !shown.slide.is_still() && !has_question;
        if (has_question) {
            keep_page_without_question();
        } else {
            forget_question();
        }

        visible = true;
        draw_empty_card(painter);
        empty_card = canvas;
        draw_list_and_title(painter, shown, reading, is_moving);
        draw_chart(painter, shown.upper, shown.kinds, shown.slot);
        draw_description(painter, shown.list, is_moving && shown.slide.words < Slide::in_place);
        if (!is_recipes) {
            draw_or_move_remove_button(painter, shown, has_question);
        }
        draw_back_button(painter, shown.list, is_moving ? distance_left(shown.slide.back, back_button_slide_offset) : 0);

        if (is_moving) {
            slide_parts(painter, empty_card, shown.slide, is_recipes, shown.header_y);
            hits.pieces.clear();
        } else if (!has_question && is_settled(shown, reading)) {
            settled_page = canvas;
            is_settled_page_recipes = is_recipes;
        }
        if (has_question) {
            draw_question(painter, shown.lower, reading.question_box, reading.marked_answer);
            is_question_drawn = true;
            messages.add(reading.question_window);
        } else {
            is_page_complete = true;
        }
        if (shown.list == shown.lower && !shown.hidden_area.w) {
            clean_lower.assign(shown.lower, shown.lower + 256 * 192);
            clean_lower_page = reading.page;
        }
        if (!reading.takes_buttons) {
            hits.pieces.clear();
        }
        is_arriving = is_arriving && is_moving;
        if (is_arriving) {
            lift_card(rows_above(shown.slide.list));
        }
        if (shown.notices.count || reading.notices.count) {
            draw_notices(painter, shown, reading, has_question);
        }
    }

    static bool is_settled(const OnScreen& shown, const Reading& reading) {
        const int place = reading.page == Page::recipes ? recipes_header_y : materials_header_y;
        return !shown.notices.count && !reading.notices.count && shown.slide.remove == Slide::in_place &&
               shown.header_y == place;
    }

    void draw_list_and_title(Painter& painter, const OnScreen& shown, const Reading& reading, bool is_moving) {
        ListOnScreen list;
        list.lower = shown.list;
        list.is_recipes = reading.page == Page::recipes;
        list.header_y = shown.header_y;
        list.question_box = reading.question_box;
        list.hidden_area = shown.hidden_area;
        list.category_rows_above = is_moving ? distance_left(shown.slide.words, category_bar_slide_offset) : 0;
        const int marked_row = draw_list(painter, list);
        if (list.is_recipes) {
            remember_marked_name(list, marked_row, is_moving);
        }
        draw_marked_name();
    }

    // The part of a list row that has the recipe's name.
    static constexpr int name_x = 36;
    static constexpr int name_width = bazaar_resume::width;
    static_assert(name_width * ds_list_row_height == bazaar_resume::pixels);

    // A moving list can have its marked row outside the screen. The name from before stays in the title then.
    void remember_marked_name(const ListOnScreen& list, int marked_row, bool is_moving) {
        const int ds_y = list.first_row_y() + marked_row * ds_list_row_height;
        const bool has_name = marked_row >= 0 && ds_y >= 0;
        if (has_name || !is_moving) {
            marked_name.clear();
        }
        if (!has_name) {
            return;
        }
        marked_name.resize(name_width * ds_list_row_height);
        for (int row = 0; row < ds_list_row_height; ++row) {
            picture_limits::copy_ds_row(list.lower, name_x, ds_y + row, marked_name, name_width, ds_list_row_height, 0,
                                        row, name_width);
        }
        for (auto& colour : marked_name) {
            colour &= 0xffffffu;
            if (!is_text(colour)) colour = 0;
        }
    }

    // In the title, over the chart that shows this recipe.
    void draw_marked_name() {
        constexpr int title_x = 231;
        constexpr int title_y = 12;
        for (size_t i = 0; i < marked_name.size(); ++i) {
            const int colour = as_light_text(marked_name[i] & 0xffffffu);
            if (colour != not_drawn) {
                const int x = title_x + int(i) % name_width;
                const int y = title_y + int(i) / name_width;
                picture_limits::set_page_pixel(canvas, x, y, static_cast<uint32_t>(colour));
            }
        }
    }

    void draw_or_move_remove_button(Painter& painter, const OnScreen& shown, bool has_question) {
        if (shown.slide.remove < Slide::in_place) {
            draw_leaving_remove_button(painter, remove_picture, shown.slide.remove);
            return;
        }
        draw_remove_button(painter, shown.list);
        if (shown.slide.is_still() && !has_question) {
            remove_picture = cut_out(painter, remove_button_area);
        }
    }

    // Nothing behind a window can be touched. The page alone is kept for a question that follows. Over a question it is
    // already kept, and this picture has the question in it.
    void draw_notices(Painter& painter, const OnScreen& shown, const Reading& reading, bool has_question) {
        if (!has_question) {
            page_without_question = canvas;
        }
        is_page_complete = false;
        hits.pieces.clear();
        for (int i = 0; i < shown.notices.count; ++i) {
            draw_notice(painter, shown.lower, shown.notices.all[size_t(i)]);
        }
        // A notice that opens or closes now is in one of the two lists only.
        for (const Notices& notices : {shown.notices, reading.notices}) {
            for (const Notice& notice : notices.all) {
                messages.add(notice.window);
            }
        }
    }
};

} // namespace viewer_bazaar
