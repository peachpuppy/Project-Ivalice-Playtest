// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Reading and writing pixels without leaving the picture.
//
// Many places are worked out from the game's memory or from what a screen shows. In the middle of a page change one can
// lie outside. Then nothing is drawn there and black is read, and the game goes on.
// Used by all pages of ours in the 16:9 window. A picture is a row-by-row list of 0xRRGGBB pixels.
#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace picture_limits {

constexpr int ds_width = 256;
constexpr int ds_height = 192;

// The colour on one of the DS's two screens, black outside of it.
inline uint32_t ds_pixel(const uint32_t* screen, int x, int y) {
    if (!screen || x < 0 || x >= ds_width || y < 0 || y >= ds_height) {
        return 0;
    }
    return screen[y * ds_width + x] & 0xffffffu;
}

// The columns of a row that are inside of a picture: `skipped` columns are left out before the first of them.
struct RowPart {
    int skipped = 0;
    int count = 0;
};
inline RowPart part_inside(int x, int count, int width) {
    // Sums of far-out places do not fit into an int.
    const int64_t first = std::clamp<int64_t>(x, 0, width);
    const int64_t end = std::clamp<int64_t>(static_cast<int64_t>(x) + count, 0, width);
    if (end <= first) {
        return {};
    }
    return {static_cast<int>(first - x), static_cast<int>(end - first)};
}

// `canvas` is width x height. A canvas that has not got its size yet takes nothing.
template<class Canvas>
bool has_row(const Canvas& canvas, int width, int height, int y) {
    return y >= 0 && y < height && canvas.size() >= static_cast<size_t>(width) * static_cast<size_t>(height);
}

template<class Canvas>
void fill_row(Canvas& canvas, int width, int height, int x, int y, int count, uint32_t colour) {
    const RowPart part = part_inside(x, count, width);
    if (part.count > 0 && has_row(canvas, width, height, y)) {
        std::fill_n(canvas.data() + static_cast<size_t>(y) * width + x + part.skipped, part.count, colour);
    }
}

// Copies `count` pixels of a DS screen, from (from_x, from_y) on, to (x, y).
template<class Canvas>
void copy_ds_row(const uint32_t* screen, int from_x, int from_y, Canvas& canvas, int width, int height, int x, int y,
                 int count) {
    if (!screen || from_y < 0 || from_y >= ds_height || !has_row(canvas, width, height, y)) {
        return;
    }
    const RowPart read = part_inside(from_x, count, ds_width);
    const RowPart written = part_inside(x, count, width);
    const int first = std::max(read.skipped, written.skipped);
    const int end = std::min(read.skipped + read.count, written.skipped + written.count);
    if (read.count > 0 && written.count > 0 && end > first) {
        std::copy_n(screen + from_y * ds_width + from_x + first, end - first,
                    canvas.data() + static_cast<size_t>(y) * width + x + first);
    }
}

template<class Canvas>
void set_pixel(Canvas& canvas, int width, int height, int x, int y, uint32_t colour) {
    if (x >= 0 && x < width && has_row(canvas, width, height, y)) {
        canvas[static_cast<size_t>(y) * width + x] = colour;
    }
}

// The pages of ours are all of this size (viewer_clan::width and height).
constexpr int page_width = 384;
constexpr int page_height = 216;

template<class Canvas>
void set_page_pixel(Canvas& page, int x, int y, uint32_t colour) {
    set_pixel(page, page_width, page_height, x, y, colour);
}

} // namespace picture_limits
