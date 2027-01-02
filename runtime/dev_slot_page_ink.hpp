#pragma once
// Copies text and small pictures of the DS page without the ground they stand on.
#include <algorithm>
#include <cstdint>

#include "dev_picture_limits.hpp"
#include "dev_slot_page_state.hpp"

namespace viewer_system_slots {

template <class Keep>
inline void copy_ink(const uint32_t* src, Canvas& canvas, Rect from, int x, int y, Keep keep) {
    for (int row = 0; row < from.h; ++row) {
        for (int column = 0; column < from.w; ++column) {
            const auto colour = pixel(src, from.x + column, from.y + row);
            if (keep(colour)) {
                picture_limits::set_page_pixel(canvas, x + column, y + row, colour);
            }
        }
    }
}

// The columns from the first to the last one with ink.
struct Span {
    int x = 0;
    int w = 0; // 0: no ink
};

// Looks for ink inside `box` of a DS picture.
template <class IsInk>
Span find_ink(const uint32_t* src, const Rect& box, IsInk is_ink) {
    int first = 256;
    int last = -1;
    for (int y = box.y; y < box.y + box.h; ++y) {
        for (int x = box.x; x < box.x + box.w; ++x) {
            if (is_ink(pixel(src, x, y))) {
                first = std::min(first, x);
                last = std::max(last, x);
            }
        }
    }
    return last < first ? Span{} : Span{first, last - first + 1};
}

inline bool header_ink(uint32_t colour) {
    return colour != 0x864534 && colour != 0xbe653c && colour != 0xc78655;
}

inline bool name_ink(uint32_t colour) {
    return colour != 0xbe653c && colour != 0xd77555 && colour != 0xe78e5d && colour != 0xc78655;
}

inline bool stat_ink(uint32_t colour) {
    return colour != 0xbe653c && colour != 0x8e342c && colour != 0xb66555 && colour != 0xffffe7;
}

inline bool modal_ink(uint32_t colour) {
    return colour != modal_ground;
}

inline bool empty_heading_ink(uint32_t colour) {
    return colour == 0x1c242c || colour == 0x4d1c24;
}

} // namespace viewer_system_slots
