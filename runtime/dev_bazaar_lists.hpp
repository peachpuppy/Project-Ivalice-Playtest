#pragma once
// The two lists of the lower screen: the recipes, and the materials with their category above them.
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

#include "dev_bazaar_drawing.hpp"
#include "dev_name_gaps.hpp"
#include "dev_picture_limits.hpp"
#include "dev_round_marks.hpp"

namespace viewer_bazaar {

constexpr int recipes_header_y = 8;
constexpr int materials_header_y = 25;
constexpr int no_header = -1000;

// The recipes come in from above: their lower edge is seen first, 106 rows under the header.
inline int find_header_above_lower_edge(Screen lower) {
    constexpr int column = 233;
    constexpr int from_header_to_edge = 106;
    const auto is_background = [&](int y) {
        const uint32_t colour = pixel(lower, column, y);
        return colour == ds_list_background || colour == ds_marked_row;
    };
    for (int y = recipes_header_y + from_header_to_edge; y >= 8; --y) {
        // The line under the fifth row has a row of the list right above it, and none below.
        if (pixel(lower, column, y) != ds_list_line || is_background(y + 1)) {
            continue;
        }
        bool is_below_list = true;
        for (int up = 1; up <= 8; ++up) {
            is_below_list &= is_background(y - up);
        }
        if (is_below_list) {
            return y - from_header_to_edge;
        }
    }
    return no_header;
}

// Both lists slide before they stand. This finds the first line of the header, wherever it is by now.
inline int find_header_y(Screen lower, bool is_recipes) {
    if (is_recipes) {
        const int header_y = find_header_above_lower_edge(lower);
        if (header_y != no_header) {
            return header_y;
        }
    }
    // The materials come in from below, with their header first. Its dark edge begins at its first line and is still
    // there nine rows further down.
    constexpr int column = 6;
    const auto is_edge = [&](int y) { return pixel(lower, column, y) == ds_header_edge; };
    const int last_y = is_recipes ? 45 : 180;
    for (int y = 4; y <= last_y; ++y) {
        if (is_edge(y) && !is_edge(y - 1) && is_edge(y + 9)) {
            return y;
        }
    }
    return no_header;
}

// The bare category strip on the materials page: its reds, its black edges and the dark blue wall above it.
inline bool is_category_background(uint32_t colour) {
    const int red = int(colour >> 16);
    const int green = int((colour >> 8) & 255);
    const int blue = int(colour & 255);
    return colour == 0 || (blue > red && blue < 0x34) ||
           (red >= 0x60 && red <= 0x8a && green >= 0x20 && green <= 0x40 && blue >= 0x20 && blue <= 0x34);
}

// The columns of the materials list. Three stars fill DS x 204..233, the scroll bar starts at 238 there and at 203
// here: the stars end at 198, with the same four free pixels. The numbers lie on 147..164, one digit or two.
constexpr int held_x = 140;
constexpr int rank_x = 171;

// Where a long name's full spelling begins in the header: behind the page's title, which is longest in French.
inline int long_name_x(Painter& painter) {
    const viewer_clan::DrawData data{painter.assets};
    return std::max(65, 15 + viewer_shop_cards::advance(data, data.word(viewer_words::bazaar)) + 5);
}

// The letters keep their size. A long name gets narrower between its words (dev_name_gaps.hpp). One that is still
// too wide ends with three dots, and the title has it in full while its row is marked.
inline bool draw_row_name(Painter& painter, Screen screen, int ds_y, int x, int y, int room, bool is_marked) {
    std::vector<bool> has_ink(127);
    int name_width = 0;
    for (int column = 0; column < 127; ++column) {
        for (int row = 0; row < 16; ++row) {
            if (as_text_on_paper(pixel(screen, 36 + column, ds_y + row)) != not_drawn) {
                has_ink[size_t(column)] = true;
                name_width = column + 1;
                break;
            }
        }
    }
    if (!name_width) {
        return false;
    }
    const std::vector<int> columns = viewer_name_gaps::columns_to_draw(has_ink, room);
    const int columns_wanted = static_cast<int>(columns.size());
    const bool is_cut_off = columns_wanted > room;
    const int columns_drawn = std::min(columns_wanted, room - (is_cut_off ? 5 : 0));
    for (int column = 0; column < columns_drawn; ++column) {
        painter.copy(screen, {36 + columns[size_t(column)], ds_y, 1, 16}, x + column, y, as_text_on_paper);
    }
    if (is_cut_off) {
        for (int column = 0; column < 3; ++column) {
            picture_limits::set_page_pixel(painter.canvas, x + columns_drawn + column * 2, y + 11, paper_ink);
        }
        if (is_marked) {
            painter.copy(screen, {36, ds_y, 127, 16}, long_name_x(painter), 12, [](uint32_t colour) {
                return colour == ds_grey_text          ? 0xd5c7a0
                       : colour == ds_grey_text_shadow ? 0x563323
                                                       : as_light_text(colour);
            });
        }
    }
    return true;
}

// The two pictures beside the category's name. Each category has its own colours, so everything is copied that is
// not the strip behind them. The strip's last row is its black edge on the DS, where the end of a shadow is not
// seen; on our brown edge it was a dash. While the strip itself is dark or not there yet its colours are not
// known: nothing is copied.
inline void draw_category_pictures(Painter& painter, Screen lower, int rows_above) {
    // A row of the strip that is on the screen as long as the pictures or their shadow are.
    const int bare_row = std::max(17 - rows_above, 0);
    if (pixel(lower, 186, bare_row) == 0 || !is_category_background(pixel(lower, 186, bare_row)) ||
        (pixel(lower, 186, bare_row) >> 16) < 0x60) {
        return;
    }
    painter.copy(lower, {190, 0 - rows_above, 45, 20}, 147, 35,
                 [](uint32_t colour) { return is_category_background(colour) ? not_drawn : int(colour); });
}

// Where the parts of a row stand. `mark_shift` is the way of the round mark from its DS column to ours. The
// picture goes the same way in the materials' list, because the ring of a chosen row reaches into it. No recipe is
// ever chosen: its mark is only copied up to the picture, and the name has the room of the ring. `name_room` ends
// one blank column before the grades or the number held; every name of the three languages fits into it.
struct RowPlaces {
    int mark_shift;
    int mark_columns;
    int picture_x;
    int picture_row; // the first row of the picture, counted from the row's own first one
    int name_x;
    int name_room;
};

constexpr int ds_picture_x = 20;
constexpr RowPlaces recipe_row{3, ds_picture_x - viewer_round_marks::in_list_row.x, 21, 0, 37, 106};
constexpr int recipe_grades_x = 142;
constexpr RowPlaces material_row{6, viewer_round_marks::in_list_row.w, ds_picture_x + 6, 1, 42, 103};

inline void draw_row_mark(Painter& painter, Screen lower, int ds_y, int y, const RowPlaces& places) {
    const Rect mark = viewer_round_marks::in_list_row;
    painter.copy(lower, {mark.x, ds_y + mark.y, places.mark_columns, mark.h}, mark.x + places.mark_shift, y + mark.y,
                 as_round_mark);
}

// The picture of a row. Its last screen row can lie under the question's window: what the window covers is left
// out.
inline void draw_row_picture(Painter& painter, Screen lower, int ds_y, int y, const RowPlaces& places,
                             Rect question_box) {
    constexpr int size = 16;
    const int first = ds_y + places.picture_row;
    const int last = first + size - 1;
    const int target = y + places.picture_row;
    const bool is_covered = last >= question_box.y && last < question_box.y + question_box.h;
    const int columns = is_covered ? std::clamp(question_box.x - ds_picture_x, 0, size) : size;
    painter.copy(lower, {ds_picture_x, first, size, size - 1}, places.picture_x, target, without_warm_background);
    painter.copy(lower, {ds_picture_x, last, columns, 1}, places.picture_x, target + size - 1, without_warm_background);
}

// What the lower screen shows of the list in this picture.
struct ListOnScreen {
    Screen lower = nullptr;
    bool is_recipes = false;
    int header_y = 0;            // where the list has got to (find_header_y)
    Rect question_box{};         // the window of a question over the list; without a size when there is none
    Rect hidden_area{};          // under a window that has been there since the page came, so nothing is known of it
    int category_rows_above = 0; // how far the category over the materials is still above its place

    int first_row_y() const { return header_y + (is_recipes ? 25 : 12); }
};
constexpr int ds_list_row_height = 16;

// The DS list of recipes has only the grades over its columns. The page's own name stands over the recipes here.
inline void draw_recipes_header(Painter& painter, const ListOnScreen& list) {
    painter.draw_label(16, 37, painter.word(viewer_words::bazaar));
    painter.draw_label(157, 37, painter.word(viewer_words::grade));
    // The letter A has nearly the red of the background.
    painter.copy(list.lower, {169, list.header_y + 12, 61, 12}, recipe_grades_x, 57, [](uint32_t colour) {
        return colour != ds_red_grade && is_warm_background(colour) ? not_drawn : int(colour);
    });
}

// The name of the category between its two arrows, its pictures, and the names of the columns.
inline void draw_materials_header(Painter& painter, const ListOnScreen& list) {
    static constexpr std::array<uint32_t, 7> arrow_colours{0xe7a634, 0xffcf55, 0xf76524, 0xffffef,
                                                           0x000000, 0x455545, 0xae5d14};
    const int above = list.category_rows_above;
    painter.copy(list.lower, {0, 6 - above, 18, 13}, 14, 39, only(arrow_colours));
    painter.copy(list.lower, {19, 4 - above, 117, 16}, 33, 37, as_light_text);
    draw_category_pictures(painter, list.lower, above);
    // From the cross's black outline on.
    painter.copy(list.lower, {235, 6 - above, 21, 13}, 192, 39, only(arrow_colours));

    painter.draw_label(16, 54, painter.word(viewer_words::name), true);
    painter.draw_label(held_x, 54, painter.word(viewer_words::held), true);
    painter.draw_label(rank_x, 54, painter.word(viewer_words::rank), true);

    painter.hits.map({0, 2, 18, 16}, 14, 37);
    painter.hits.map({236, 2, 20, 16}, 193, 37);
}

inline void draw_recipe_grades(Painter& painter, Screen lower, int ds_y, int y) {
    painter.copy(lower, {169, ds_y, 61, ds_list_row_height}, recipe_grades_x, y, [](uint32_t colour) {
        const bool is_background =
            colour == ds_list_background || colour == ds_marked_row || colour == ds_marked_row_edge;
        return is_background ? not_drawn : int(colour);
    });
}

inline void draw_held_and_rank(Painter& painter, Screen lower, int ds_y, int y) {
    painter.copy(lower, {178, ds_y, 24, ds_list_row_height}, held_x + 2, y, [](uint32_t colour) {
        return colour == ds_held_number ? int(paper_ink) : as_text_on_paper(colour);
    });
    painter.copy(lower, {202, ds_y, 32, ds_list_row_height}, rank_x - 4, y, without_warm_background);
}

inline void draw_list_row(Painter& painter, const ListOnScreen& list, int ds_y, int y, bool is_marked) {
    const RowPlaces& places = list.is_recipes ? recipe_row : material_row;
    if (is_marked) {
        viewer_clan::rounded(painter.canvas, 13, y, 197, 16, 3, marked_row_background);
    }
    draw_row_mark(painter, list.lower, ds_y, y, places);
    draw_row_picture(painter, list.lower, ds_y, y, places, list.question_box);
    const bool has_name = draw_row_name(painter, list.lower, ds_y, places.name_x, y, places.name_room, is_marked);
    if (list.is_recipes) {
        draw_recipe_grades(painter, list.lower, ds_y, y);
    } else {
        draw_held_and_rank(painter, list.lower, ds_y, y);
    }
    if (has_name) {
        painter.hits.map({7, ds_y, 188, ds_list_row_height}, 13, y);
    }
}

inline void draw_scroll_bar(Painter& painter, const ListOnScreen& list, int y) {
    static constexpr std::array<uint32_t, 3> bar_colours{0x552424, 0xf7961c, 0xffae24};
    const Rect bar{236, list.first_row_y(), 14, 80};
    painter.copy(list.lower, bar, 201, y, only(bar_colours));
    painter.hits.map(bar, 201, y);
}

inline bool is_row_hidden(const ListOnScreen& list, int ds_y) {
    const Rect& area = list.hidden_area;
    return area.w && ds_y < area.y + area.h && ds_y + ds_list_row_height > area.y;
}

// Draws the list with its header. Returns the row that is marked, or -1.
inline int draw_list(Painter& painter, const ListOnScreen& list) {
    painter.draw_box({12, 34, 203, 22}, 0x653224, 0x854631);
    if (list.is_recipes) {
        draw_recipes_header(painter, list);
    } else {
        draw_materials_header(painter, list);
    }

    const int first_y = list.is_recipes ? 73 : 69;
    const int row_step = list.is_recipes ? 19 : 18;
    // A question covers the last three rows on the DS. What the player cannot see is not drawn.
    const bool has_question = list.question_box.w > 0;
    const int row_count = has_question ? 2 : 5;
    constexpr int ds_list_end = 176;
    int marked_row = -1;
    for (int row = 0; row < row_count; ++row) {
        const int ds_y = list.first_row_y() + ds_list_row_height * row;
        if (ds_y >= ds_list_end) {
            break;
        }
        if (is_row_hidden(list, ds_y)) {
            continue;
        }
        const bool is_marked = pixel(list.lower, 229, ds_y + 6) == ds_marked_row;
        if (is_marked) {
            marked_row = row;
        }
        draw_list_row(painter, list, ds_y, first_y + row_step * row, is_marked);
    }
    if (!has_question) {
        draw_scroll_bar(painter, list, first_y);
    }
    return marked_row;
}

} // namespace viewer_bazaar
