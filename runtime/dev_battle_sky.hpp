#pragma once
// The sky behind a battle map, read from the game's own memory: from top to bottom a few rows with a colour each, and
// between two of them the colours run into each other. The game leaves out the parts of it that the map covers on the
// DS screen, so the list of drawn pieces does not always say what the sky looks like beside that screen; this does.
// Used by dev_wide_background.hpp. Only reads, and only main memory.
#include <algorithm>
#include <array>
#include <bitset>
#include <cstdint>

namespace battle_sky {

using Colour = std::array<int, 3>; // red, green, blue

constexpr int ds_columns = 256;
constexpr int ds_rows = 192;
constexpr int full_light = 31;      // the brightest of a colour's five bits
constexpr unsigned max_colours = 8; // the room that the game has for them

struct Row {
    int y;         // of the DS picture; can lie outside
    Colour colour; // five bits each
};

// As the 3D engine keeps the colour of a finished corner: five bits widened to nine.
inline Colour finished(const Colour& colour) {
    Colour result{};
    for (size_t channel = 0; channel < result.size(); ++channel) {
        result[channel] = colour[channel] ? colour[channel] * 16 + 15 : 0;
    }
    return result;
}

struct Sky {
    std::array<Row, max_colours> rows{};
    unsigned count = 0;             // 0: the game draws no such sky now
    bool is_all_behind_map = false; // the map covers the whole DS picture, so the game sends no piece of the sky

    bool is_drawn() const { return count >= 2; }

    // The finished colour of a corner in this row. Above the first row and below the last one the game goes on with
    // their colour. Between two rows it is what the 3D engine finds when it cuts a piece at the edge of the picture.
    Colour colour_at(int y) const {
        if (y <= rows[0].y) {
            return finished(rows[0].colour);
        }
        for (unsigned i = 1; i < count; ++i) {
            if (y < rows[i].y) {
                return finished(cut_between(rows[i - 1], rows[i], y));
            }
        }
        return finished(rows[count - 1].colour);
    }

private:
    static Colour cut_between(const Row& above, const Row& below, int y) {
        constexpr int steps = 4096; // the engine's fraction of a colour, and it starts with all of it set
        const int height = below.y - above.y;
        Colour mixed{};
        for (size_t channel = 0; channel < mixed.size(); ++channel) {
            const int from = above.colour[channel] * steps + steps - 1;
            const int change = (below.colour[channel] - above.colour[channel]) * steps;
            mixed[channel] = (from + change * (y - above.y) / height) / steps;
        }
        return mixed;
    }
};

// Little-endian values of the game's main memory. An address outside of it reads as 0.
class Memory {
    const uint8_t* bytes;

public:
    static constexpr uint32_t begin = 0x02000000;
    static constexpr uint32_t size = 0x400000;

    explicit Memory(const uint8_t* main_memory) : bytes(main_memory) {}

    uint32_t read(uint32_t address, unsigned length) const {
        if (!bytes || address < begin || address - begin > size - length) {
            return 0;
        }
        uint32_t value = 0;
        for (unsigned i = 0; i < length; ++i) {
            value |= static_cast<uint32_t>(bytes[address - begin + i]) << (8 * i);
        }
        return value;
    }
    int byte(uint32_t address) const { return static_cast<int>(read(address, 1)); }
    int half(uint32_t address) const { return static_cast<int>(read(address, 2)); }
    int signed_half(uint32_t address) const { return static_cast<int16_t>(read(address, 2)); }
    uint32_t word(uint32_t address) const { return read(address, 4); }
};

// The names below come from the routine that draws the sky (0x020D52E0) and from the ones it calls.
constexpr uint32_t background_pointer = 0x021315E4; // the backdrop of the map; 0 when there is none
constexpr uint32_t sky_top = 0x12;                  // first and last row, in rows of the map
constexpr uint32_t sky_bottom = 0x16;
constexpr uint32_t sky_opacity = 0x2E;              // 0 to 31
constexpr uint32_t sky_light = 0x34;                // red, green, blue and all of them, 0 to 31
constexpr uint32_t background_flags = 0x40;
constexpr uint32_t has_sky = 1u << 5;
constexpr uint32_t background_state = 0x44;
constexpr int state_ready = 5;
constexpr uint32_t colour_count = 0x48;
constexpr uint32_t colour_places = 0x4A;            // 0 (top) to 4096 (bottom) for each colour
constexpr uint32_t colours = 0x5A;                  // five bits each of red, green and blue
constexpr uint32_t sky_picture = 0x84;              // 0: nothing is drawn

constexpr uint32_t map_view_pointer = 0x0212EEA8;   // where the camera is; 0 when no map is shown
constexpr int lowest_state_with_map = 2;            // the first half word
constexpr uint32_t view_flags = 0x0C;
constexpr uint32_t uses_covered_places = 1u << 9;
constexpr uint32_t view_left = 0x20;                // the column and the row of the map at the DS picture's upper left
constexpr uint32_t view_top = 0x22;
constexpr uint32_t view_scale = 0x30;               // 4096: the map in its own size
constexpr int one = 4096;

// The rectangles that the map covers, in columns and rows of the map ("CLIP" in the map's file).
constexpr uint32_t covered_places_pointer = 0x108; // in the view; 0: the map has none
constexpr uint32_t covered_count = 8;
constexpr uint32_t first_covered = 12; // left, top, right, bottom, two bytes each
constexpr uint32_t covered_size = 8;

inline Colour lit_colour(const Memory& memory, uint32_t light, int colour) {
    constexpr int white = 0x7FFF; // the game shows it as the light itself
    Colour result{};
    for (unsigned channel = 0; channel < 3; ++channel) {
        const int own = memory.byte(light + channel);
        const int plain = (colour >> (5 * channel)) & full_light;
        result[channel] = (colour == white ? own : plain * own / full_light) * memory.byte(light + 3) / full_light;
    }
    return result;
}

inline bool is_map_shown(const Memory& memory) {
    const uint32_t view = memory.word(map_view_pointer);
    return view && memory.half(view) >= lowest_state_with_map;
}

inline bool covers_ds_picture(const Memory& memory, uint32_t view) {
    const uint32_t list = memory.word(view + covered_places_pointer);
    const bool is_own_size = memory.word(view + view_scale) == static_cast<uint32_t>(one);
    if (!list || !is_own_size || !(memory.word(view + view_flags) & uses_covered_places)) {
        return false;
    }
    const int camera_left = memory.signed_half(view + view_left), camera_top = memory.signed_half(view + view_top);
    std::array<std::bitset<ds_columns>, ds_rows> covered{};
    const auto count = static_cast<unsigned>(memory.byte(list + covered_count));
    for (unsigned i = 0; i < count; ++i) {
        const uint32_t place = list + first_covered + covered_size * i;
        const int left = std::max(memory.signed_half(place) - camera_left, 0);
        const int right = std::min(memory.signed_half(place + 4) - camera_left, ds_columns);
        const int bottom = std::min(memory.signed_half(place + 6) - camera_top, ds_rows);
        for (int y = std::max(memory.signed_half(place + 2) - camera_top, 0); y < bottom; ++y) {
            for (int x = left; x < right; ++x) {
                covered[static_cast<size_t>(y)].set(static_cast<size_t>(x));
            }
        }
    }
    return std::all_of(covered.begin(), covered.end(), [](const auto& row) { return row.all(); });
}

inline Sky read(const Memory& memory) {
    const uint32_t background = memory.word(background_pointer);
    const uint32_t view = memory.word(map_view_pointer);
    Sky sky;
    if (!background || !is_map_shown(memory) ||
        memory.byte(background + background_state) != state_ready ||
        !(memory.word(background + background_flags) & has_sky) || !memory.word(background + sky_picture) ||
        memory.byte(background + sky_opacity) != full_light) {
        return sky;
    }
    const unsigned count = static_cast<unsigned>(memory.byte(background + colour_count));
    const int scale = static_cast<int>(memory.word(view + view_scale));
    if (count < 2 || count > max_colours || scale <= 0 || scale > 16 * one) {
        return sky;
    }
    const int top = memory.signed_half(background + sky_top);
    const int height = memory.signed_half(background + sky_bottom) - top;
    const int camera = memory.signed_half(view + view_top);
    for (unsigned i = 0; i < count; ++i) {
        const int place = memory.half(background + colour_places + 2 * i);
        const int map_row = top + ((height * place) >> 12);
        const int y = ((map_row - camera) * scale) >> 12;
        if (i && y < sky.rows[i - 1].y) {
            return sky;
        }
        sky.rows[i] = {y, lit_colour(memory, background + sky_light, memory.half(background + colours + 2 * i))};
    }
    sky.count = count;
    sky.is_all_behind_map = covers_ds_picture(memory, view);
    return sky;
}

} // namespace battle_sky
