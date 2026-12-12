#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace viewer_jobs {

// The Jobs controls start below the first 32 scanlines. The unobscured corner
// contains a complete repeat of the roster's diamond floor, including its
// current palette and fade. Keep its native pixel size on the wider canvas.
inline void draw_backdrop(std::vector<uint32_t>& canvas, const uint32_t* wide, int stride) {
    constexpr int width = 384, height = 216, tile = 32, phase = 12;
    canvas.resize(width * height);
    if (!wide || stride < tile) {
        std::fill(canvas.begin(), canvas.end(), 0x003051u);
        return;
    }
    for (int y = 0; y < tile; ++y) {
        const uint32_t* source = wide + y * stride;
        auto row = canvas.begin() + y * width;
        for (int x = 0; x < tile; ++x)
            row[x] = source[(x + phase) % tile] & 0xffffffu;
        for (int x = tile; x < width; x += tile)
            std::copy_n(row, tile, row + x);
    }
    for (int y = tile; y < height; y += tile) {
        const int rows = std::min(tile, height - y);
        std::copy_n(canvas.begin(), rows * width, canvas.begin() + y * width);
    }
}

// The native Jobs list covers the roster. Remember the unobstructed sliver
// from the parent Unit Menu for this visit. An in-menu snapshot may have no
// parent picture, in which case the same live floor fills the gap.
struct RosterBackdrop {
    // Carry the roster all the way behind the right-hand card and down its
    // narrow gutter. A fixed square can end in the middle of a unit's face.
    static constexpr int left=86, top=112, right=156, bottom=216;
    static constexpr int width=right-left, height=bottom-top;
    std::array<uint32_t, width * height> roster{};
    bool available = false;

    void reset() { available = false; }

    void capture(const uint32_t* wide, int stride) {
        const int margin = (stride - 256) / 2;
        if (!wide || margin < 32) { reset(); return; }
        for (int y = 0; y < height; ++y) {
            const uint32_t* row = wide + (83 + y) * stride;
            // The native floor is a 32-pixel horizontal repeat with shading
            // by scanline. Use both floor colours from this exact scanline.
            const uint32_t a = row[0] & 0xffffffu;
            uint32_t b = a;
            for (int i = 1; i < 32 && b == a; ++i) b = row[i] & 0xffffffu;
            for (int x = 0; x < width; ++x) {
                const uint32_t pixel = row[margin + 74 + x] & 0xffffffu;
                // The parent window's HP plate enters the lower-left of this
                // source crop. The Jobs vitals panel covers that portion.
                const bool below_vitals = top+y >= 157 && left+x < 146;
                roster[y * width + x] = below_vitals || pixel == a || pixel == b ? 0 : 0xff000000u | pixel;
            }
        }
        available = true;
    }

    void draw(std::vector<uint32_t>& canvas, const uint32_t* wide, int stride) const {
        draw_backdrop(canvas, wide, stride);
        if (!available) return;
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const uint32_t pixel = roster[y * width + x];
                if (pixel) canvas[(top + y) * 384 + left + x] = pixel & 0xffffffu;
            }
        }
    }
};

} // namespace viewer_jobs
