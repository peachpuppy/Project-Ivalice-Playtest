#pragma once
// A small made-up memory with a sky in it, for the tests of dev_battle_sky.hpp and dev_wide_background.hpp.
#include "dev_battle_sky.hpp"

#include <cstdint>
#include <vector>

struct SkyMemory {
    static constexpr uint32_t background = 0x02200000;
    static constexpr uint32_t view = 0x02210000;
    std::vector<uint8_t> bytes = std::vector<uint8_t>(battle_sky::Memory::size);

    void write(uint32_t address, uint32_t value, unsigned length) {
        for (unsigned i = 0; i < length; ++i) {
            bytes[address - battle_sky::Memory::begin + i] = static_cast<uint8_t>(value >> (8 * i));
        }
    }

    static constexpr uint32_t rgb(uint32_t red, uint32_t green, uint32_t blue) {
        return red | green << 5 | blue << 10;
    }

    // 512 rows of the map: dark blue, blue in the middle, light blue at the bottom. The camera looks at row 56.
    SkyMemory() {
        using namespace battle_sky;
        write(background_pointer, background, 4);
        write(map_view_pointer, view, 4);
        write(view, 2, 2);
        write(view + view_top, 56, 2);
        write(view + view_scale, 4096, 4);
        write(background + sky_bottom, 512, 2);
        write(background + sky_opacity, 31, 1);
        write(background + sky_light, 0x1f1f1f1f, 4);
        write(background + background_flags, has_sky, 4);
        write(background + background_state, state_ready, 1);
        write(background + colour_count, 3, 1);
        write(background + colour_places + 2, 1024, 2);
        write(background + colour_places + 4, 4096, 2);
        write(background + colours, rgb(2, 4, 10), 2);
        write(background + colours + 2, rgb(7, 9, 22), 2);
        write(background + colours + 4, rgb(15, 26, 30), 2);
        write(background + sky_picture, 1, 4);
    }

    battle_sky::Sky sky() const { return battle_sky::read(battle_sky::Memory(bytes.data())); }
};
