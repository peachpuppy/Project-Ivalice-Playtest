#pragma once
// The window that a part of the game's pages draws in: its place and size on the DS screen, from game memory.
// Used for the lists of the Clan Menu (dev_clan_menu_list.hpp, dev_clan_law_list.hpp).
#include "dev_page_parts.hpp"
#include "dev_window_layout.hpp"

namespace viewer_parts {

// The game takes memory for a part and, directly after it, for the part's window. Each piece of memory starts with a
// header: a mark ("UD" for a piece in use), its size, the piece before it and the piece after it.
constexpr uint32_t header_size = 0x10;
constexpr uint32_t header_next = 0x0c;
constexpr uint16_t used_piece_mark = 0x5544;

// The window's place on the DS screen, four 16-bit numbers from here.
constexpr uint32_t window_x = 0x10;
constexpr uint32_t window_y = 0x12;
constexpr uint32_t window_width = 0x14;
constexpr uint32_t window_height = 0x16;

// A bit of the part's state (+0x78): the game has given the memory of the window back.
constexpr uint32_t part_state = 0x78;
constexpr uint32_t window_is_gone = 0x80;

struct PartWindow {
    bool exists = false;
    viewer_layout::Rect place{};
};

inline PartWindow window_of(const Ram& ram, uint32_t part) {
    if (!part || !ram.ok(part, part_state + 4) || (ram.u32(part + part_state) & window_is_gone)) return {};

    const uint32_t header = ram.u32(part - header_size + header_next);
    if (!ram.ok(header, header_size + window_height + 2) || ram.u16(header) != used_piece_mark) return {};

    const uint32_t window = header + header_size;
    const auto number = [&](uint32_t at) { return static_cast<int>(static_cast<int16_t>(ram.u16(window + at))); };
    return {true, {number(window_x), number(window_y), number(window_width), number(window_height)}};
}

} // namespace viewer_parts
