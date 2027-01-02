#pragma once
// The portrait of the unit at the lower left of the roster: which of the game's portraits is on the lower screen, and
// where. The Dispatch pages ask for it to move the portrait to its place in the 16:9 picture. The catalog comes from
// the player's own game (dev_widescreen_assets.hpp).

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace viewer_jobs_portrait {

struct Sample {
    unsigned screen;
    uint32_t colour;
};

struct Portrait {
    unsigned width;
    unsigned height;
    // where the game draws it on the DS lower screen
    unsigned left = 0;
    unsigned top = 0;
    std::vector<uint8_t> pixels;
    std::vector<Sample> samples;
};

class Catalog {
    using Palette = std::array<uint32_t, 256>;

    std::vector<Portrait> portraits;

    static unsigned read_u16(const uint8_t* p) { return p[0] | unsigned(p[1]) << 8; }

    static Palette read_palette(const uint8_t* colours) {
        Palette palette;
        for (unsigned index = 0; index < palette.size(); ++index) {
            const unsigned colour = read_u16(colours + index * 2);
            auto expand = [colour](int shift) {
                const unsigned level = colour >> shift & 31;
                return level << 3 | level >> 2;
            };
            palette[index] = expand(0) << 16 | expand(5) << 8 | expand(10);
        }
        return palette;
    }

    // Compared is only the part of the portrait that nothing covers: over the plate with name and HP, left of the list
    // of jobs. The colours belong to it, because two units can have the same face in other colours.
    static void take_samples(Portrait& face, const Palette& palette) {
        for (unsigned y = 105; y < 145; y += 3) {
            if (y < face.top || y >= face.top + face.height) {
                continue;
            }
            for (unsigned x = 0; x < 52; x += 3) {
                if (x < face.left || x >= face.left + face.width) {
                    continue;
                }
                const unsigned index = face.pixels[(y - face.top) * face.width + x - face.left];
                if (index) {
                    face.samples.push_back({y * 256 + x, palette[index] & compared_bits});
                }
            }
        }
    }

    // In the file: left, top, width and height, the 256 colours, then one byte for each pixel.
    static constexpr size_t place_bytes = 8;
    static constexpr size_t header_bytes = place_bytes + 2 * 256;
    static constexpr uint32_t compared_bits = 0xf8f8f8; // the DS has 5 bits for a colour
    static constexpr size_t fewest_samples = 32;        // fewer cannot tell two faces apart

    // Reads the portrait at `position` and moves on behind it. False: the file is damaged.
    static bool read_portrait(const uint8_t* data, size_t size, size_t& position, Portrait& face) {
        if (size - position < header_bytes) {
            return false;
        }
        const auto* header = data + position;
        face.left = read_u16(header);
        face.top = read_u16(header + 2);
        face.width = read_u16(header + 4);
        face.height = read_u16(header + 6);
        if (!face.width || !face.height || face.left + face.width > 256 || face.top + face.height > 192) {
            return false;
        }
        const size_t area = face.width * face.height;
        position += header_bytes;
        if (size - position < area) {
            return false;
        }
        face.pixels.assign(data + position, data + position + area);
        position += area;
        take_samples(face, read_palette(header + place_bytes));
        return true;
    }

    static bool shows(const uint32_t* lower, const Portrait& face) {
        return std::all_of(face.samples.begin(), face.samples.end(), [&](const Sample& sample) {
            return (lower[sample.screen] & compared_bits) == sample.colour;
        });
    }

public:
    bool set(const uint8_t* data, size_t size) {
        portraits.clear();
        if (!data || size < 2) {
            return false;
        }
        constexpr unsigned most_portraits = 512;
        const unsigned count = read_u16(data);
        if (!count || count > most_portraits) {
            return false;
        }
        std::vector<Portrait> parsed;
        parsed.reserve(count);
        size_t position = 2;
        for (unsigned number = 0; number < count; ++number) {
            Portrait face{};
            if (!read_portrait(data, size, position, face)) {
                return false;
            }
            if (face.samples.size() >= fewest_samples) {
                parsed.push_back(std::move(face));
            }
        }
        if (position != size || parsed.empty()) {
            return false;
        }
        portraits.swap(parsed);
        return true;
    }

    // The portrait on the lower screen. None if two of them would fit.
    const Portrait* match(const uint32_t* lower) const {
        if (!lower) {
            return nullptr;
        }
        const Portrait* selected = nullptr;
        for (const auto& face : portraits) {
            if (!shows(lower, face)) {
                continue;
            }
            if (selected) {
                return nullptr;
            }
            selected = &face;
        }
        return selected;
    }
};

} // namespace viewer_jobs_portrait
