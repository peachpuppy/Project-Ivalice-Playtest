// The sky of a battle map is read from the game's memory with the rows and colours that the game itself draws.
#include "dev_battle_sky_memory.hpp"

#include <cstdio>
#include <cstdlib>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

namespace {

using battle_sky::Colour;

void rows_follow_the_camera() {
    SkyMemory memory;
    CHECK(memory.sky().count == 3);
    CHECK(memory.sky().rows[0].y == -56 && memory.sky().rows[1].y == 72 && memory.sky().rows[2].y == 456);
    memory.write(SkyMemory::view + battle_sky::view_top, 70, 2);
    CHECK(memory.sky().rows[1].y == 58);
    memory.write(SkyMemory::view + battle_sky::view_scale, 2048, 4); // the map at half its size
    CHECK(memory.sky().rows[1].y == 29);
}

void colours_are_those_of_the_3d_engine() {
    const SkyMemory memory;
    const battle_sky::Sky sky = memory.sky();
    CHECK((sky.colour_at(72) == Colour{127, 159, 367}));  // 7, 9 and 22 of 31 as the engine keeps them
    CHECK((sky.colour_at(-60) == Colour{47, 79, 175}));   // above the first row
    CHECK((sky.colour_at(500) == Colour{255, 431, 495})); // below the last one
    CHECK((sky.colour_at(0) == Colour{95, 127, 271}));    // cut at the picture's edge, the way the engine rounds
}

void light_darkens_the_sky() {
    SkyMemory memory;
    memory.write(SkyMemory::background + battle_sky::sky_light, 0x0f1f1f1f, 4);
    CHECK((memory.sky().colour_at(72) == Colour{63, 79, 175}));
    memory.write(SkyMemory::background + battle_sky::sky_light, 0x1f1f1f00, 4); // no red
    CHECK((memory.sky().colour_at(72) == Colour{0, 159, 367}));
}

void no_sky_where_the_game_draws_none() {
    using namespace battle_sky;
    CHECK(!read(Memory(nullptr)).is_drawn());
    const struct {
        uint32_t address, value;
    } reasons[]{{background_pointer, 0},
                {map_view_pointer, 0},
                {map_view_pointer, 0x04000000}, // not main memory
                {SkyMemory::view, 1},
                {SkyMemory::view + view_scale, 0},
                {SkyMemory::background + background_flags, 0},
                {SkyMemory::background + background_state, 4},
                {SkyMemory::background + colour_count, 1},
                {SkyMemory::background + colour_count, 9},
                {SkyMemory::background + sky_picture, 0}};
    for (const auto& reason : reasons) {
        SkyMemory memory;
        memory.write(reason.address, reason.value, 4);
        CHECK(!memory.sky().is_drawn());
    }
    SkyMemory see_through;
    see_through.write(SkyMemory::background + sky_opacity, 20, 1);
    CHECK(!see_through.sky().is_drawn());
}

// Two rectangles of the map together cover the 256 by 192 pixels at the camera.
void map_can_cover_the_whole_picture() {
    using namespace battle_sky;
    constexpr uint32_t list = 0x02220000;
    SkyMemory memory;
    CHECK(!memory.sky().is_all_behind_map);
    memory.write(SkyMemory::view + view_left, 100, 2);
    memory.write(SkyMemory::view + view_flags, uses_covered_places, 4);
    memory.write(SkyMemory::view + covered_places_pointer, list, 4);
    memory.write(list + covered_count, 2, 1);
    const int places[2][4]{{90, 50, 200, 260}, {200, 56, 356, 248}};
    for (uint32_t i = 0; i < 8; ++i) {
        memory.write(list + first_covered + 2 * i, static_cast<uint32_t>(places[i / 4][i % 4]), 2);
    }
    CHECK(memory.sky().is_all_behind_map);
    memory.write(SkyMemory::view + view_left, 101, 2); // one column of the sky shows at the right
    CHECK(!memory.sky().is_all_behind_map);
    memory.write(SkyMemory::view + view_left, 100, 2);
    memory.write(SkyMemory::view + view_flags, 0, 4);
    CHECK(!memory.sky().is_all_behind_map);
}

} // namespace

int main() {
    rows_follow_the_camera();
    colours_are_those_of_the_3d_engine();
    light_darkens_the_sky();
    no_sky_where_the_game_draws_none();
    map_can_cover_the_whole_picture();
    std::printf("battle sky: ok\n");
    return 0;
}
