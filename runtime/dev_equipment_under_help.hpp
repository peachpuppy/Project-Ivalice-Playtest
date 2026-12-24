#pragma once
// Change Equipment: the lower screen as it is under the open Help box, for the view in dev_party_equipment_view.hpp.
// Only the first two slots come from the second drawing (dev_video_page_under_help), the rest is the lower screen itself.
// Around those slots both must be the same picture; one of another moment is refused.
#include "dev_page_under_help.hpp"
#include "dev_window_layout.hpp"
#include "dev_window_shop.hpp"
#include <cstdint>
#include <vector>

namespace viewer_party_equipment {

constexpr viewer_layout::Rect help_window{2, 4, 252, 72}; // where the page's Help stands; the reader knows no other place

struct PageUnderHelp {
    int (*source)(uint32_t* pixels) = nullptr;
    std::vector<uint32_t> screen;
    std::vector<uint32_t> drawing;
    int different_pixels = 0; // around the covered slots, when the picture was refused

    // The lower screen without the box, or nullptr.
    const uint32_t* picture(const uint32_t* lower_screen) {
        different_pixels = 0;
        drawing.resize(256 * 192);
        if (!source || !source(drawing.data())) {
            return nullptr;
        }
        screen.assign(lower_screen, lower_screen + 256 * 192);
        const page_under_help::Window& part = page_under_help::drawn_part;
        for (int y = part.y; y < part.y + part.rows; ++y) {
            for (int x = part.x; x < part.x + part.columns; ++x) {
                const bool is_under_box = x >= help_window.x && x < help_window.x + help_window.w &&
                                          y >= help_window.y && y < help_window.y + help_window.h;
                const uint32_t drawn = viewer_shop::px(drawing.data(), x, y);
                if (is_under_box) {
                    screen[y * 256 + x] = drawn;
                } else {
                    different_pixels += drawn != viewer_shop::px(lower_screen, x, y);
                }
            }
        }
        return different_pixels ? nullptr : screen.data();
    }
};

} // namespace viewer_party_equipment
