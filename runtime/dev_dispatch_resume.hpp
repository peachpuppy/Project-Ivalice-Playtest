#pragma once
// Dispatch holds its last overview without touch targets while the first instructions open.
// The window supplies that picture to dev_video.cpp, even when there are no wide side columns.
#include "dev_picture_limits.hpp"
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace dispatch_resume {

constexpr uint32_t tag = 0x31505344; // DSP1
constexpr int max_hold = 45; // View::board_hold in dev_dispatch_view.hpp
constexpr std::size_t pixels = picture_limits::page_width * picture_limits::page_height;

struct Overview {
    std::vector<uint32_t> picture;
    int held = 0;
    uint64_t shown = 0;
    uint64_t loaded = 0;

    void remember(const std::vector<uint32_t>& canvas, int count, uint64_t frame) {
        if (!frame || count < 1 || count > max_hold || canvas.size() != pixels) {
            *this = {};
            return;
        }
        // A dissolve can still change the displayed picture during the hold.
        if (picture != canvas) {
            picture = canvas;
        }
        held = count;
        shown = frame;
        loaded = 0;
    }

    void append(std::vector<uint32_t>& sides, uint64_t frame) const {
        if (!frame || shown != frame || picture.size() != pixels) {
            return;
        }
        sides.push_back(tag);
        sides.push_back(static_cast<uint32_t>(held));
        sides.insert(sides.end(), picture.begin(), picture.end());
    }

    // Return the bytes left for the caller to validate as a wide picture. Zero means DSP1 alone.
    std::size_t read(const void* data, std::size_t size, std::size_t edges, uint64_t frame) {
        *this = {};
        constexpr std::size_t header_bytes = 2 * sizeof(uint32_t); // tag and number of pictures held
        constexpr std::size_t picture_bytes = pixels * sizeof(uint32_t);
        constexpr std::size_t bytes = header_bytes + picture_bytes;
        if (!data || !frame || size < bytes) {
            return size;
        }
        const auto prefix = size - bytes;
        if (prefix && prefix != edges) {
            return size;
        }
        const auto* start = static_cast<const unsigned char*>(data) + prefix;
        uint32_t marker = 0;
        uint32_t count = 0;
        std::memcpy(&marker, start, sizeof(marker));
        std::memcpy(&count, start + sizeof(marker), sizeof(count));
        if (marker != tag || count < 1 || count > max_hold) {
            return size;
        }
        held = static_cast<int>(count);
        picture.resize(pixels);
        std::memcpy(picture.data(), start + header_bytes, picture_bytes);
        loaded = frame;
        return prefix;
    }

    // A running window shows the saved frame. A new window starts on the next frame.
    int take(std::vector<uint32_t>& target, uint64_t frame) {
        if (!loaded) {
            return 0;
        }
        const bool in_time = frame >= loaded && frame - loaded <= 1;
        const int count = in_time ? held : 0;
        if (in_time) {
            target.swap(picture);
        }
        *this = {};
        return count;
    }
};

inline Overview overview;

} // namespace dispatch_resume
