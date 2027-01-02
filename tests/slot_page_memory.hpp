#pragma once
// The game's memory while its Save or Load page is up, authored for the tests of dev_slot_pages.hpp and of our page.
#include "dev_slot_pages.hpp"
#include "message_window_memory.hpp"

class SlotPageMemory : public GameMemory {
public:
    using Kind = viewer_slot_pages::Kind;

    static constexpr uint32_t page_part = 0x02038000;
    static constexpr uint32_t line_part = 0x02038800;
    static constexpr uint32_t record = 0x02039000;
    static constexpr uint32_t pieces = 0x02039200;
    static constexpr uint32_t first_piece = 0x02039300;
    static constexpr uint32_t second_piece = 0x02039400;

    explicit SlotPageMemory(Kind kind = Kind::save, int chosen = 0) {
        namespace pages = viewer_slot_pages;
        constexpr uint32_t standing = 7;
        write(viewer_parts::list_count, 2);
        write(viewer_parts::list, page_part);
        write(viewer_parts::list + 4, line_part);
        write(page_part, pages::page_part_kind);
        write(page_part + 0x78, standing);
        write(line_part, 0x020deb14); // Back button
        write(line_part + 0x78, standing);
        const bool is_save = kind == Kind::save;
        write(page_part + 0x28, pieces);
        write(page_part + 0x2c, 17);
        write(pieces + 4, first_piece);
        write(pieces + 8, second_piece);
        write(first_piece + 0x18, is_save ? 0x1c000302 : 0x1c003433);
        write(second_piece + 0x18, is_save ? 0x1c000603 : 0x1c003534);
        write(pages::record_pointer, record);
        write(record + pages::record_part_offset, page_part);
        choose(chosen);
        set_games(true, true);
    }

    void choose(int slot) {
        write(record + viewer_slot_pages::record_chosen_offset, static_cast<uint32_t>(slot));
    }

    void set_light(int light) {
        write(viewer_slot_pages::screen_brightness, static_cast<uint8_t>(light - viewer_slot_pages::full_light));
    }

    // The oldest entry is one of the first slot that a newer one replaced, as in every played cartridge.
    void set_games(bool first, bool second) {
        set_entry(0, first, false, 0);
        set_entry(1, second, false, 1);
        set_entry(2, true, false, 2); // the game that Quick Save keeps
        set_entry(3, true, true, first ? 0 : 1);
    }

    void leave() { write(viewer_parts::list, 0); }

private:
    void set_entry(uint32_t n, bool is_used, bool is_replaced, uint32_t slot) {
        namespace pages = viewer_slot_pages;
        const uint32_t entry = record + pages::record_entries_offset + n * pages::entry_bytes;
        const uint32_t used = is_used ? 0xff000001u | uint32_t{is_replaced} << 8 | slot << 16 : 0xffff0100u;
        write(entry + pages::entry_used_offset, used);
    }
};
