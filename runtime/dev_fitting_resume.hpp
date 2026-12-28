#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

// The slots screen has no Back icon of its own. Keep only the ink of the last complete button.
// The position, hit area and action always belong to the live page.
namespace fitting_resume {

constexpr uint32_t tag = 0x314b4246; // FBK1
using Ink = std::array<uint32_t, 25 * 13>;

struct Back {
    Ink ink{};
    uint64_t shown = 0;
    uint64_t loaded = 0;

    void append(std::vector<uint32_t>& sides, uint64_t frame) const {
        if (frame && shown == frame && !sides.empty()) {
            sides.push_back(tag);
            sides.insert(sides.end(), ink.begin(), ink.end());
        }
    }

    size_t read(const void* bytes, size_t size, size_t edges, uint64_t frame) {
        *this = {};
        if (!bytes || !edges || !frame || size != edges + sizeof(tag) + sizeof(ink)) {
            return size;
        }
        const auto* tail = static_cast<const unsigned char*>(bytes) + edges;
        uint32_t marker = 0;
        std::memcpy(&marker, tail, sizeof(marker));
        if (marker != tag) return size;
        std::memcpy(ink.data(), tail + sizeof(marker), sizeof(ink));
        loaded = frame;
        return edges;
    }
};

inline Back back;

} // namespace fitting_resume