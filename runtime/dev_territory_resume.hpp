// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Territory borrows the sheet seen earlier on Clan Home. Only that sheet is missing on a fresh load.
// The Clan window still draws the map, description and buttons from the live game.
#include "dev_picture_limits.hpp"
#include <cstdint>
#include <cstring>
#include <vector>

namespace territory_resume {
using Picture = std::vector<uint32_t>;
constexpr uint32_t tag = 0x31505254; // TRP1
constexpr std::size_t pixels = picture_limits::ds_width * picture_limits::ds_height;

struct Paper {
    Picture sheet;
    uint64_t shown = 0;
    uint64_t loaded = 0;

    void remember(const Picture& original, uint64_t frame) {
        if (!frame || original.size() != pixels) return;
        // The sheet is fixed for the whole visit. Avoid a copy on every map movement.
        if (sheet.empty() || frame != shown + 1) sheet = original;
        shown = frame;
    }

    void append(Picture& scene, uint64_t frame) const {
        if (!frame || shown != frame || sheet.size() != pixels) return;
        scene.push_back(tag);
        scene.insert(scene.end(), sheet.begin(), sheet.end());
    }

    std::size_t read(const void* data, std::size_t bytes, std::size_t edges, uint64_t frame) {
        *this = {};
        constexpr std::size_t size = (1 + pixels) * sizeof(uint32_t);
        if (!data || !frame || bytes < size) return bytes;
        const std::size_t prefix = bytes - size;
        if (prefix && prefix != edges) return bytes;

        const auto* start = static_cast<const unsigned char*>(data) + prefix;
        uint32_t marker;
        std::memcpy(&marker, start, sizeof(marker));
        if (marker != tag) return bytes;
        sheet.resize(pixels);
        std::memcpy(sheet.data(), start + sizeof(marker), pixels * sizeof(uint32_t));
        loaded = frame;
        return prefix;
    }

    // A running window draws the saved frame. A new one starts with the next frame.
    void restore(Picture& original, uint64_t frame) {
        if (!loaded) return;
        if (frame >= loaded && frame - loaded <= 1) original.swap(sheet);
        *this = {};
    }
};

inline Paper paper;
} // namespace territory_resume
