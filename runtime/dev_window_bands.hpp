#pragma once
// Cuts a picture with see-through corners into solid pieces. The Windows window (dev_window_win32.cpp) can only copy
// solid rectangles over the scene, so rows that are drawn in the same columns go in one copy, called a band here. The
// middle of a card is a single band; only its rounded corners need more.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace viewer_bands {

struct Picture {
    const uint32_t* pixels = nullptr;
    int width = 0;
    int height = 0;
    uint32_t clear = 0; // this colour is see-through
};

// Rows from `top` up to `bottom`, columns from `left` up to `right`. The end is not part of it.
struct Band {
    int top = 0;
    int bottom = 0;
    int left = 0;
    int right = 0;
};

// The columns of a row without the see-through ones at its two ends.
inline Band band_of_row(const Picture& picture, int row, int hidden_columns) {
    const uint32_t* pixels = picture.pixels + static_cast<size_t>(row) * static_cast<size_t>(picture.width);
    int left = 0;
    int right = picture.width;
    while (left < picture.width && pixels[left] == picture.clear) {
        ++left;
    }
    while (right > left && pixels[right - 1] == picture.clear) {
        --right;
    }
    return {row, row + 1, std::max(left, hidden_columns), right};
}

// Calls draw(band) from top to bottom, for every band that has something in it. The first `hidden_columns` columns are
// left out: a card that slides in from the left is still partly outside.
template <class Draw>
void each_band(const Picture& picture, int hidden_columns, Draw draw) {
    int row = 0;
    while (row < picture.height) {
        Band band = band_of_row(picture, row, hidden_columns);
        while (band.bottom < picture.height) {
            const Band next = band_of_row(picture, band.bottom, hidden_columns);
            if (next.left != band.left || next.right != band.right) {
                break;
            }
            ++band.bottom;
        }
        if (band.right > band.left) {
            draw(band);
        }
        row = band.bottom;
    }
}

// The pixels of a band alone, row after row.
inline void copy_band(const Picture& picture, const Band& band, std::vector<uint32_t>& pixels) {
    const size_t width = static_cast<size_t>(band.right - band.left);
    pixels.resize(width * static_cast<size_t>(band.bottom - band.top));
    uint32_t* target = pixels.data();
    for (int row = band.top; row < band.bottom; ++row) {
        const size_t start = static_cast<size_t>(row) * static_cast<size_t>(picture.width);
        std::memcpy(target, picture.pixels + start + band.left, width * sizeof(uint32_t));
        target += width;
    }
}

} // namespace viewer_bands
