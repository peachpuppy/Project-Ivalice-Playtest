#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace scaled_composite {
// The Unit Info presentation moves the portrait and can remove windows. Its
// middle must come from the same render as its wings. Keep the original 2D
// composite where there is no 3D coverage, and on every ordinary frame.
template<class PresentColor>
void write_center(uint32_t* dst, const uint32_t* native, const uint32_t* wide,
                  unsigned margin, bool roster, PresentColor present_color) {
    if (!roster) {
        std::copy_n(native, 256, dst + margin);
        return;
    }
    for (unsigned x = 0; x < 256; ++x) {
        const unsigned col = margin + x;
        const uint32_t c = wide[col];
        dst[col] = (c >> 24) ? present_color(c, col) : native[x];
    }
}

// Write one logical pixel's square in the presentation image. The source and
// destination may have different row strides when the game view is cropped.
template<class PresentColor>
void write_block(uint32_t* destination, unsigned destination_stride, unsigned scale,
                 uint32_t native_color, const uint32_t* geometry, unsigned geometry_stride,
                 PresentColor present_color) {
    for (unsigned row = 0; row < scale; ++row) {
        auto* output = destination + static_cast<std::size_t>(row) * destination_stride;
        if (geometry) {
            const auto* input = geometry + static_cast<std::size_t>(row) * geometry_stride;
            for (unsigned x = 0; x < scale; ++x) output[x] = present_color(input[x]);
        } else {
            std::fill_n(output, scale, native_color);
        }
    }
}
}
