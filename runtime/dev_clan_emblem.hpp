#pragma once
// The clan's symbol: a wing with a wheel on a dark blue round plate, at the top left of the DS clan sheet.
// Its colours run through a rainbow all the time. Used by the Clan Menu (dev_window_clan.hpp) and by the clan page on the
// map (dev_window_clan_page.hpp).
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace viewer_clan {

// The plate, counted from the sheet's top left corner. The DS sheet cuts it at the top and at the left. Here it is whole.
constexpr int crest_h = 48, disc_x = 17, disc_y = 18, disc_r = 18;
constexpr uint32_t disc_blue = 0x282859u, crest_line = 0x080818u;

inline bool in_disc(int x, int y) {
    const int from_middle_x = x - disc_x, from_middle_y = y - disc_y;
    return from_middle_x * from_middle_x + from_middle_y * from_middle_y <= disc_r * disc_r + disc_r;
}

// The wing's fifteen colours are all vivid. The sheet around it is pale, except for its one deep green.
inline bool crest_ink(uint32_t pixel) {
    constexpr int vivid = 100, sheet_green_red = 0x18, sheet_green_green = 0x92, sheet_green_blue = 0x79, tolerance = 8;

    pixel &= 0xffffffu;
    if (pixel == crest_line) {
        return true;
    }
    const int red = pixel >> 16 & 255, green = pixel >> 8 & 255, blue = pixel & 255;
    const bool is_sheet_green = std::abs(red - sheet_green_red) <= tolerance &&
                                std::abs(green - sheet_green_green) <= tolerance &&
                                std::abs(blue - sheet_green_blue) <= tolerance;
    return std::max({red, green, blue}) - std::min({red, green, blue}) >= vivid && !is_sheet_green;
}

// `left`, `top`: where the sheet's top left pixel would be. The plate reaches one pixel further left.
inline void crest(const uint32_t* upper, std::vector<uint32_t>& canvas, int left, int top) {
    constexpr int canvas_w = 384, canvas_h = 216, screen_w = 256;

    const auto put = [&](int x, int y, uint32_t pixel) {
        if (x >= 0 && y >= 0 && x < canvas_w && y < canvas_h) {
            canvas[static_cast<size_t>(y) * canvas_w + x] = pixel;
        }
    };
    for (int y = disc_y - disc_r; y <= disc_y + disc_r; ++y) {
        for (int x = disc_x - disc_r; x <= disc_x + disc_r; ++x) {
            if (in_disc(x, y)) {
                put(left + x, top + y, disc_blue);
            }
        }
    }
    for (int y = 0; y < crest_h; ++y) {
        for (int x = 2; x < 40; ++x) {
            const uint32_t pixel = upper[y * screen_w + x];
            if (crest_ink(pixel)) {
                put(left + x, top + y, pixel & 0xffffffu);
            }
        }
    }
}

} // namespace viewer_clan
