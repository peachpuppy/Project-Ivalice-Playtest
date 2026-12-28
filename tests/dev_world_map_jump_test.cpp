// The self-check for jumps of the big world map, its dial and the region's name (dev_world_map_jump.hpp).
#include "dev_world_map_scene.hpp"
#include "dev_world_map_jump.hpp"
#include "dev_world_map_zoom.hpp"
#include <cstdio>
#include <cstdlib>

using namespace dev_ui_jump;

#define CHECK(x)                                                     \
    do {                                                             \
        if (!(x)) {                                                  \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x);  \
            std::exit(1);                                            \
        }                                                            \
    } while (0)

namespace {

constexpr int extra = 43;     // columns that 16:9 has more than the DS on each side
constexpr int own_size = 256;

Landmark landmark(int ds_left, int shift, int size = own_size, uint32_t picture = 1) {
    return {true, picture, size, ds_left, ds_left + shift};
}

struct Pictures {
    WorldMapWatch watch;
    uint64_t frame = 100;

    int map_step(const Landmark& map) {
        return watch.see(frame++, {map, {}, {}})[0];
    }

    int dial_step(const Landmark& dial) {
        return watch.see(frame++, {Landmark{}, dial, {}})[1];
    }
};

void a_map_that_stops_at_its_ends_is_no_jump() {
    Pictures pictures;
    for (int left = -152; left <= 0; left += 16) { // the player walks west; 16 columns a picture is fast
        CHECK(pictures.map_step(landmark(left, dev_ui::overworld_shift(left, left + dev_ui::world_map_columns, extra))) == 0);
    }
}

void a_map_that_changes_its_place_at_once_is_named() {
    Pictures pictures;
    CHECK(pictures.map_step(landmark(0, 0)) == 0);
    CHECK(pictures.map_step(landmark(0, -extra)) == -extra);
    CHECK(pictures.map_step(landmark(0, -extra)) == 0); // once only
}

// As it was before the way followed the size: the shift came with the first picture at the map's own size.
void the_step_from_an_area_map_is_named() {
    Pictures pictures;
    CHECK(pictures.map_step(landmark(-100, 0, 2 * own_size)) == 0);
    CHECK(pictures.map_step(landmark(-97, 0, 2 * own_size - 8)) == 0);
    CHECK(pictures.map_step(landmark(-94, -extra, 2 * own_size - 16)) == -extra);
}

void a_way_that_follows_the_size_is_no_jump() {
    Pictures pictures;
    constexpr int steps = 32;
    for (int step = 0; step <= steps; ++step) {
        const int size = 2 * own_size - own_size * step / steps;
        const dev_ui::WorldMapZoom zoom{size * 16, own_size * 16};
        CHECK(pictures.map_step(landmark(-100 + 3 * step, zoom.part_of(-extra), size)) == 0);
    }
}

void a_dial_left_at_its_ds_place_is_named() {
    Pictures pictures;
    CHECK(pictures.dial_step(landmark(-2, -extra)) == 0);
    CHECK(pictures.dial_step(landmark(-2, 0)) == extra);
}

// Clan Trials, picture 4175: the game drew the dial farther back than the rule that moves it looked.
void the_dial_is_seen_however_far_back_it_is() {
    constexpr dev_ui::Card ring{-2, 0, 40, 44};
    constexpr dev_ui::Card face{7, 15, 33, 41};
    constexpr dev_ui::Card first_letter{6, 0, 22, 15};
    for (const int32_t depth : {4040192, 4122112, 4142592, 6000000}) {
        CHECK(is_dial_ring(ring, depth) && is_region_letter(first_letter, depth));
    }
    CHECK(!is_dial_ring(ring, 2848256) && !is_dial_ring(ring, 8316416)); // a card; the frame around the area map
    CHECK(!is_dial_ring(face, 4122112) && !is_dial_ring({-27, 0, 36, 39}, 4064768)); // other parts of the dial
    CHECK(!is_region_letter({49, 137, 65, 152}, 4083200)); // text at the bottom
}

void other_pieces_and_missing_pictures_are_not_compared() {
    Pictures pictures;
    CHECK(pictures.dial_step(landmark(-2, -extra, 0, 1)) == 0);
    CHECK(pictures.dial_step(landmark(-2, 0, 0, 2)) == 0); // another texture
    ++pictures.frame;
    CHECK(pictures.dial_step(landmark(-2, -extra, 0, 2)) == 0); // a picture is missing between them
    CHECK(pictures.dial_step(Landmark{}) == 0);
    CHECK(pictures.dial_step(landmark(-2, 0, 0, 2)) == 0); // it was away
    pictures.watch.forget();
    CHECK(pictures.dial_step(landmark(-2, -extra, 0, 2)) == 0);
}

} // namespace

int main() {
    a_map_that_stops_at_its_ends_is_no_jump();
    a_map_that_changes_its_place_at_once_is_named();
    the_step_from_an_area_map_is_named();
    a_way_that_follows_the_size_is_no_jump();
    a_dial_left_at_its_ds_place_is_named();
    the_dial_is_seen_however_far_back_it_is();
    other_pieces_and_missing_pictures_are_not_compared();
    std::puts("dev_world_map_jump: PASS");
    return 0;
}
