#pragma once
// The self-check of dev_ui_jump.hpp for the big world map and the area maps in front of it.
//
// The map with all that stands on it is one piece: its markers move with it. The dial in the corner and the region's
// name beside it are two more. Their places are taken before anything moves and again when all has its place
// (dev_geometry.cpp, once per picture). The game keeps the big map behind every area map, so the check goes on while
// one of them opens or closes. Pure logic (tests/dev_world_map_jump_test.cpp).
#include "dev_ui_jump.hpp"
#include "dev_map_dial.hpp"

namespace dev_ui_jump {

struct Landmark {
    bool is_drawn = false;
    uint32_t picture = 0; // its texture: with another one it is another piece
    int size = 0;         // the map is drawn larger or smaller on the way from and to an area map
    int ds_left = 0;      // for the map: where the first column of its texture is, also when that is off the screen
    int wide_left = 0;
};

constexpr int landmark_count = 3;
constexpr std::array<const char*, landmark_count> landmark_names{"world_map", "dial", "region_name"};
using Landmarks = std::array<Landmark, landmark_count>; // in the order of their names

// The dial's ring and the letters of the region's name, by their place on the DS. This is on purpose not the rule that
// moves them (dev_ui::is_world_dial_piece): when that rule missed the dial, the check that used it was blind as well.
inline bool is_in_front_of_the_map(int32_t depth) {
    constexpr int32_t behind_the_cards = 3500000;
    return depth >= behind_the_cards && depth < dev_ui::world_map_depth_min;
}
inline bool is_dial_ring(const dev_ui::Card& card, int32_t depth) {
    constexpr dev_ui::Card ring{-2, 0, 39, 43};
    constexpr int margin = 2;
    const int off_place = std::max(std::abs(card.x0 - ring.x0), std::abs(card.y0 - ring.y0));
    const int off_size = std::max(std::abs(card.x1 - ring.x1), std::abs(card.y1 - ring.y1));
    return is_in_front_of_the_map(depth) && std::max(off_place, off_size) <= margin;
}
inline bool is_region_letter(const dev_ui::Card& card, int32_t depth) {
    constexpr int lowest_row = 17;
    return is_in_front_of_the_map(depth) && card.y0 <= 1 && card.y1 <= lowest_row;
}

// How much farther a landmark moved than the game moved it. At its west end the big map stands still in 16:9 while it
// still moves on the DS, because the wide picture has reached the map's edge: to move less is no jump. While the size
// changes the game moves every column differently, so there each change of the distance counts.
inline int landmark_step(const Landmark& before, const Landmark& now) {
    const int on_ds = now.ds_left - before.ds_left;
    const int in_wide = now.wide_left - before.wide_left;
    if (now.size != before.size) {
        return in_wide - on_ds;
    }
    return in_wide - std::clamp(in_wide, std::min(0, on_ds), std::max(0, on_ds));
}

class WorldMapWatch {
public:
    void forget() {
        has_before_ = false;
    }

    // Returns the steps of this picture that are too large, 0 for the others.
    std::array<int, landmark_count> see(uint64_t frame, const Landmarks& now) {
        std::array<int, landmark_count> jumps{};
        const bool follows = has_before_ && frame == frame_ + 1;
        for (size_t i = 0; follows && i < now.size(); ++i) {
            const bool is_the_same = before_[i].is_drawn && now[i].is_drawn && before_[i].picture == now[i].picture;
            const int step = is_the_same ? landmark_step(before_[i], now[i]) : 0;
            if (std::abs(step) > allowed_step) {
                jumps[i] = step;
                print(stderr, frame, landmark_names[i], before_[i], now[i], step);
            }
        }
        before_ = now;
        frame_ = frame;
        has_before_ = true;
        return jumps;
    }

private:
    Landmarks before_{};
    uint64_t frame_ = 0;
    bool has_before_ = false;

    static void print(std::FILE* file, uint64_t frame, const char* name, const Landmark& was, const Landmark& now,
                      int columns) {
        std::fprintf(file, "DEV_UI_JUMP frame=%llu piece=%s from=%d to=%d ds_from=%d ds_to=%d columns=%d\n",
                     static_cast<unsigned long long>(frame), name, was.wide_left, now.wide_left, was.ds_left,
                     now.ds_left, columns);
    }
};

} // namespace dev_ui_jump
