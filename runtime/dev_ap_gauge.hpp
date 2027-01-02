#pragma once
// The whole AP gauge of an ability, from a DS screen where the plate of the job lies over its lower right part: over the
// last two rows of its inside and over its lower edge.
#include "dev_picture_limits.hpp"

#include <cstdint>
#include <vector>

namespace viewer_ap_gauge {

// The columns of a gauge on its DS screen: its first one, and the first one under the plate.
struct Columns {
    int x;
    int plate_x;
};
constexpr Columns on_item_sheet{165, 186}; // upper screen: the abilities beside a unit's equipment
constexpr Columns on_item_info{163, 188};  // lower screen: the page Item Info

constexpr int column_count = 64;
constexpr int row_count = 8;
constexpr int last_inner_row = 6;
constexpr int last_free_row = 4; // the plate begins in the next one

// The gauge's pixel in one of its rows and columns, as it is without the plate. `top`: the DS row of its upper edge.
// The fill comes from the last row above the plate, so it is as long as the game made it.
inline uint32_t pixel(const uint32_t* screen, const Columns& columns, int top, int column, int row) {
    const int x = columns.x + column;
    if (row <= last_free_row || x < columns.plate_x) {
        return picture_limits::ds_pixel(screen, x, top + row);
    }
    if (row > last_inner_row) {
        return picture_limits::ds_pixel(screen, x, top); // the lower edge is like the upper one
    }
    const auto in_free_row = [&](int from_x) { return picture_limits::ds_pixel(screen, from_x, top + last_free_row); };
    // The fill has round corners below: its last column is free in the last row, as its first one always is.
    const uint32_t ground = picture_limits::ds_pixel(screen, columns.x + 1, top + last_inner_row);
    const int edge_x = columns.x + column_count - 1;
    const bool is_end_of_fill =
        x < edge_x && in_free_row(x) != ground && (x + 1 == edge_x || in_free_row(x + 1) == ground);
    return row == last_inner_row && is_end_of_fill ? ground : in_free_row(x);
}

// Puts the gauge on the card. is_sheet: the colours around it, which stay behind.
template <class IsSheet>
void draw(std::vector<uint32_t>& canvas, const uint32_t* screen, const Columns& columns, int top, int to_x, int to_y,
          IsSheet is_sheet) {
    for (int row = 0; row < row_count; ++row) {
        for (int column = 0; column < column_count; ++column) {
            const uint32_t colour = pixel(screen, columns, top, column, row);
            if (!is_sheet(colour)) {
                picture_limits::set_page_pixel(canvas, to_x + column, to_y + row, colour);
            }
        }
    }
}

} // namespace viewer_ap_gauge
