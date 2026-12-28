#pragma once
// Where the game keeps the unit and the step of its pages about a unit. The Fitting Room, the Unit Menu and the
// battle's Unit Info share these fields.
#include "dev_window_shop.hpp"
#include <cstdint>

namespace viewer_fitting_room {

using viewer_shop::Item;
using viewer_shop::Ram;

enum class Step : uint8_t { choose_unit, choose_slot, try_item, change_job };

// The unit is a pointer to its record (dev_unit_record.hpp), 0 = none. The step is 0 where the player chooses a unit, 2
// at its items and 1 on the list; the Unit Menu has some more (dev_window_jobs.hpp). The flag is 1 while the shop's
// Fitting Room is open and 0 in the Unit Menu. The item is the shop's own field (viewer_shop::selected_item_addr).
constexpr uint32_t unit_ptr_addr = 0x02132648u, fitting_room_step_addr = 0x021326D4u,
                   fitting_room_flag_addr = 0x02132434u;

// The step (fitting_room_step_addr) is 1 on the shop's list. It is 0 where the player chooses a unit, but also for
// about 25 pictures after L has closed the jobs table: the game loads the unit's page again, and the list has not gone
// anywhere. The list itself tells the two apart. The game makes it for the visit and closes it when the player leaves.
inline bool is_choosing_an_item(const Ram& ram) {
    constexpr uint32_t on_the_list = 1;
    constexpr uint32_t on_the_units_or_loading = 0;
    const uint32_t step = ram.u32(fitting_room_step_addr);
    const bool has_list = ram.u32(viewer_shop::list_ptr_addr) != 0 && !viewer_shop::is_list_closed(ram);
    return step == on_the_list || (step == on_the_units_or_loading && has_list);
}

// With B from the shop's list to the unit's items the step is 0 as well for a while, and no unit is shown then. Where
// the player chooses a unit, the game has a part for the page with that unit's numbers.
constexpr uint32_t unit_numbers_part = 0x020e34a4u;

inline bool has_unit_page(const Ram& ram) {
    for (const viewer_parts::OpenPart& part : viewer_parts::open_parts(ram)) {
        if (part.kind == unit_numbers_part && !viewer_parts::part(ram, part.object).closing) {
            return true;
        }
    }
    return false;
}

} // namespace viewer_fitting_room
