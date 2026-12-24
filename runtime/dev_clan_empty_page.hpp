#pragma once
// Does the Clan Menu show its bare paper, or is something on it? Asked by viewer_clan_transition::State: bare paper is a
// picture we know, however long it stands. Something that stands on it and is no page of ours brings both DS screens.
//
// Read from the game's list of parts (dev_page_parts.hpp), so nothing has to be waited for or recognised by its colours.
#include "dev_clan_law_list.hpp"
#include "dev_part_window.hpp"

#include <algorithm>
#include <array>
#include <vector>

namespace viewer_clan_page_parts {

// Parts that are there without anything of a page: the paper itself, the board of the Quest Report, and the owner of a
// quest's whole text, whose panels are parts of their own.
constexpr std::array<uint32_t, 3> background_kinds{0x020e40bcu, 0x0214116cu, 0x0213cc28u};

// Set in parts that hold a page together. None of the menu's pages stands with such parts alone.
constexpr uint32_t is_holder = 0xc00u;

struct OnPaper {
    bool is_known = false; // the list of parts could be read
    bool is_moving = false; // the game says so of a part
    std::vector<viewer_layout::Rect> places; // of the page's parts on the DS screen
};

// Memory is one picture ahead of the screens, so both readings are there. The menu's list slides without the game's sign
// for it; its window is in another place in the next picture.
inline bool stands_on_paper(const viewer_parts::Seen<OnPaper>& paper) {
    if (!paper.now.is_known) {
        return true; // nothing can be said about it, so the player gets both DS screens
    }
    return !paper.now.places.empty() && !paper.now.is_moving && paper.now.places == paper.next.places;
}

inline OnPaper read(const viewer_parts::Ram& ram) {
    OnPaper result;
    result.is_moving = viewer_law_list::is_opening_or_closing(ram); // its windows grow without the sign for it
    result.is_known = viewer_parts::each(ram, [&](uint32_t object, uint32_t kind) {
        const viewer_parts::Part part = viewer_parts::part(ram, object);
        if (!part.up) {
            return;
        }
        result.is_moving = result.is_moving || !part.rest;
        const bool is_background = std::count(background_kinds.begin(), background_kinds.end(), kind) > 0;
        const bool holds_others = (ram.u32(object + 0x78) & is_holder) != 0;
        if (!is_background && !holds_others) {
            result.places.push_back(viewer_parts::window_of(ram, object).place);
        }
    });
    return result;
}

} // namespace viewer_clan_page_parts
