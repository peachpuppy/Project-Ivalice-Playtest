#pragma once
// The game's Save and Load pages as its memory has them: which one is up, how bright it is, which slot is chosen, which
// slots hold a game, and what the message or question over them is doing. dev_system_slots.hpp draws our page from this
// and takes only the art (letters, icons, numbers) from the screens. Nothing here looks at a colour.
//
// Found by comparing recordings of both pages in English, French and Spanish; see docs/DEV_LOG.md, 2026-12-23.
#include "dev_message_windows.hpp"
#include "dev_page_parts.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

namespace viewer_slot_pages {
using Ram = viewer_shop::Ram;

// The page is one of the game's parts, in the list from its first dark picture to its last one.
constexpr uint32_t page_part_kind = 0x0213350c;

// The page's own record. Its second word points back to the page's part.
constexpr uint32_t record_pointer = 0x02134e6c;
constexpr uint32_t record_part_offset = 0x04;
constexpr uint32_t record_chosen_offset = 0x20;
constexpr uint32_t record_entries_offset = 0x60;
constexpr uint32_t record_bytes = 0x110;

// The four newest entries of the cartridge's list of saved games, as the page read it. An entry that a newer one of the
// same slot replaced stays in the list and is marked.
constexpr uint32_t entry_count = 4;
constexpr uint32_t entry_bytes = 0x2c;
constexpr uint32_t entry_used_offset = 4;
constexpr uint32_t entry_replaced_offset = 5;
constexpr uint32_t entry_slot_offset = 6;

// How much darker than normal the lower screen is: 0 to -16.
constexpr uint32_t screen_brightness = 0x0212ee00;
constexpr int full_light = 16;

constexpr int slot_count = 2;

enum class Kind { none, save, load };

struct Page {
    Kind kind = Kind::none;
    int light = 0; // 0 black, 16 full
    int chosen = 0;
    std::array<bool, slot_count> has_game{};
    viewer_message_windows::MessageWindow window{}; // the message or question; size 0: none

    bool is_fully_lit() const { return kind != Kind::none && light == full_light; }
};

// The button line's word at +0x5c varies with the time of entry. The page's two background bands
// identify Save and Load in all 257 recorded pages, including Continue, fades and confirmations.
// See dev_page_parts.hpp for the layout of a part and its piece table.
inline Kind read_kind(const Ram& memory, uint32_t page) {
    constexpr uint32_t table_offset = 0x28;
    constexpr uint32_t count_offset = 0x2c;
    constexpr uint32_t most_pieces = 1024;
    constexpr uint32_t value_offset = 0x18;
    constexpr uint32_t pointer_bytes = 4;
    const uint32_t table = memory.u32(page + table_offset);
    const uint32_t count = memory.u32(page + count_offset);
    if (count < 3 || count > most_pieces || table % pointer_bytes || !memory.ok(table, count * pointer_bytes)) {
        return Kind::none;
    }
    const auto piece_value = [&](uint32_t index) -> uint16_t {
        const uint32_t piece = memory.u32(table + index * pointer_bytes);
        if (piece % pointer_bytes || !memory.ok(piece, value_offset + sizeof(uint16_t))) {
            return 0;
        }
        return memory.u16(piece + value_offset);
    };
    const uint16_t upper_band = piece_value(1);
    const uint16_t lower_band = piece_value(2);
    if (upper_band == 0x0302 && lower_band == 0x0603) {
        return Kind::save;
    }
    if (upper_band == 0x3433 && lower_band == 0x3534) {
        return Kind::load;
    }
    return Kind::none;
}

inline std::array<bool, slot_count> read_games(const Ram& memory, uint32_t record) {
    std::array<bool, slot_count> has_game{};
    for (uint32_t n = 0; n < entry_count; ++n) {
        const uint32_t entry = record + record_entries_offset + n * entry_bytes;
        const bool is_current = memory.u8(entry + entry_used_offset) == 1 && memory.u8(entry + entry_replaced_offset) == 0;
        const uint32_t slot = memory.u8(entry + entry_slot_offset);
        if (is_current && slot < slot_count) {
            has_game[slot] = true;
        }
    }
    return has_game;
}

// 0 black, 16 full.
inline int read_light(const Ram& memory) {
    return std::clamp(full_light + static_cast<int8_t>(memory.u8(screen_brightness)), 0, full_light);
}

inline Page read_page(const Ram& memory) {
    if (!memory.p) {
        return {};
    }
    const uint32_t record = memory.u32(record_pointer);
    if (record % 4 != 0 || !memory.ok(record, record_bytes)) {
        return {};
    }
    const viewer_parts::Part part = viewer_parts::find(memory, page_part_kind);
    if (part.object == 0 || memory.u32(record + record_part_offset) != part.object) {
        return {};
    }
    const uint32_t chosen = memory.u32(record + record_chosen_offset);
    if (chosen >= slot_count) {
        return {};
    }
    Page page;
    page.kind = read_kind(memory, part.object);
    page.light = read_light(memory);
    page.chosen = static_cast<int>(chosen);
    page.has_game = read_games(memory, record);
    page.window = viewer_message_windows::only_window(memory);
    return page;
}

// Memory is one picture ahead of the screens: `now` is what the screens of this picture show.
using SeenPage = viewer_parts::Seen<Page>;

} // namespace viewer_slot_pages
