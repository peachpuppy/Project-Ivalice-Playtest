#pragma once
// What all pages of the Pub are drawn with: places and colours, the DS picture that is read, how far a page on its way
// still has to go, boxes, and the copying of pixels from the DS picture to our card.
// Used by the other dev_pub_*.hpp files of viewer_pub_cards.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "dev_picture_limits.hpp"
#include "dev_window_clan.hpp"

namespace viewer_pub_cards {

using Canvas = std::vector<uint32_t>;
using viewer_clan::height;
using viewer_clan::Layout;
using viewer_clan::Rect;
using viewer_clan::width;
constexpr uint32_t clear = 0xffffffffu;    // not drawn: the live picture shows
constexpr uint32_t outside = 0xff000000u;  // a point beyond the picture
constexpr int added_columns = width - 256; // 128 new columns between the titles and the numbers
constexpr int list_rows = 7;
constexpr int row_top = 44;
constexpr int row_step = 16;
constexpr uint32_t panel_colour = 0xa24d38;
constexpr uint32_t outer_rim_colour = 0xbe7d41;
constexpr uint32_t inner_rim_colour = 0xb66141;
constexpr uint32_t heading_band_colour = 0x4d1c1c;
constexpr uint32_t heading_colour = 0xc78665;
constexpr uint32_t pill_rim_colour = 0xcf653c;
constexpr uint32_t pill_colour = 0xff7d4d;

// The picture the card reads, in DS lower-screen coordinates. The pages slide in and out over the lower screen's
// top and bottom edge, so it shows every step of the way.
struct DsPicture {
    const uint32_t* pixels = nullptr;

    bool has(int x, int y) const { return pixels && x >= 0 && x < 256 && y >= 0 && y < 192; }

    uint32_t at(int x, int y) const {
        return has(x, y) ? pixels[static_cast<size_t>(y) * 256 + x] & 0xffffffu : outside;
    }
};

// Where a piece is compared with its settled place (DS pixels), and that move on the card grid.
struct Offset {
    bool on = false;
    int dx = 0;
    int dy = 0;

    bool rest() const { return on && !dx && !dy; }

    int card_dx() const { return (dx * width + (dx < 0 ? -171 : 171)) / 342; }

    int card_dy() const { return (dy * height + (dy < 0 ? -96 : 96)) / 192; }

    // The list panel and a notice's page rise from below. On the DS they pass behind the footers, which hide a part of
    // their words; the card's footers stand lower. Going nearly twice as far, and 11 more from the 11th pixel on, each
    // row the DS hides (Y Sort from row 177, PAGE from 167, B from 173) is still under the card's own footer or below
    // its picture, so no line comes in with a gap. The steps still get smaller all the way in.
    int card_rise() const { return (dy * 9 + 2) / 5 + std::clamp(dy, 0, 11); }
};

inline void fill_rect(Canvas& canvas, int x, int y, int w, int h, uint32_t colour) {
    const int first_x = std::max(x, 0);
    const int end_x = std::min(x + w, width);
    const int first_y = std::max(y, 0);
    const int end_y = std::min(y + h, height);
    for (int row = first_y; row < end_y; ++row) {
        if (end_x > first_x) {
            std::fill_n(canvas.data() + static_cast<size_t>(row) * width + first_x, end_x - first_x, colour);
        }
    }
}

inline void fill_rounded_rect(Canvas& canvas, int x, int y, int w, int h, int radius, uint32_t colour) {
    for (int row = 0; row < h; ++row) {
        const int inset = viewer_clan::rounded_inset(row, h, radius);
        fill_rect(canvas, x + inset, y + row, w - 2 * inset, 1, colour);
    }
}

template <class IsWanted>
inline void copy_pixels(const DsPicture& ds, Canvas& canvas, Rect source, int x, int y, IsWanted is_wanted) {
    for (int row = 0; row < source.h; ++row) {
        const int canvas_y = y + row;
        if (canvas_y < 0 || canvas_y >= height) {
            continue;
        }
        for (int column = 0; column < source.w; ++column) {
            const int canvas_x = x + column;
            if (canvas_x < 0 || canvas_x >= width) {
                continue;
            }
            const uint32_t pixel = ds.at(source.x + column, source.y + row);
            if (pixel != outside && is_wanted(pixel)) {
                picture_limits::set_page_pixel(canvas, canvas_x, canvas_y, pixel);
            }
        }
    }
}

inline bool is_letter(uint32_t pixel) {
    // Bright and dimmed lettering with its outline, and the numbers' cream ink.
    return pixel == 0xdfd7cf || pixel == 0xffffe7 || pixel == 0x3c1c1c || pixel == 0x6d6965 || pixel == 0x1c0c0c;
}

} // namespace viewer_pub_cards
