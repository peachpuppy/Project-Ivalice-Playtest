#pragma once
// The five equipment slots on the Fitting Room's page of one unit (dev_fitting_cards.hpp). Change Equipment reads its
// letters the same way (dev_party_equipment_cards.hpp).
// The unit's record in game memory says which slots hold something: it has what the unit wears while it tries things
// on, the same record that gives the prices and the values. The picture only gives the letters, in the game's own
// colours. A name is light on dark, or yellow when the item is not the one the unit came with.
#include "dev_window_fitting.hpp"
#include "dev_window_shop.hpp"
#include <cstddef>
#include <cstdint>

namespace viewer_fitting_slots {

inline bool has_item(const viewer_fitting_room::Unit& unit, int slot) {
    return slot >= 0 && slot < viewer_fitting_room::equipment_slots && unit.equipment[static_cast<size_t>(slot)] != 0;
}

// The game's list of the slots, and the part of the page that it belongs to. For the time while the help covers them.
struct SlotsList {
    uint32_t part = 0; // its address in the memory; 0: the list is not there
    int chosen_row = -1;
};

inline SlotsList find_slots_list(const viewer_shop::Ram& memory) {
    constexpr uint32_t slots_part_kind = 0x021367e4;
    constexpr uint32_t list_offset = 0x08;
    constexpr uint32_t list_kind = 0x020b31e8;
    constexpr uint32_t list_bytes = 0xc8;
    constexpr uint32_t row_count_offset = 0xa0;
    constexpr uint32_t chosen_row_offset = 0xa4;
    constexpr int row_count = viewer_fitting_room::equipment_slots + 1;
    for (const auto& part : viewer_parts::open_parts(memory)) {
        const uint32_t list = memory.u32(part.object + list_offset);
        if (part.kind != slots_part_kind || list % 4 || !memory.ok(list, list_bytes) || memory.u32(list) != list_kind) {
            continue;
        }
        const int row = memory.u16(list + chosen_row_offset);
        if (memory.u16(list + row_count_offset) == row_count && row < row_count) {
            return {part.object, row};
        }
    }
    return {};
}

// The game's panel with the slots on the lower screen. For a long name the game begins it farther to the left, with all
// that is in it (viewer_parts::slots_panel_columns_left). All columns here and in its readers are those of the usual place: ask pixel() or place() for them.
class SlotsPanel {
public:
    // Without the game's memory (null) the panel is where it usually stands.
    SlotsPanel(const uint32_t* lower_screen, const uint8_t* ram = nullptr)
        : lower(lower_screen),
          columns_left(ram ? viewer_parts::slots_panel_columns_left({ram}, find_slots_list({ram}).part) : 0) {}

    const uint32_t* screen() const { return lower; }

    int column(int usual) const { return usual - columns_left; }

    uint32_t pixel(int usual_x, int y) const { return viewer_shop::px(lower, column(usual_x), y); }

    viewer_layout::Rect place(viewer_layout::Rect usual) const {
        usual.x = column(usual.x);
        return usual;
    }

private:
    const uint32_t* lower;
    int columns_left;
};

// The row under the cursor, 5 for "Original Equipment"; -1: the list of the slots is not there.
inline int read_slot_cursor(const viewer_shop::Ram& memory) { return find_slots_list(memory).chosen_row; }

// Which of the three icon palettes the game draws the item of a slot with. -1: the slot does not hold this item.
inline int read_icon_palette(const viewer_shop::Ram& memory, int slot, int item) {
    constexpr uint32_t rows_offset = 0x218;
    constexpr uint32_t row_bytes = 0x94; // first the icon's pixels, then what follows here
    constexpr uint32_t palette_offset = 0x80;
    constexpr uint32_t item_offset = 0x8c;
    const uint32_t part = find_slots_list(memory).part;
    if (!part || slot < 0 || slot >= viewer_fitting_room::equipment_slots) {
        return -1;
    }
    const uint32_t row = memory.u32(part + rows_offset) + row_bytes * static_cast<uint32_t>(slot);
    if (row % 4 || !memory.ok(row, row_bytes) || memory.u16(row + item_offset) != item) {
        return -1;
    }
    const int palette = memory.u8(row + palette_offset);
    return palette < viewer_shop::icon_palettes ? palette : -1;
}

// The game's memory has the item of the next slot one picture before the screen moves the cursor. `cursor`: the slot on
// the screen. An empty slot says nothing: just after X the memory still has the item that was taken off.
inline bool is_cursor_behind(const viewer_fitting_room::Unit& unit, int cursor, int chosen_item) {
    return has_item(unit, cursor) && unit.equipment[static_cast<size_t>(cursor)] != chosen_item;
}

// Behind the names the game's panel has these three colours, the last two in the row under the cursor. All others are
// letters and their outlines, so no colour of a name can be missed. A long name reaches the last column, so the ground
// cannot be read beside it.
inline bool is_letter(uint32_t pixel) {
    constexpr uint32_t panel_blue = 0x3c6dd7;
    constexpr uint32_t cursor_bar = 0x3caee7;
    constexpr uint32_t cursor_bar_edge = 0x347def;
    return pixel != panel_blue && pixel != cursor_bar && pixel != cursor_bar_edge;
}

// "Original Equipment" under the slots: the game writes it dark as long as nothing was tried on. `drop`: how many rows
// lower the list stands (French).
constexpr uint32_t dark_letter = 0x65716d;
constexpr uint32_t dark_letter_outline = 0x0c101c;

inline bool is_original_row_dark(const SlotsPanel& panel, int drop) {
    constexpr int first_row = 104;
    constexpr int rows = 14;
    constexpr int first_column = 144;
    constexpr int end_column = 249;
    for (int y = first_row + drop; y < first_row + drop + rows; ++y) {
        for (int x = first_column; x < end_column; ++x) {
            if (panel.pixel(x, y) == dark_letter) {
                return true;
            }
        }
    }
    return false;
}

} // namespace viewer_fitting_slots
