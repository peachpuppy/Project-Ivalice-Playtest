#pragma once
// Our Save, Load and System pages while the game fades them in or out.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

#include "dev_picture_limits.hpp"
#include "dev_slot_pages.hpp"
#include "dev_system_menu.hpp"
#include "dev_system_slots.hpp"

namespace viewer_system_transition {

using Canvas = viewer_system_slots::Canvas;
using viewer_clan::DrawData;
using viewer_clan::Layout;

inline uint32_t at(const uint32_t* screen, int x, int y) {
    return picture_limits::ds_pixel(screen, x, y);
}

constexpr uint32_t red = viewer_system_slots::modal_ground;

inline uint32_t shade(uint32_t color, int level) {
    uint32_t result = 0;
    for (int shift = 0; shift < 24; shift += 8) {
        const unsigned six = (((color >> (shift + 2)) & 63) * level + 8) / 16;
        result |= (six << 2 | six >> 4) << shift;
    }
    return result;
}

// Reverse only the paint/mask keys used by the proven slot composer. Other
// pixels use the nearest full-bright colour. Reapplying the game's exact fade
// reproduces their live shade, including player names, numbers and the clock.
// Dark levels can collapse colours together; prefer the panel backing there.
struct Restore {
    struct Pair {
        uint32_t dim = 0;
        uint32_t full = 0;
        bool set = false;
    };

    std::array<Pair, 128> entries{};
    std::array<uint32_t, 64> channel{};

    static size_t place_of(uint32_t colour) { return (colour ^ (colour >> 8) * 53u ^ (colour >> 16) * 97u) & 127u; }

    explicit Restore(int level) {
        for (unsigned value = 0; value < 64; ++value) {
            const unsigned full = std::min(63u, (value * 16 + level / 2) / level);
            channel[value] = full << 2 | full >> 4;
        }
        constexpr uint32_t page_colours[] = {0x964534, 0xbe653c, 0x864534, 0xe78e5d, 0xd77555, 0xc78655,
                                             0x8e342c, 0xb66555, 0x4d3c34, 0x6d5d45, 0x866d55, 0x141414,
                                             0x963c2c, 0xffffe7, 0xe7e7ae, 0xffefbe, 0xff9e0c, 0xffffa6,
                                             0xffcf55, 0x652c0c, 0x1c242c, 0x4d1c24, 0x3c1c1c, 0xdfd7cf};
        constexpr uint32_t sign_colours[] = {0xffcf6d, 0xff4d0c, 0xffc765, 0x7d3c1c, 0xff6500, 0xbe5d24}; // and its dot
        for (uint32_t colour : page_colours) {
            learn(colour, level);
        }
        for (uint32_t colour : sign_colours) {
            learn(colour, level);
        }
    }

    // Two colours that look the same at this light: the first one stays.
    void learn(uint32_t colour, int level) {
        const uint32_t dimmed = shade(colour, level);
        size_t place = place_of(dimmed);
        while (entries[place].set && entries[place].dim != dimmed) {
            place = (place + 1) & 127;
        }
        if (!entries[place].set) {
            entries[place] = {dimmed, colour, true};
        }
    }

    uint32_t operator()(uint32_t pixel) const {
        const uint32_t rgb = pixel & 0xffffffu;
        size_t place = place_of(rgb);
        while (entries[place].set) {
            if (entries[place].dim == rgb) {
                return entries[place].full;
            }
            place = (place + 1) & 127;
        }
        return nearest(rgb);
    }

    // The full-bright colour that gives this pixel again in the same light.
    uint32_t nearest(uint32_t rgb) const {
        return channel[(rgb >> 18) & 63] << 16 | channel[(rgb >> 10) & 63] << 8 | channel[(rgb >> 2) & 63];
    }
};

// The right edge of the 16:9 picture with the B button at full light. That picture fades like the DS screen (shade).
inline Canvas back_button_at_full_light(const uint32_t* wide, int stride, int level, const Restore& restore) {
    constexpr uint32_t outline = 0x652c0c; // must be exact: the button is found by it
    const uint32_t dimmed_outline = shade(outline, level);
    Canvas bright(stride * 192);
    for (int y = 168; y < 192; ++y) {
        for (int x = stride - 40; x < stride; ++x) {
            const uint32_t dimmed = wide[y * stride + x] & 0xffffffu;
            bright[y * stride + x] = dimmed == dimmed_outline ? outline : restore.nearest(dimmed);
        }
    }
    return bright;
}

// The Save or Load page while it fades in or out: this very picture, brightened, composed like a finished one and
// darkened again. It needs no picture seen before.
inline void fading_slots(const viewer_slot_pages::Page& page, const uint32_t* upper, const uint32_t* lower,
                         const uint32_t* wide, int stride, const uint32_t* parchment, const DrawData& draw,
                         Canvas& canvas, Layout& hits) {
    const int level = page.light;
    viewer_system_slots::State slots;
    slots.page = viewer_system_slots::page_of(page.kind);
    slots.visible = true;
    slots.selected = page.chosen;
    for (int slot = 0; slot < 2; ++slot) {
        slots.empty[slot] = !page.has_game[static_cast<size_t>(slot)];
    }
    slots.cards.resize(256 * 192);
    const Restore restore(level);
    std::transform(lower, lower + 256 * 192, slots.cards.begin(), restore);
    slots.light = level;
    const Canvas bright_wide = back_button_at_full_light(wide, stride, level, restore);
    viewer_system_slots::compose(slots, upper, slots.cards.data(), canvas, parchment, draw, hits, bright_wide.data(),
                                 stride);
    for (auto& colour : canvas) {
        colour = shade(colour, level);
    }
    hits.pieces.clear();
}

inline int quick_fade(const uint32_t* lower) {
    if (at(lower, 200, 59) != 0 || at(lower, 238, 15) == 0) {
        return 0;
    }
    for (int level = 1; level < 16; ++level) {
        const auto ground = shade(red, level);
        if (at(lower, 182, 10) != shade(0xef6545, level) || at(lower, 238, 15) != ground ||
            at(lower, 238, 33) != ground || at(lower, 238, 50) != ground) {
            continue;
        }
        // Three labelled rows must exist, including the current native pip.
        if (at(lower, 198, 15) == ground || at(lower, 197, 31) == ground || at(lower, 197, 49) == ground) {
            continue;
        }
        for (int row = 0; row < 3; ++row) {
            if (at(lower, 190, 16 + 16 * row) == shade(0xffffa6, level)) {
                return level;
            }
        }
    }
    return 0;
}

inline void fading_quick(const uint32_t* lower, int level, Canvas& canvas, const DrawData& data, Layout& hits,
                         viewer_clan::Rect box = {180, 4, viewer_system_menu::system_width, 56}) {
    const Restore restore(level);
    Canvas bright(256 * 64);
    const int end = box.w == viewer_system_menu::system_width ? 239 : box.x + box.w - 3;
    for (int y = 7; y < 57; ++y) {
        for (int x = box.x + 5; x < end; ++x) {
            bright[y * 256 + x] = restore(lower[y * 256 + x]);
        }
    }
    viewer_system_menu::compose(bright.data(), data, canvas, hits, box);
    for (auto& colour : canvas) {
        if (colour != viewer_system_menu::transparent) {
            colour = shade(colour, level);
        }
    }
    hits.pieces.clear();
}

} // namespace viewer_system_transition
