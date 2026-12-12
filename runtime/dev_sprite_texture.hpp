#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace sprite_texture {
// DS direct-color textures are power-of-two rectangles. A 32x16 part drawn at
// 3x occupies 96x48 texels in a 128x64 rectangle, with transparent padding.
constexpr unsigned size_code(unsigned pixels) {
    unsigned code = 0;
    while ((8u << code) < pixels) ++code;
    return code;
}
constexpr unsigned extent(unsigned pixels) { return 8u << size_code(pixels); }
constexpr unsigned bytes(unsigned w,unsigned h) { return 2u*extent(w)*extent(h); }
inline void store(uint8_t* output,unsigned w,unsigned h,const uint16_t* art) {
    if (extent(w)==w && extent(h)==h) {
        std::memcpy(output,art,static_cast<size_t>(w)*h*2u);
        return;
    }
    std::memset(output,0,bytes(w,h));
    for (unsigned y=0;y<h;++y)
        std::memcpy(output+static_cast<size_t>(y)*extent(w)*2u,art+static_cast<size_t>(y)*w,w*2u);
}
}
