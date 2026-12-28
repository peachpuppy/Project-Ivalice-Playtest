// On the way between an area map and the big world map the 16:9 shift of the map comes and goes in small steps, never in
// one picture. Authored sizes only, no game data.
#include "dev_world_map_scene.hpp"
#include "dev_world_map_zoom.hpp"
#include <cstdio>
#include <cstdlib>

using dev_ui::Card;
using dev_ui::WorldMapZoom;

#define CHECK(x)                                                     \
    do {                                                             \
        if (!(x)) {                                                  \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x);  \
            std::exit(1);                                            \
        }                                                            \
    } while (0)

namespace {

constexpr int extra = 43;      // columns the 16:9 picture has on each side
constexpr int zoom_steps = 32; // pictures from the area map's size to the big map's own size

// The big map `step` pictures after the area map's size, drawn 300 pixels wide.
WorldMapZoom zoom_at(int step) {
    const int drawn_width = 300 * 16;
    const int size_in_steps = 64 - step; // of 32: from twice its size to once
    return {drawn_width, drawn_width * 32 / size_in_steps};
}

int shift_with_art_at(int left) {
    return dev_ui::overworld_shift(left, left + dev_ui::world_map_columns, extra);
}

void shift_comes_in_small_steps() {
    const int full_shift = shift_with_art_at(0);
    CHECK(full_shift == -extra);
    int previous = zoom_at(0).part_of(full_shift);
    CHECK(previous == 0);
    for (int step = 1; step <= zoom_steps; ++step) {
        const int shift = zoom_at(step).part_of(full_shift);
        CHECK(shift <= previous && previous - shift <= 2);
        previous = shift;
    }
    CHECK(previous == full_shift);
}

// The far east is the same the other way round.
void shift_in_the_east_comes_in_small_steps() {
    const int full_shift = shift_with_art_at(-152);
    CHECK(full_shift == extra);
    int previous = zoom_at(0).part_of(full_shift);
    CHECK(previous == 0);
    for (int step = 1; step <= zoom_steps; ++step) {
        const int shift = zoom_at(step).part_of(full_shift);
        CHECK(shift >= previous && shift - previous <= 2);
        previous = shift;
    }
    CHECK(previous == full_shift);
}

void sizes_are_told_apart() {
    CHECK(zoom_at(zoom_steps).is_own_size() && !zoom_at(zoom_steps).is_on_the_way());
    CHECK(!zoom_at(0).is_own_size() && !zoom_at(0).is_on_the_way()); // behind an area map at rest
    CHECK(!WorldMapZoom({199 * 16, 100 * 16}).is_on_the_way());      // the same with rounded corners
    for (int step = 1; step < zoom_steps; ++step) {
        CHECK(zoom_at(step).is_on_the_way() && !zoom_at(step).is_own_size());
    }
    CHECK(!WorldMapZoom({300 * 16, 600 * 16}).is_on_the_way()); // drawn smaller than its own size: another page
    CHECK(!WorldMapZoom({300 * 16, 4 * 16}).is_on_the_way());   // the flat backing
    CHECK(WorldMapZoom({290 * 16, 290 * 16 + 16}).is_own_size()); // rounded corners
}

void lengths_keep_the_maps_size() {
    const WorldMapZoom late = zoom_at(24); // one and a quarter
    CHECK(late.pixels_for(100) == 125 && late.texels_for(125) == 100);
    const WorldMapZoom own_size = zoom_at(zoom_steps);
    CHECK(own_size.pixels_for(104) == 104 && own_size.texels_for(104) == 104);
}

void a_fill_from_the_same_texture_is_no_map() {
    constexpr int width = 299 * 16;
    CHECK((dev_ui::WorldMapZoom{width, width}).is_possible());
    CHECK((dev_ui::WorldMapZoom{width, width / 2}).is_possible());
    CHECK(!(dev_ui::WorldMapZoom{width, 8}).is_possible());
    CHECK(!(dev_ui::WorldMapZoom{width / 2, width}).is_possible());
}

void no_shift_in_the_middle() {
    const int full_shift = shift_with_art_at(-61);
    for (int step = 0; step <= zoom_steps; ++step) {
        CHECK(zoom_at(step).part_of(full_shift) == 0);
    }
}

// The area map's drawing and its places go with the big map; the dial, the region's name and the cards do not.
void only_the_area_map_goes_along() {
    CHECK(dev_ui::area_map_drawing({72, 72, 243, 191}, 4128256, false));  // the drawing
    CHECK(dev_ui::area_map_drawing({86, 66, 96, 87}, 3872256, false));    // a place on it
    CHECK(!dev_ui::area_map_drawing({-2, 0, 39, 43}, 4077056, false));    // the dial's ring
    CHECK(!dev_ui::area_map_drawing({-27, 0, 36, 39}, 4064768, false));   // the disc behind it
    CHECK(!dev_ui::area_map_drawing({5, 13, 33, 41}, 4029952, false));    // the weather in it
    CHECK(!dev_ui::area_map_drawing({14, 22, 24, 32}, 4029952, false));
    CHECK(!dev_ui::area_map_drawing({90, 0, 105, 14}, 4019712, true));    // a letter of the region's name
    CHECK(!dev_ui::area_map_drawing({6, 0, 21, 14}, 3995136, true));      // the same on Aisenfield's map
    CHECK(!dev_ui::area_map_drawing({0, 137, 255, 191}, 562688, false));  // the location panel
    CHECK(!dev_ui::area_map_drawing({0, 0, 298, 191}, 8367616, false));   // the big map itself: found by its texture
}

} // namespace

int main() {
    shift_comes_in_small_steps();
    sizes_are_told_apart();
    lengths_keep_the_maps_size();
    a_fill_from_the_same_texture_is_no_map();
    shift_in_the_east_comes_in_small_steps();
    no_shift_in_the_middle();
    only_the_area_map_goes_along();
    std::puts("dev_world_map_zoom_test ok");
}
