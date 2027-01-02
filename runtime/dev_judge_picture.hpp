#pragma once
// The Judge as the DS shows him beside the law, for the Judge card (dev_law_card.hpp).
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace viewer_law {

// 32x40 on the DS upper screen (a 32x32 sprite over a 32x8 one), from the asset file ('JDGB' tiles, 'JDGP' palette; the
// game's Unit Info archive).
struct JudgeArt {
    static constexpr int w = 32;
    static constexpr int h = 40;
    static constexpr int tile_count = 20;
    std::vector<uint8_t> data;
    std::array<uint32_t, 16> rgb{};

    bool ok() const { return data.size() == static_cast<size_t>(tile_count * 32); }

    bool set(const uint8_t* tile_data, size_t tile_data_size, const uint8_t* palette, size_t palette_size) {
        data.clear();
        if (!tile_data || !palette || tile_data_size != static_cast<size_t>(tile_count * 32) || palette_size != 32) {
            return false;
        }
        for (size_t i = 0; i < 16; ++i) {
            const unsigned colour = static_cast<unsigned>(palette[2 * i] | palette[2 * i + 1] << 8);
            auto channel = [&](int shift) {
                const unsigned five_bits = (colour >> shift) & 31u;
                return (five_bits << 3) | (five_bits >> 2);
            };
            rgb[i] = channel(0) << 16 | channel(5) << 8 | channel(10);
        }
        data.assign(tile_data, tile_data + tile_data_size);
        return true;
    }

    int at(int x, int y) const { // colour index, 0 = transparent
        if (!ok() || x < 0 || y < 0 || x >= w || y >= h) {
            return 0;
        }
        const int tile = y < 32 ? (y / 8) * 4 + x / 8 : 16 + x / 8;
        const uint8_t two_pixels = data[static_cast<size_t>(tile * 32 + (y % 8) * 4 + (x % 8) / 2)];
        return x & 1 ? two_pixels >> 4 : two_pixels & 15;
    }
};

} // namespace viewer_law
