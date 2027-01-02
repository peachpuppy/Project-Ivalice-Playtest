#pragma once
// What the DS screens and the game's memory say about the Fitting Room in one picture of the game: which step of the
// room it is, the unit and the item, and which panels are up. Nothing is drawn or remembered here. Called by
// dev_fitting_cards.hpp.
#include "dev_fitting_screen.hpp"
#include <cstdint>

namespace viewer_fitting_cards {

struct GamePicture {
    const uint32_t* upper;
    const uint32_t* lower;
    const Tracker& tracker; // the unit and the item, read from the memory
    const viewer_law::Assets& assets;
    const uint8_t* ram;
    const uint32_t* parchment;
    uint64_t frame = 0; // the picture's number, for saved states; 0: none

    viewer_shop::Ram memory() const { return {ram}; }

    SlotsPanel slots_panel() const { return {lower, ram}; }
};

struct RoomOnScreen {
    uint32_t unit = 0; // its record in the memory; 0 while the jobs table is open
    uint32_t item = 0;
    uint32_t step = 0;
    int total_y = -1;
    bool has_list = false;
    bool is_list_in_place = false;
    bool is_choosing_item = true;

    bool is_about(const Tracker& tracker) const {
        return tracker.unit.ok && tracker.unit.record == unit && is_item_of(tracker);
    }

    bool is_item_of(const Tracker& tracker) const { return tracker.shown.id == static_cast<int>(item); }
};

inline RoomOnScreen read_room(const GamePicture& game) {
    constexpr uint32_t heading_band = 0x4d1c1c;
    const viewer_shop::Ram memory = game.memory();
    RoomOnScreen room;
    room.unit = memory.u32(viewer_fitting_room::unit_ptr_addr);
    room.item = memory.u32(viewer_shop::selected_item_addr);
    room.step = memory.u32(viewer_fitting_room::fitting_room_step_addr);
    room.total_y = find_total_y(game.lower);
    room.has_list =
        room.total_y >= 0 && px(game.lower, 60, 30) == heading_band && px(game.lower, 128, 30) == heading_band;
    room.is_list_in_place = is_list_in_place(game.lower, room.total_y);
    if (game.ram) {
        room.is_choosing_item = viewer_fitting_room::is_choosing_an_item(memory);
    }
    return room;
}

// The page before stays until the game's own panel is in its place, and ours until that one has gone.
inline bool has_item_info(const GamePicture& game, bool has_list) {
    const int panel_x = viewer_shop_cards::info_left(game.lower);
    return panel_x > 0 && panel_x <= viewer_shop_cards::settled_info_left && !is_slots_page(game.slots_panel()) &&
           !has_list;
}

} // namespace viewer_fitting_cards
