#pragma once
// The Item List while the game's page comes in, up to its rest. The words of the chosen item arrive on our card as they
// do on the DS screen, the title row once it can be copied whole. Called by dev_item_cards.hpp.
#include "dev_item_list_description.hpp"
#include "dev_item_list_parts.hpp"
#include "dev_item_list_screen.hpp"

#include <algorithm>
#include <array>

namespace viewer_item_cards {

// Every pixel that is not as before goes only a part of the way to its new colour.
inline void blend_changes(Canvas& picture, const Canvas& before, int light) {
    for (size_t i = 0; i < before.size(); ++i) {
        uint32_t& pixel = picture[i];
        if (pixel != before[i]) {
            pixel = viewer_prompt::toward(before[i] & 0xffffffu, pixel & 0xffffffu, light);
        }
    }
}

// The title row: the name of the category between its arrows, and the pictures of all categories. It is copied from the
// game's bar, which comes down from above while our page comes up: a copy made on the way is cut. So nothing of the row
// shows before the bar is whole. Then it gets brighter from picture to picture, like the words beside the list.
class TitleRow {
public:
    void wait_for_bar() { pictures_left = pictures_until_full; }
    void show_at_once() { pictures_left = 0; }

    void next_picture() {
        if (pictures_left > 0) {
            --pictures_left;
        }
    }

    bool is_at_full_light() const { return pictures_left == 0; }

    void draw(Painter& painter, Screen bar, bool with_arrows = true) const {
        if (is_at_full_light()) {
            painter.draw_header(bar, with_arrows);
        } else if (pictures_left < pictures_until_full) {
            const Canvas without_row = painter.canvas;
            painter.draw_header(bar, with_arrows);
            const int light = viewer_prompt::full * (pictures_until_full - pictures_left) / pictures_until_full;
            blend_changes(painter.canvas, without_row, light);
        }
    }

private:
    static constexpr int pictures_until_full = 5;
    int pictures_left = 0;
};

class PageOnWayIn {
public:
    // lower: without the dimming that the first hint brings.
    PageOnWayIn(Painter& page_painter, Screen lower_screen, const WayIn& way, const viewer_shop::Item& item)
        : painter(page_painter), lower(lower_screen), way_in(way), chosen_item(item) {}

    void draw_words(const Canvas& rows_on_way_in);

private:
    // A line of the description, or its first line with the kind of the item.
    struct Line {
        int ds_y;
        int rows;
        bool has_values; // the values stand under the last line and come with it

        int rows_until_buttons() const { return buttons_top - ds_y - rows; }
    };

    static constexpr std::array<Line, 4> lines{{{113, 15, false}, {130, 14, false}, {144, 14, false}, {158, 14, true}}};

    static int light_of(int rows_down, int rows_until_buttons) {
        return viewer_prompt::full - rows_down * viewer_prompt::full / (rows_until_buttons + 1);
    }

    void copy_rows(Canvas& picture, int ds_y, int rows) const;
    Painter::DescriptionRows find_description_rows(const Canvas& rows_on_way_in) const;

    Painter& painter;
    Screen lower;
    const WayIn& way_in;
    const viewer_shop::Item& chosen_item;
};

// The words appear with their panel, line by line, each brighter the nearer the panel is to its place.
inline void PageOnWayIn::draw_words(const Canvas& rows_on_way_in) {
    if (find_chosen_row(rows_on_way_in.data()) < 0) {
        return;
    }
    const Canvas without_words = painter.canvas;
    viewer_shop::Item item_without_values = chosen_item;
    std::fill(item_without_values.stat.begin(), item_without_values.stat.end(), 0);
    painter.draw_description(rows_on_way_in.data(), item_without_values);
    if (way_in.panel_rows_down < 0) {
        return;
    }
    const int rows_down = way_in.words_rows_down();
    const Painter::DescriptionRows description_rows = find_description_rows(rows_on_way_in);
    Canvas picture = rows_on_way_in;
    for (const Line& line : lines) {
        if (rows_down > line.rows_until_buttons()) {
            break; // still under the buttons
        }
        copy_rows(picture, line.ds_y, line.rows);
        const Canvas before = painter.canvas;
        painter.canvas = without_words;
        painter.draw_description(picture.data(), line.has_values ? chosen_item : item_without_values, description_rows);
        blend_changes(painter.canvas, before, light_of(rows_down, line.rows_until_buttons()));
    }
}

inline void PageOnWayIn::copy_rows(Canvas& picture, int ds_y, int rows) const {
    std::copy_n(lower + (ds_y + way_in.panel_rows_down) * ds_width, rows * ds_width, picture.begin() + ds_y * ds_width);
}

// The last line of the words brings the values with it. An item with much to say then needs the narrow rows: what is
// there already slides to them while the last line comes.
inline Painter::DescriptionRows PageOnWayIn::find_description_rows(const Canvas& rows_on_way_in) const {
    const int rows_down = way_in.words_rows_down();
    const int rows_until_buttons = lines.back().rows_until_buttons();
    if (rows_down > rows_until_buttons) {
        return Painter::usual_rows;
    }
    Canvas picture = rows_on_way_in;
    const int first_y = lines.front().ds_y;
    copy_rows(picture, first_y, lines.back().ds_y + lines.back().rows - first_y);
    return Painter::rows_between(painter.rows_for(picture.data(), chosen_item),
                                 light_of(rows_down, rows_until_buttons));
}

} // namespace viewer_item_cards
