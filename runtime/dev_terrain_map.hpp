// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "dev_terrain_projection.hpp"
#include <cstdint>

// Read-only view of the battle map the game is drawing. The layout follows the
// game's two map passes (0x0208CAFC and 0x0208CE30, supported revision) and
// was checked against every map file on the cartridge: 89 maps, 24,295 tiles,
// all of them upright rectangles. Nothing here writes to the simulated machine.
namespace terrain_projection {
using Memory = const std::uint8_t* (*)(std::uint32_t address, unsigned bytes);

enum class Cover : unsigned {
    extended,   // side tiles added
    complete,   // map verified, no tile lies in the side strips
    uncut,      // zoomed out or turned: the game itself sends every tile
    no_map,     // no battle map on screen
    absent,     // a map is loaded but this picture does not contain it
    zoomed,     // zoomed in, projection not verified
    layout,     // map data outside the checked layout
    shape,      // a tile is not an upright rectangle
    mismatch,   // a tile of the original view is not where it is expected
    order,      // draw list not in the expected order
    full,       // no room for the extra tiles
    count
};
constexpr const char* name(Cover c) {
    constexpr const char* names[] = {"extended", "complete", "uncut", "no_map", "absent", "zoomed",
                                     "layout", "shape", "mismatch", "order", "full"};
    return c < Cover::count ? names[static_cast<unsigned>(c)] : "?";
}
// True when the side strips can lack tiles the wide setting would have drawn.
constexpr bool loses(Cover c) { return c >= Cover::absent && c < Cover::count; }

struct Material {
    std::uint32_t attr = 0, texture = 0, palette = 0;
    bool translucent = false;
    template<class Poly> bool of(const Poly& p) const {
        return p.Attr == attr && p.TexParam == texture && p.TexPalette == palette &&
            p.Translucent == translucent && !p.WBuffer && !p.PerspectiveProjection &&
            !p.IsShadowMask && !p.IsShadow;
    }
};

class MapView {
    static constexpr std::uint32_t root = 0x0212eea8u; // the map object the drawing code uses
    static constexpr unsigned record = 60;
    const std::uint8_t *object = nullptr, *view = nullptr, *table = nullptr;
    const std::uint8_t *textures = nullptr, *palettes = nullptr;
    unsigned textureCount = 0, paletteCount = 0;

    static int word(const std::uint8_t* a) { return a[0] | (int(a[1]) << 8); }
    static int half(const std::uint8_t* a) { return std::int16_t(word(a)); }
    static std::uint32_t addr(const std::uint8_t* a) {
        return unsigned(word(a)) | (unsigned(word(a + 2)) << 16);
    }
    // A power-of-two texture side as the hardware's size code (8 << code).
    static unsigned size_code(unsigned side) {
        for (unsigned i = 0; i < 8; ++i) if ((side >> (3 + i)) & 1) return i;
        return 0;
    }
public:
    int x = 0, y = 0;
    unsigned zoom = 0, turn = 0;
    unsigned tiles = 0;   // first pass
    unsigned upper = 0;   // second pass
    unsigned groups = 0, upperGroups = 0;

    // False when the game has no battle map to draw.
    bool open(Memory memory) {
        const auto* p = memory(root, 4);
        if (!p) return false;
        const std::uint32_t at = addr(p);
        object = at ? memory(at, 256) : nullptr;
        if (!object || !(addr(object + 12) & 1)) return false; // the game's own "draw the map" flag
        view = object + 32;
        x = half(view) - half(view + 4);
        y = half(view + 2) - half(view + 6);
        zoom = addr(view + 16);
        turn = unsigned(word(view + 20));
        groups = view[24];
        upperGroups = view[44];
        tiles = upper = 0;
        if (groups > 9 || upperGroups > 36) return true;
        for (unsigned i = 0; i < groups; ++i) tiles += unsigned(word(view + 26 + 2 * i));
        for (unsigned i = 0; i < upperGroups; ++i) upper += unsigned(word(view + 46 + 2 * i));
        return true;
    }
    // Resolves the tile table and the texture and palette lists.
    bool load(Memory memory) {
        if (!tiles || groups > 9 || upperGroups > 36 || tiles + upper > 4096 ||
            unsigned(word(view + 22)) != tiles) return false;
        // Every group is read through its first tile, so none may be empty.
        for (unsigned i = 0; i < groups; ++i) if (!group_size(i)) return false;
        for (unsigned i = 0; i < upperGroups; ++i) if (!upper_group_size(i)) return false;
        table = memory(addr(view + 208), 12 + record * (tiles + upper));
        const std::uint32_t tex = addr(view + 216), pal = addr(view + 220);
        const auto *t = memory(tex, 16), *q = memory(pal, 16);
        if (!table || !t || !q || addr(t) != 0x20584554u || addr(q) != 0x54544c50u) return false; // "TEX ", "PLTT"
        textureCount = addr(t + 8);
        paletteCount = addr(q + 8);
        if (!textureCount || textureCount > 256 || !paletteCount || paletteCount > 256) return false;
        textures = memory(tex + 16, 12 * textureCount);
        palettes = memory(pal + 16, 4 * paletteCount);
        return textures && palettes;
    }
    unsigned group_size(unsigned i) const { return unsigned(word(view + 26 + 2 * i)); }
    const std::uint8_t* tile(unsigned i) const { return table + 12 + record * i; }
    // Animated map parts are switched with 80 bits, one per tile family.
    bool switched_off(const std::uint8_t* r) const { return (view[198 + r[54] / 8] >> (r[54] % 8)) & 1; }
    static bool valid(const std::uint8_t* r) { return r[54] < 80; }

    static bool upright(const std::uint8_t* r) {
        return half(r + 12) == half(r) && half(r + 14) == half(r + 26) &&
            half(r + 36) == half(r + 24) && half(r + 38) == half(r + 2) &&
            half(r + 18) == half(r + 6) && half(r + 20) == half(r + 32) &&
            half(r + 42) == half(r + 30) && half(r + 44) == half(r + 8) &&
            half(r) < half(r + 24) && half(r + 2) < half(r + 26);
    }
    Tile place(const std::uint8_t* r, int depth) const {
        return {half(r) - x, half(r + 2) - y, half(r + 24) - x, half(r + 26) - y, depth,
                16 * half(r + 6), 16 * half(r + 8), 16 * half(r + 30), 16 * half(r + 32)};
    }
    unsigned upper_group_size(unsigned i) const { return unsigned(word(view + 46 + 2 * i)); }

    // First pass: one picture for the whole pass.
    static int depth(const std::uint8_t* r) { return half(r + 58); }
    // Second pass (water, light, roofs): each group has its own picture, each
    // tile its own strength and polygon number.
    static unsigned strength(const std::uint8_t* r) { return r[52]; }
    static unsigned number(const std::uint8_t* r) { return ((unsigned(word(r + 56)) >> 1) & 3) + 1; }
    // Its depth has two parts: whole steps like the first pass, and the rest in
    // hardware units. False for depth kinds no map of the game uses.
    bool upper_depth(const std::uint8_t* r, int& steps, int& nearer) const {
        if (r[53] > 1 || r[55] > 1) return false;
        steps = half(r + 4) + (r[53] ? 72 : 104);
        nearer = r[55] ? 2048 : 0; // the layer step is rounded to half a unit
        if (upper_direct()) { // without the depth scale and the layer step
            nearer = 2048 * ((steps + 63) / 64);
            steps = 0;
        }
        return true;
    }
    // Map 84 draws its second pass this way.
    bool upper_direct() const { return (addr(object + 12) >> 10) & 1; }
    bool material(const std::uint8_t* r, unsigned alpha, unsigned id, Material& m) const {
        const std::uint32_t mode = addr(view + 172);
        if (r[50] >= textureCount || r[51] >= paletteCount || mode > 2 || !alpha || alpha > 31) return false;
        const auto *t = textures + 12 * r[50], *q = palettes + 4 * r[51];
        const unsigned format = t[4], colours = q[0];
        if (!format || format > 7 || colours > 7) return false;
        m.attr = (id << 24) | (alpha << 16) | (mode << 4) | 0xc0u | ((addr(view + 168) & 1) ? 0x8000u : 0u);
        m.texture = (std::uint32_t(format) << 26) | ((addr(view + 180) + addr(t + 8)) >> 3) | 0x40000000u |
            (size_code(unsigned(word(t))) << 20) | (size_code(unsigned(word(t + 2))) << 23) |
            (format == 4 ? 0x20000000u : 0u);
        m.palette = (std::uint32_t(word(view + 192)) + std::uint32_t(word(q + 2))) >> (colours == 2 ? 3 : 4);
        m.translucent = ((format == 1 || format == 6) && !(m.attr & 0x10u)) || alpha < 31;
        return true;
    }
};
// The game's own test for sending a tile to the 256-pixel view (0x0208B0BC).
constexpr bool in_view(const Tile& t) { return t.right > 0 && t.bottom > 0 && t.left < 256 && t.top < 192; }
constexpr bool in_strip(const Tile& t, int pad) {
    return !in_view(t) && t.right > -pad && t.left < 256 + pad && t.bottom > 0 && t.top < 192;
}
} // namespace terrain_projection
