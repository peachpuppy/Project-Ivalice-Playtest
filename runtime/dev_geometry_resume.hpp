#pragma once

#include <cstdint>

// The video section precedes the geometry section in a snapshot. Keep the hint here until
// the 3D device has its own list back. Video-only builds need no geometry symbols.
namespace geometry_resume {

constexpr uint32_t placed = 1u;
constexpr uint32_t requested = 2u;
constexpr uint32_t present = 4u;
inline bool shifted = false;
inline unsigned ui_shift = 0;
inline uint32_t pending = 0;

} // namespace geometry_resume

// The window can request a different layout after VBlank placed the pending picture.
inline uint32_t dev_geometry_save_hud() {
    return geometry_resume::present | (geometry_resume::shifted ? geometry_resume::placed : 0u) |
           (geometry_resume::ui_shift ? geometry_resume::requested : 0u);
}

inline void dev_geometry_load_hud(uint32_t flags) {
    geometry_resume::pending = flags;
}
