#pragma once
// Is the game's list of jobs (Change Jobs) on the lower screen, and does it stand still? Read from game memory.
//
// The list slides in from the right and out again. Our page copies the names, the bars and the cursor from it, and that
// is only right while it stands. dev_jobs_cards.hpp asks once for each picture.
#include "dev_page_parts.hpp"

namespace viewer_jobs_list {

constexpr uint32_t list_kind = 0x0213c79c;

// How far the last step of the slide has taken the list: 0 is outside, 4096 in its place. It stays in memory while the
// list stands (3784, the last step in) and after it has gone (1567, the last step out).
constexpr uint32_t last_step_offset = 0x60;
constexpr int half_way = viewer_parts::in_place / 2;

struct Place {
    bool is_on_screen = false; // all of it or, while it slides, a part of it
    bool is_standing = false;
};

// Memory is one picture ahead of the screens: use viewer_parts::Seen to get the place that belongs to a picture.
inline Place read_place(const viewer_shop::Ram& memory) {
    if (!memory.p) {
        return {};
    }
    const viewer_parts::Part list = viewer_parts::find(memory, list_kind);
    if (!list.up) {
        return {};
    }
    const int last_step = memory.u16(list.object + last_step_offset);
    if (list.rest) {
        // Before a slide in, the list has the state of one that stands for a picture. It is still outside then.
        const bool is_inside = last_step > half_way;
        return {is_inside, is_inside};
    }
    return {last_step > 0, false};
}

} // namespace viewer_jobs_list
