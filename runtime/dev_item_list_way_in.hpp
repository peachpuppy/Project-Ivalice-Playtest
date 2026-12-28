#pragma once
// The Item List while the game's page comes in, up to its rest. Our card stands at once; the bar with the categories
// and the words of the chosen item arrive on it as they do on the DS screen. Called by dev_item_cards.hpp.
#include "dev_item_list_description.hpp"
#include "dev_item_list_parts.hpp"
#include "dev_item_list_screen.hpp"

#include <algorithm>
#include <array>

namespace viewer_item_cards {

class PageOnWayIn {
public:
    // lower: without the dimming that the first hint brings.
    PageOnWayIn(Painter& page_painter, Screen lower_screen, const WayIn& way, const viewer_shop::Item& item)
        : painter(page_painter), lower(lower_screen), way_in(way), chosen_item(item) {}

    void draw_heading(const Canvas& bar_picture);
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
    void blend_changes(const Canvas& before, int light);

    Painter& painter;
    Screen lower;
    const WayIn& way_in;
    const viewer_shop::Item& chosen_item;
};

// The bar comes down from above in our heading.
inline void PageOnWayIn::draw_heading(const Canvas& bar_picture) {
    constexpr int heading_y = 20, heading_rows = 24;
    if (way_in.bar_rim_y < 0 || bar_picture.empty()) {
        return;
    }
    const auto heading = painter.canvas.begin() + heading_y * width;
    const Canvas without_bar(heading, heading + heading_rows * width);
    painter.draw_header(bar_picture.data());
    const Canvas with_bar(heading, heading + heading_rows * width);
    const int rows_up = bar_rest_y - way_in.bar_rim_y;
    if (rows_up == 0) {
        return;
    }
    for (int y = 0; y < heading_rows; ++y) {
        for (int x = 0; x < width; ++x) {
            const size_t from = static_cast<size_t>((y + rows_up) * width + x);
            const size_t to = static_cast<size_t>(y * width + x);
            const bool is_part_of_bar = y > 0 && y + rows_up < heading_rows && with_bar[from] != without_bar[from];
            painter.canvas[static_cast<size_t>(heading_y * width) + to] =
                is_part_of_bar ? with_bar[from] : without_bar[to];
        }
    }
}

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
        blend_changes(before, light_of(rows_down, line.rows_until_buttons()));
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

inline void PageOnWayIn::blend_changes(const Canvas& before, int light) {
    for (size_t i = 0; i < before.size(); ++i) {
        uint32_t& pixel = painter.canvas[i];
        if (pixel != before[i]) {
            pixel = viewer_prompt::toward(before[i] & 0xffffffu, pixel & 0xffffffu, light);
        }
    }
}

} // namespace viewer_item_cards
