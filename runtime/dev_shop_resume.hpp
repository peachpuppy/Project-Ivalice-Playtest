#pragma once
// Item Info covers the stock list that supplies its icon and description.
// The shop card lends a complete list to dev_video.cpp for a settled Item Info state.
#include "dev_picture_limits.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace shop_resume {

constexpr uint32_t tag = 0x314c4853; // SHL1
constexpr uint32_t border_tag = 0x31424853; // SHB1
constexpr std::size_t pixels = 256 * 192;
using Picture = std::vector<uint32_t>;

// Only these strips of the frozen room are visible around the rounded card.
// The live room takes over as soon as the renderer supplies the shop without its menus.
constexpr int width = picture_limits::page_width;
constexpr int height = picture_limits::page_height;
constexpr int top = 2;
constexpr int edge = 9;
constexpr int border_pixels = 2 * (width * top + (height - 2 * top) * edge);

struct Stock {
    Picture list, border;
    void keep_border(const Picture& room) {
        border.clear();
        border.reserve(border_pixels);
        for (int y = 0; y < height; ++y) {
            const int count = y < top || y >= height - top ? width / 2 : edge;
            const auto line = room.begin() + y * width;
            border.insert(border.end(), line, line + count);
            border.insert(border.end(), line + width - count, line + width);
        }
    }

    void draw_border(Picture& room) const {
        auto source = border.begin();
        for (int y = 0; y < height; ++y) {
            const int count = y < top || y >= height - top ? width / 2 : edge;
            const auto line = room.begin() + y * width;
            std::copy_n(source, count, line);
            std::copy_n(source + count, count, line + width - count);
            source += count * 2;
        }
    }

    uint32_t item = 0;
    uint32_t mode = 0;
    uint64_t shown = 0;
    uint64_t loaded = 0;

    // On the list the live screen supplies every row. On Item Info the last list is hidden.
    void remember(const Picture* picture, const Picture& room, uint32_t id, uint32_t action, uint64_t frame) {
        if (!id || !action || !frame || (picture && picture->size() != pixels) || room.size() != width * height) {
            *this = {};
            return;
        }
        const bool new_page = picture ? list.empty() || id != item : !list.empty();
        if (frame != shown + 1 || action != mode || new_page || border.empty()) {
            if (picture) list = *picture;
            else list.clear();
            keep_border(room);
        }
        item = id;
        mode = action;
        shown = frame;
        loaded = 0;
    }

    void append(Picture& edges, uint64_t frame) const {
        if (!frame || frame != shown || edges.empty() || border.size() != border_pixels) return;
        edges.insert(edges.end(), {list.empty() ? border_tag : tag, item, mode});
        edges.insert(edges.end(), list.begin(), list.end());
        edges.insert(edges.end(), border.begin(), border.end());
    }

    std::size_t read(const void* data, std::size_t bytes, std::size_t edges, uint64_t frame) {
        *this = {};
        constexpr std::size_t border_bytes = (3 + border_pixels) * sizeof(uint32_t);
        constexpr std::size_t full_bytes = border_bytes + pixels * sizeof(uint32_t);
        if (!data || !edges || !frame || bytes < edges) return bytes;
        const bool list_visible = bytes - edges == border_bytes;
        if (!list_visible && bytes - edges != full_bytes) return bytes;
        uint32_t header[3];
        const auto* start = static_cast<const unsigned char*>(data) + edges;
        std::memcpy(header, start, sizeof(header));
        if (header[0] != (list_visible ? border_tag : tag) || !header[1] || !header[2]) return bytes;
        item = header[1];
        mode = header[2];
        loaded = frame;
        const auto* source = start + sizeof(header);
        if (!list_visible) {
            list.resize(pixels);
            std::memcpy(list.data(), source, pixels * sizeof(uint32_t));
            source += pixels * sizeof(uint32_t);
        }
        border.resize(border_pixels);
        std::memcpy(border.data(), source, border_pixels * sizeof(uint32_t));
        return edges;
    }

    void take(Picture& picture, Picture& room, uint32_t id, uint32_t action, uint64_t frame) {
        if (!loaded) return;
        if (frame >= loaded && frame - loaded <= 1 && item == id && mode == action) {
            if (!list.empty()) picture.swap(list);
            if (room.size() == width * height) draw_border(room);
        }
        *this = {};
    }
};

inline Stock stock;

} // namespace shop_resume
