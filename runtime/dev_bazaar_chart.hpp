#pragma once
// The chart of the marked recipe, from the upper screen: a row for each kind of loot and the item they make. It comes
// out of black with the upper screen, and goes to black or white with it.
#include <algorithm>
#include <cstdint>
#include <cstdlib>

#include "dev_bazaar_drawing.hpp"

namespace viewer_bazaar {

// The upper screen comes out of black in 16 steps, later than the list.
constexpr int full_light = 16;

inline uint32_t darkened(uint32_t colour, int light) {
    const uint32_t sixteenths = uint32_t(light);
    return ((colour >> 16) * sixteenths / 16) << 16 | ((colour >> 8 & 255) * sixteenths / 16) << 8 |
           (colour & 255) * sixteenths / 16;
}

// The screen has only 6 bits for each of the three colours.
inline bool is_nearly(uint32_t one, uint32_t other) {
    const auto is_near = [&](int shift) { return std::abs(int(one >> shift & 255) - int(other >> shift & 255)) <= 4; };
    return is_near(16) && is_near(8) && is_near(0);
}

// How bright the screen is can be read from the background of a row of the chart. Full light as well when that is
// neither of its two colours.
inline int read_light(uint32_t background) {
    const uint32_t red = background >> 16;
    const uint32_t green = background >> 8 & 255;
    for (int light = 0; light < full_light; ++light) {
        const bool is_dark_background = is_nearly(background, darkened(ds_loot_background, light)) ||
                                        is_nearly(background, darkened(ds_chosen_loot_background, light));
        if (!is_dark_background) {
            continue;
        }
        // The steps before and after this one can be near enough too. The brightest part of the colour tells which one
        // it is; half of it is added to round to the nearest.
        constexpr uint32_t chosen_red = ds_chosen_loot_background >> 16;
        constexpr uint32_t loot_green = ds_loot_background >> 8 & 255;
        const bool is_chosen = red > green;
        const uint32_t nearest = is_chosen ? (red * full_light + chosen_red / 2) / chosen_red
                                           : (green * full_light + loot_green / 2) / loot_green;
        return std::min(int(nearest), full_light);
    }
    return full_light;
}

// After a purchase the upper screen turns white, also in 16 steps.
inline uint32_t whitened(uint32_t colour, int whiteness) {
    const auto part = [&](int shift) {
        const uint32_t value = colour >> shift & 255;
        return (value + (255 - value) * uint32_t(whiteness) / 16) << shift;
    };
    return part(16) | part(8) | part(0);
}

inline int read_whiteness(uint32_t background) {
    for (int whiteness = 0; whiteness <= 16; ++whiteness) {
        if (is_nearly(background, whitened(ds_loot_background, whiteness)) ||
            is_nearly(background, whitened(ds_chosen_loot_background, whiteness))) {
            return whiteness;
        }
    }
    return 0;
}

inline void whiten_chart(Painter& painter, int whiteness) {
    constexpr Rect panel_inside{221, 33, 152, 141};
    for (int y = panel_inside.y; y < panel_inside.y + panel_inside.h; ++y) {
        for (int x = panel_inside.x; x < panel_inside.x + panel_inside.w; ++x) {
            auto& colour = painter.canvas[size_t(y) * viewer_clan::width + size_t(x)];
            colour = whitened(colour, whiteness);
        }
    }
}

// Three rows of loot and the item they make, one above the other as on the DS. The item's box has room for the DS
// grade boxes whole (26 rows: the letter, the mark under it and their lower edge). Its name stands 3 rows lower
// than those boxes, as on the DS. A name so long that it reaches over them stands above them instead: the rows of
// loot are then a little lower and touch.
struct ChartPlaces {
    int first_row_y;
    int row_step;
    int row_height;
    int item_y;
    int name_y;
    int grades_y;
};

constexpr ChartPlaces places_with_short_name{34, 36, 34, 142, 147, 144};
constexpr ChartPlaces places_with_long_name{33, 32, 32, 130, 130, 145};
constexpr int grades_height = 26;

// Where the chart stands on the DS screen.
constexpr int ds_first_row_y = 23;
constexpr int ds_row_step = 32;
constexpr int ds_background_x = 175; // a column that shows the background of a row, between a name and the grades
constexpr int ds_first_background_y = 30;
constexpr Rect ds_item_name{9, 158, 144, 16};
constexpr int ds_short_name_width = 80; // up to the grades of the item
constexpr Rect ds_item_grades{186, 155, 65, grades_height};

// The parts of a row, from its own first line.
constexpr Rect ds_loot_picture{0, 0, 17, 18};
constexpr Rect ds_loot_kind{20, 0, 51, 18};
constexpr Rect ds_loot_grades{186, 1, 65, 16};
constexpr Rect ds_material_name{72, 1, 111, 15}; // the game's empty slot until a material is chosen

// The border round the slot that is being filled. The game shows it only while the materials stand.
constexpr uint32_t slot_border = 0x00ebcb;

inline bool has_slot_border(Screen upper, int kinds) {
    constexpr int first_border_y = 20;
    for (int row = 0; row < kinds; ++row) {
        if (pixel(upper, ds_background_x, first_border_y + ds_row_step * row) == slot_border) {
            return true;
        }
    }
    return false;
}

// Two pixels wide: the slot's own edge and the free line outside it. The grades begin right inside the edge. The
// first slot under a long name touches the panel's edge, which stays whole.
inline void draw_slot_with_border(Painter& painter, Rect slot, uint32_t fill) {
    constexpr int panel_inside_top = 33;
    const int top = std::max(slot.y - 1, panel_inside_top);
    const int bottom = slot.y + slot.h + 1;
    viewer_clan::rounded(painter.canvas, slot.x - 1, top, slot.w + 2, bottom - top, 3, slot_border);
    viewer_clan::rounded(painter.canvas, slot.x + 1, slot.y + 1, slot.w - 2, slot.h - 2, 2, fill);
}

// Where they stand on our page.
constexpr int row_x = 223;
constexpr int row_width = 148;
constexpr int chart_end_y = 173; // the last line of a box inside the panel

// The item's box comes up from the lower edge of the screen, and goes down again.
constexpr int item_box_slide_offset = 38;

// What the upper screen shows of the chart in this picture.
struct ChartOnScreen {
    int light = full_light;  // how far the screen has come out of black
    int item_rows_below = 0; // how far the item's box still is below its place
    bool has_item = false;
    bool has_long_name = false;

    const ChartPlaces& places() const { return has_long_name ? places_with_long_name : places_with_short_name; }
};

inline int find_item_rows_below(Screen upper) {
    constexpr int column = 144;
    constexpr int first_y = 154;
    for (int y = first_y; y < 192; ++y) {
        if (pixel(upper, column, y) == ds_item_background) {
            const bool is_upper_edge = pixel(upper, column, y - 1) == ds_item_edge;
            return is_upper_edge ? y - first_y : 0;
        }
    }
    return 0;
}

// A long name has letters in the columns next to the grades.
inline bool has_long_item_name(Screen upper, const ChartOnScreen& chart) {
    const bool is_half_dark = chart.light > 1 && chart.light < full_light;
    const int first_y = ds_item_name.y + chart.item_rows_below;
    const int end_y = std::min(first_y + 17, 192);
    for (int y = first_y; y < end_y; ++y) {
        for (int x = 84; x < 184; ++x) {
            const uint32_t colour = pixel(upper, x, y);
            if (is_text(colour) || (is_half_dark && is_nearly(colour, darkened(ds_text, chart.light)))) {
                return true;
            }
        }
    }
    return false;
}

inline ChartOnScreen read_chart(Screen upper, int kinds) {
    constexpr int least_light_for_item = 4; // below that its background cannot be told from other dark colours
    ChartOnScreen chart;
    if (kinds) {
        chart.light = read_light(pixel(upper, ds_background_x, ds_first_background_y));
    }
    if (chart.light == full_light) {
        chart.item_rows_below = find_item_rows_below(upper);
    }
    const uint32_t item_background = darkened(ds_item_background, chart.light);
    chart.has_item = chart.item_rows_below ||
                     (chart.light >= least_light_for_item && is_nearly(pixel(upper, 144, 168), item_background));
    chart.has_long_name = chart.has_item && has_long_item_name(upper, chart);
    return chart;
}

// Under a long name the rows stand closer. They draw together on the way of its box.
inline int find_row_y(const ChartOnScreen& chart, int row) {
    const int y_under_short_name = places_with_short_name.first_row_y + row * places_with_short_name.row_step;
    const int y_in_place = chart.places().first_row_y + row * chart.places().row_step;
    return y_under_short_name -
           (y_under_short_name - y_in_place) * (item_box_slide_offset - chart.item_rows_below) / item_box_slide_offset;
}

// `as_drawn` and `as_text` say what becomes of a colour of the DS screen.
template <class AsDrawn, class AsText>
void copy_row_parts(Painter& painter, Screen upper, int row, int y, bool has_long_name, AsDrawn as_drawn,
                    AsText as_text) {
    const auto part = [&](Rect place) {
        return Rect{place.x, place.y + ds_first_row_y + row * ds_row_step, place.w, place.h};
    };
    painter.copy(upper, part(ds_loot_picture), 226, y + 1, as_drawn);
    painter.copy(upper, part(ds_loot_kind), 244, y + 1, as_text);
    painter.copy(upper, part(ds_loot_grades), 303, y + 1, as_drawn);
    painter.copy(upper, part(ds_material_name), 243, y + (has_long_name ? 16 : 18), as_drawn);
}

inline void draw_row_in_light(Painter& painter, Screen upper, const ChartOnScreen& chart, int row, uint32_t background,
                              bool is_marked) {
    const bool is_chosen = background == ds_chosen_loot_background;
    const uint32_t row_background = is_chosen ? ds_chosen_loot_background : ds_loot_background;
    const int y = find_row_y(chart, row);
    const Rect box{row_x, y, row_width, chart.places().row_height};
    if (is_marked) {
        draw_slot_with_border(painter, box, row_background);
    } else {
        painter.draw_box(box, loot_edge, row_background);
    }
    const auto without_background = [&](uint32_t colour) {
        const bool is_background = colour == row_background || colour == ds_chart_background ||
                                   colour == ds_chart_background_dark || colour == ds_chart_background_light;
        return is_background ? not_drawn : int(colour);
    };
    copy_row_parts(painter, upper, row, y, chart.has_long_name, without_background, as_light_text);
}

// The row comes out of our panel as the row of the DS comes out of black.
inline void draw_row_in_half_light(Painter& painter, Screen upper, const ChartOnScreen& chart, int row,
                                   uint32_t background, int light) {
    const bool is_chosen = (background >> 16) > (background >> 8 & 255);
    const uint32_t row_background = is_chosen ? ds_chosen_loot_background : ds_loot_background;
    const uint32_t panel_part = darkened(chart_panel, full_light - light);
    const int y = find_row_y(chart, row);
    painter.draw_box({row_x, y, row_width, chart.places().row_height}, panel_part + darkened(loot_edge, light),
                     panel_part + darkened(row_background, light));
    const auto without_background = [&](uint32_t colour) {
        for (const uint32_t other :
             {row_background, ds_chart_background, ds_chart_background_dark, ds_chart_background_light}) {
            if (is_nearly(colour, darkened(other, light))) {
                return not_drawn;
            }
        }
        return int(panel_part + colour);
    };
    const auto only_text = [&](uint32_t colour) {
        const bool is_dark_text = is_nearly(colour, darkened(ds_text, light)) ||
                                  is_nearly(colour, darkened(ds_text_shadow, light));
        return is_dark_text ? without_background(colour) : not_drawn;
    };
    copy_row_parts(painter, upper, row, y, chart.has_long_name, without_background, only_text);
}

inline void draw_loot_row(Painter& painter, Screen upper, const ChartOnScreen& chart, int row, bool is_marked) {
    const uint32_t background = pixel(upper, ds_background_x, ds_first_background_y + row * ds_row_step);
    const int light = read_light(background);
    if (light == full_light) {
        draw_row_in_light(painter, upper, chart, row, background, is_marked);
    } else if (light > 0) {
        draw_row_in_half_light(painter, upper, chart, row, background, light);
    }
}

// The box moves up into its place. What is still outside the DS screen, or would lie under our panel, is left out.
inline void draw_item_in_light(Painter& painter, Screen upper, const ChartOnScreen& chart) {
    const int below = chart.item_rows_below;
    const int top = chart.places().item_y + below;
    constexpr int least_height = 3;
    if (top + least_height > chart_end_y) {
        return;
    }
    painter.draw_box({row_x, top, row_width, chart_end_y - top}, item_edge, ds_item_background);

    const auto part_in_sight = [&](Rect source, int y) {
        const int ds_y = source.y + below;
        return Rect{source.x, ds_y, source.w, std::min({source.h, 192 - ds_y, chart_end_y - y})};
    };
    const int name_y = chart.places().name_y + below;
    Rect name = part_in_sight(ds_item_name, name_y);
    name.w = chart.has_long_name ? ds_item_name.w : ds_short_name_width;
    painter.copy(upper, name, 225, name_y,
                 [](uint32_t colour) { return colour == ds_item_background ? not_drawn : int(colour); });

    const int grades_y = chart.places().grades_y + below;
    painter.copy(upper, part_in_sight(ds_item_grades, grades_y), 304, grades_y, unchanged);
}

inline void draw_item_in_half_light(Painter& painter, Screen upper, const ChartOnScreen& chart) {
    const uint32_t panel_part = darkened(chart_panel, full_light - chart.light);
    const uint32_t background = darkened(ds_item_background, chart.light);
    const int top = chart.places().item_y;
    painter.draw_box({row_x, top, row_width, chart_end_y - top}, panel_part + darkened(item_edge, chart.light),
                     panel_part + background);
    Rect name = ds_item_name;
    name.w = chart.has_long_name ? ds_item_name.w : ds_short_name_width;
    painter.copy(upper, name, 225, chart.places().name_y, [&](uint32_t colour) {
        return is_nearly(colour, background) ? not_drawn : int(panel_part + colour);
    });
    painter.copy(upper, ds_item_grades, 304, chart.places().grades_y,
                 [&](uint32_t colour) { return int(panel_part + colour); });
}

// `kinds`: how many kinds of loot this recipe takes. The DS draws that many rows and leaves the rest free.
// `slot`: the one that is being filled, or -1.
inline void draw_chart(Painter& painter, Screen upper, int kinds, int slot = -1) {
    const ChartOnScreen chart = read_chart(upper, kinds);
    const int marked_row = slot < kinds && has_slot_border(upper, kinds) ? slot : -1;
    for (int turn = 0; turn < kinds; ++turn) {
        // The marked slot comes last: its border lies over the edge of the slot under it when they touch.
        const int row = (marked_row + 1 + turn) % kinds;
        draw_loot_row(painter, upper, chart, row, row == marked_row);
    }
    if (chart.has_item && chart.light == full_light) {
        draw_item_in_light(painter, upper, chart);
    } else if (chart.has_item) {
        draw_item_in_half_light(painter, upper, chart);
    }
}

} // namespace viewer_bazaar
