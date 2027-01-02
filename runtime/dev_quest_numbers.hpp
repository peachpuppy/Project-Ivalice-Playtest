#pragma once
// Which quests, notices or rumors a list has in view, by the game's own numbers.
//
// Several quests can have the same title ("Hunting Season" is the title of 14), so the title on the screen alone does
// not always say which text belongs to it. The number does. It is the place of the title in the game's text files.
//
// How we know: the lists were recorded picture by picture, each with the game's memory. The numbers of the titles on the
// screen stand there one after the other, in one place of the 4 MB, and the game's own record of the list points at it.
// Which bytes are the cursor, the first row and the tab was found by pressing the keys that change them.
//
// Memory is one picture ahead of the DS screens: use viewer_parts::Seen (dev_page_parts.hpp).
#include "dev_guest_ram.hpp"
#include <array>
#include <cstddef>

namespace dev_quest_numbers {
enum class Kind : uint8_t { quest, notice, rumor };

struct Listed {
    Kind kind = Kind::quest;
    int number = -1; // -1: not known
    bool is_known() const { return number >= 0; }
};

constexpr int rows_in_view = 7;
struct ListInView {
    Kind kind = Kind::quest;
    std::array<int, rows_in_view> numbers{-1, -1, -1, -1, -1, -1, -1};

    Listed at(int row) const {
        if (row < 0 || row >= rows_in_view) return {};
        return {kind, numbers[static_cast<std::size_t>(row)]};
    }
};

// Each of the two screens has a fixed place with the address of its block. It is 0 while the screen is closed.
constexpr uint32_t pub_block_pointer = 0x02131b80;
constexpr uint32_t clan_block_pointer = 0x02132408;

// The block of an open screen.
constexpr uint32_t block_page = 0x00;     // one byte, in the clan block: which page is open
constexpr uint32_t block_tab = 0x0d;      // one byte: which tab is open
constexpr uint32_t block_items = 0x0e;    // the numbers of all tabs, two bytes for a quest, one for the others
constexpr uint32_t block_records = 0x410; // one record for each tab
constexpr uint32_t record_bytes = 12;
constexpr int most_tabs = 3;
constexpr uint32_t block_bytes = block_records + most_tabs * record_bytes;

// The record of a tab.
constexpr uint32_t record_count = 2;     // half-word: entries in the whole list
constexpr uint32_t record_first_row = 4; // half-word: the entry in the first row in view
constexpr uint32_t record_items = 8;     // address of the first number

constexpr int clan_page_quests = 0;
constexpr int clan_page_primer = 3;

inline ListInView read_block(viewer_shop::Ram ram, uint32_t block, Kind kind) {
    const int tab = ram.u8(block + block_tab);
    if (tab >= most_tabs) return {};
    const uint32_t record = block + block_records + static_cast<uint32_t>(tab) * record_bytes;
    const uint32_t count = ram.u16(record + record_count);
    const uint32_t first = ram.u16(record + record_first_row);
    const uint32_t items = ram.u32(record + record_items);
    const uint32_t item_bytes = kind == Kind::quest ? 2 : 1;
    const uint32_t room = block_records - block_items;
    if (items < block + block_items || items - (block + block_items) > room) return {};
    if (count * item_bytes > block + block_records - items) return {};

    ListInView list;
    list.kind = kind;
    for (uint32_t row = 0; row < rows_in_view && first + row < count; ++row) {
        const uint32_t item = items + (first + row) * item_bytes;
        list.numbers[row] = kind == Kind::quest ? ram.u16(item) : ram.u8(item);
    }
    return list;
}

inline uint32_t open_block(viewer_shop::Ram ram, uint32_t pointer) {
    const uint32_t block = ram.u32(pointer);
    return block % 4 == 0 && ram.ok(block, block_bytes) ? block : 0;
}

// The Pub's quest list. Ask only while it is open (quest_page in dev_pub_memory.hpp).
inline ListInView read_pub_list(viewer_shop::Ram ram) {
    const uint32_t block = open_block(ram, pub_block_pointer);
    return block ? read_block(ram, block, Kind::quest) : ListInView{};
}

// The tab that is open in the Pub's quest list, counted from the left; -1: not known.
inline int read_pub_tab(viewer_shop::Ram ram) {
    const uint32_t block = open_block(ram, pub_block_pointer);
    const int tab = block ? ram.u8(block + block_tab) : most_tabs;
    return tab < most_tabs ? tab : -1;
}

// The Quest List or the Clan Primer of the Clan Menu.
inline ListInView read_clan_list(viewer_shop::Ram ram) {
    const uint32_t block = open_block(ram, clan_block_pointer);
    if (!block) return {};
    const int page = ram.u8(block + block_page);
    if (page == clan_page_quests) return read_block(ram, block, Kind::quest);
    if (page != clan_page_primer) return {};
    const bool is_first_tab = ram.u8(block + block_tab) == 0;
    return read_block(ram, block, is_first_tab ? Kind::notice : Kind::rumor);
}
} // namespace dev_quest_numbers
