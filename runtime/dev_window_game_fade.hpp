#pragma once
// The game's own fades (the DS "master brightness"): what we draw goes dark or white together with the picture under
// it.
#include <algorithm>
#include <cstdint>
#include <cstdlib>

namespace viewer_clan_page {

constexpr int light_full = 16; // 0 is black, 16 the game's own colours, 32 white

inline uint32_t lit(uint32_t colour, int light) {
    if (light == light_full) {
        return colour;
    }
    uint32_t result = 0;
    for (int shift = 0; shift < 24; shift += 8) {
        const int full = static_cast<int>((colour >> shift) & 255u);
        const int channel = light < light_full
                                ? full - full * (light_full - std::max(0, light)) / light_full
                                : full + (255 - full) * std::min(light_full, light - light_full) / light_full;
        result |= static_cast<uint32_t>(channel) << shift;
    }
    return result;
}

struct PanelFade {
    int light = light_full;
    int opacity = 255;
};

// How what we draw from the upper screen fades over a map of the lower screen. `upper` and `lower` are the lights of
// the two. While both fade the same way, our panels take the same change of colour as the map. A fade that the map does
// not take part in makes them see-through instead: the DS turns its upper screen black when Unit Info closes, and on a
// bright map that would stand there as black shapes. `own` is the opacity without any fade (Tracker::own_opacity).
inline PanelFade panel_fade(int upper, int lower, int own = 255) {
    const auto strength = [](int light) { return std::min(light_full, std::abs(light - light_full)); };
    const int upper_fade = strength(upper);
    const int lower_fade = strength(lower);
    const bool is_same_way = lower_fade > 0 && (upper < light_full) == (lower < light_full);
    if (upper_fade == 0 || (is_same_way && upper_fade <= lower_fade)) {
        return {upper, own};
    }
    const int shared_fade = is_same_way ? lower_fade : 0;
    return {is_same_way ? lower : light_full, (light_full - upper_fade) * own / (light_full - shared_fade)};
}

} // namespace viewer_clan_page
