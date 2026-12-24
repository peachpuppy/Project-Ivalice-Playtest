#pragma once
// The tick before the title of a quest that the clan has completed before. The game draws it in the Quest List of the Clan
// Menu (dev_window_clan_quests.hpp) and in the lists of the Pub (dev_pub_noticeboard.hpp), always at the same place of its
// row. It lies over the first letters of the title.
#include "dev_window_layout.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

namespace viewer_quest_signs {

// On the DS screen, counted from the first row of the quest. The tick begins two rows above it, in the row before.
constexpr viewer_layout::Rect tick{6, -2, 12, 12};

inline bool is_tick(uint32_t pixel) {
    constexpr std::array<uint32_t, 6> colours{0x7d2424, 0xae341c, 0xdf5d2c, 0xffbe24, 0xffd775, 0x3c140c};
    return std::find(colours.begin(), colours.end(), pixel) != colours.end();
}

} // namespace viewer_quest_signs
