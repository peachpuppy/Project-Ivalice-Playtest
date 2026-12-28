#pragma once
// What the game keeps on the big world map: the map, the ribbon under it and the regions with their land.
//
// The game draws only what touches the DS picture. The wider picture showed sea where land should be, until the camera
// came near enough and the land appeared at once. The map is one of the parts in dev_page_parts.hpp, and its table names
// every piece with its place, its picture and whether the story has shown it yet. So the missing ones can be drawn as well
// (dev_geometry.cpp).
//
// Read-only, and a page that is half made or damaged gives fewer pieces, never one outside of the map or its texture.
// Layout measured on recorded pictures of three saves, walking and in the skyferry, 2026-12-23.
// Pure logic (tests/dev_world_map_page_test.cpp).
#include "dev_guest_ram.hpp"
#include "dev_page_parts.hpp"
#include <array>
#include <cstdint>

namespace dev_world_map {

struct Rect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

struct Part {
    Rect place;           // on the map, in its own columns and rows
    Rect cell;            // its part of the texture
    uint32_t picture = 0; // parts with the same number share a texture
    bool is_shown = false;
};

constexpr int part_capacity = 32;

struct Page {
    std::array<Part, part_capacity> parts{}; // from the back to the front
    int count = 0;
    int map = -1; // the part that is the map itself
};

using viewer_shop::Ram;

constexpr int map_width = 408;
constexpr int map_height = 256;
constexpr int page_height = 300; // with the ribbon
constexpr Rect texture{0, 0, 512, 256};
constexpr Rect whole_page{0, -1, map_width, page_height + 1}; // the map itself begins one row above

constexpr bool lies_in(const Rect& inner, const Rect& outer) {
    const bool has_size = inner.width > 0 && inner.height > 0;
    const bool fits_across = inner.x >= outer.x && inner.x + inner.width <= outer.x + outer.width;
    const bool fits_down = inner.y >= outer.y && inner.y + inner.height <= outer.y + outer.height;
    return has_size && fits_across && fits_down;
}

// Four signed halves: place and size.
inline Rect read_rect(const Ram& ram, uint32_t address) {
    const auto value = [&](uint32_t index) { return static_cast<int16_t>(ram.u16(address + 2 * index)); };
    return {value(0), value(1), value(2), value(3)};
}

// Reads one entry of the page. False: it is no picture, or not laid out as expected.
inline bool read_part(const Ram& ram, uint32_t entry, uint32_t page, Part& part) {
    constexpr uint32_t shown_flag = 0x40;
    constexpr uint32_t page_mark = 0x24; // every entry points back at this place of its page
    if (ram.u32(entry + 4) != page + page_mark) {
        return false;
    }
    const uint32_t picture = ram.u32(entry + 0x14);
    const uint32_t cells = ram.u32(picture + 8);
    const uint32_t cell_index = ram.u8(entry + 0x1a);
    part.place = read_rect(ram, entry + 0x0c);
    part.cell = read_rect(ram, cells + 8 * cell_index);
    part.picture = picture;
    part.is_shown = (ram.u16(entry + 0x0a) & shown_flag) != 0;
    const bool has_one_size = part.place.width == part.cell.width && part.place.height == part.cell.height;
    return has_one_size && lies_in(part.cell, texture) && lies_in(part.place, whole_page);
}

inline Page read_page(const Ram& ram, uint32_t page) {
    Page result;
    const uint32_t entries = ram.u32(page + 0x28);
    const uint32_t entry_count = ram.u32(page + 0x2c);
    if (entry_count > static_cast<uint32_t>(part_capacity)) {
        return result;
    }
    for (uint32_t i = 0; i < entry_count; ++i) {
        Part part;
        if (!read_part(ram, ram.u32(entries + 4 * i), page, part)) {
            continue; // the plain backing and an empty entry
        }
        if (part.cell.width == map_width && part.cell.height == map_height) {
            result.map = result.count;
        }
        result.parts[static_cast<size_t>(result.count++)] = part;
    }
    return result.map >= 0 ? result : Page{};
}

// The big world map's page, empty when the game has none.
inline Page find_page(const uint8_t* main_ram) {
    constexpr uint32_t size_offset = 0x20;
    constexpr uint32_t map_page_size = map_width | page_height << 16;
    const Ram ram{main_ram};
    for (const viewer_parts::OpenPart& part : viewer_parts::open_parts(ram)) {
        if (ram.u32(part.object + size_offset) == map_page_size) {
            return read_page(ram, part.object);
        }
    }
    return {};
}

} // namespace dev_world_map
