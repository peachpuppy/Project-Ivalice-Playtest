#pragma once
// The canvas for what lies over the 16:9 picture while units are placed and beside the turn queue, in card pixels.
#include <algorithm>
#include <cstdint>
#include <vector>
#include "dev_window_strip.hpp"

namespace viewer_roster {

using viewer_strip::Bits;

// The whole 16:9 picture.
constexpr int grid_w = 384;
constexpr int grid_h = 216;
constexpr uint32_t clear = 0xff000000u; // not drawn, the same value as viewer_law::card_clear

// The way from one place to another in n steps: quick at first, then it settles.
inline int eased(int from, int to, unsigned step, unsigned n) {
    if (step >= n) {
        return to;
    }
    const int64_t all = n;
    const int64_t left = all - step;
    return from + static_cast<int>((to - from) * (all * all * all - left * left * left) / (all * all * all));
}

struct Canvas {
    std::vector<uint32_t> px = std::vector<uint32_t>(static_cast<size_t>(grid_w * grid_h), clear);
    // Only this part is drawn on.
    int x0 = 0;
    int y0 = 0;
    int x1 = grid_w;
    int y1 = grid_h;
    // Where (0, 0) of the drawing functions lies.
    int ox = 0;
    int oy = 0;

    void put(int x, int y, uint32_t colour) { set(x, y, colour & 0xffffffu); }

    void erase(int x, int y) { set(x, y, clear); }

    void rect(int x, int y, int w, int h, uint32_t colour) {
        for (int row = 0; row < h; ++row) {
            for (int column = 0; column < w; ++column) {
                put(x + column, y + row, colour);
            }
        }
    }

    void bits(const Bits& picture, int x, int y) {
        for (int row = 0; row < picture.h; ++row) {
            for (int column = 0; column < picture.w; ++column) {
                if (const uint32_t pixel = picture.get(column, row)) {
                    put(x + column, y + row, pixel);
                }
            }
        }
    }

private:
    void set(int x, int y, uint32_t value) {
        x += ox;
        y += oy;
        if (x >= x0 && x < x1 && y >= y0 && y < y1) {
            px[static_cast<size_t>(y * grid_w + x)] = value;
        }
    }
};

} // namespace viewer_roster
