// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Widescreen horizontal clipping and projection for melonDS's geometry engine. The staged copy of
// GPU3D.cpp calls it (tools/prepare_dev_soft3d_source.py), only when the picture is wider than 256.
// clip() and pixel() follow melonDS's ClipAgainstPlane/ClipSegment and ProjectVertex (copyright
// 2016-2024 melonDS team, GPL-3.0-or-later; ndsrecomp modifications copyright 2026 Matthew Stanley),
// changed in 2026 by the Project Ivalice contributors.
//
// The pinned file widens the view by scaling every vertex's x by 256/width first. The result is a
// whole number rounded toward zero, and the projection then rounds down: a vertex exactly on a DS
// pixel right of the centre came out one pixel left of it. Letters crossing the centre were drawn
// 15 px wide and the next one covered their last column. No rounding of the scaled x is right for
// every position (it has fewer steps than the original), so x stays as the game sent it, the view
// is clipped at +-w*width/256, and a pixel is the DS's own pixel plus the width of one side.
#include <algorithm>
#include <cstdint>

namespace dev_wide_clip {
constexpr std::int64_t floor_div(std::int64_t a, std::int64_t b) { // b > 0
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}
// Distance to the view's right (plane 1) or left (plane -1) edge, in 1/256 of a clip unit;
// negative outside.
constexpr std::int64_t inside(std::int32_t x, std::int32_t w, unsigned width, int plane) {
    return std::int64_t(w) * width - std::int64_t(x) * plane * 256;
}
// The first whole x at or past the edge, so a clipped vertex always lands on the edge pixel.
constexpr std::int32_t edge(std::int32_t w, unsigned width) {
    return static_cast<std::int32_t>(-floor_div(-std::int64_t(w) * width, 256));
}
// The game's own depth of a vertex, as the polygon keeps it.
constexpr std::int32_t depth(std::int32_t z, std::int32_t w) {
    if (!w) return 0x7FFE00;
    const std::int64_t d = (std::int64_t(z) * 0x4000 / w + 0x3FFF) * 0x200;
    return static_cast<std::int32_t>(std::clamp<std::int64_t>(d, 0, 0xFFFFFF));
}
// Columns that some pieces keep beyond both sides of the view. The big world map is moved after the game has drawn it
// (dev_ui::overworld_shift). Clipped at the view, whatever came in with it was missing: land, the player, the map
// itself. The menus and boxes in front of the map keep the view's edges, because their layout goes by them.
struct Surroundings {
    unsigned columns = 0;
    std::int32_t nearest_depth = 0; // of the map's pieces; the names of its regions lie at depth 0
};
inline Surroundings surroundings; // set once per picture, before the game sends the next one (dev_geometry.cpp)
template<class Vertex>
unsigned clip_width(const Vertex& vertex, unsigned width) {
    const std::int32_t at = depth(vertex.Position[2], vertex.Position[3]);
    const bool is_on_the_map = at == 0 || at >= surroundings.nearest_depth;
    return is_on_the_map ? width + 2 * surroundings.columns : width;
}
// Farther out than the first whole x at the view's edge, where clip() puts the vertices that it cuts there.
constexpr bool is_beyond_view(std::int64_t at, std::int64_t reach) { return at >= reach + 256 || at <= -reach - 256; }
// Screen x of a clipped vertex; w is the vertex's 24-bit w. 0..width, or outside for a piece that goes on there.
constexpr std::int32_t pixel(std::int32_t x, std::uint32_t w, unsigned width) {
    if (!w) return 0;
    const std::int64_t reach = std::int64_t(w) * width, at = std::int64_t(x) * 256;
    const bool is_beyond = is_beyond_view(at, reach);
    if (!is_beyond && at >= reach) return static_cast<std::int32_t>(width);
    if (!is_beyond && at <= -reach) return 0;
    std::int64_t from = std::int64_t(x) + w, den = w;
    if (w > 0xFFFF) { from >>= 1; den >>= 1; } // the DS's 32-bit divider, as in ProjectVertex
    const std::int64_t p = floor_div(from * 256, den * 2) + (width - 256) / 2;
    return static_cast<std::int32_t>(is_beyond ? p : std::clamp<std::int64_t>(p, 0, width));
}
// The same in sixteenths of a pixel (melonDS computes these without the divider's limit).
constexpr std::int32_t sixteenth(std::int32_t x, std::uint32_t w, unsigned width) {
    if (!w) return 0;
    const std::int64_t reach = std::int64_t(w) * width, at = std::int64_t(x) * 256;
    const bool is_beyond = is_beyond_view(at, reach);
    if (!is_beyond && at >= reach) return static_cast<std::int32_t>(width * 16);
    if (!is_beyond && at <= -reach) return 0;
    const std::int64_t p = floor_div((std::int64_t(x) + w) * 4096, std::int64_t(w) * 2) + (width - 256) * 8;
    return static_cast<std::int32_t>(is_beyond ? p : std::clamp<std::int64_t>(p, 0, width * 16));
}

template<class Vertex>
void cut(Vertex& out, const Vertex& in, const Vertex& to, unsigned width, int plane) {
    const std::int64_t num = inside(in.Position[0], in.Position[3], width, plane);
    const std::int64_t den = num - inside(to.Position[0], to.Position[3], width, plane);
    const auto mix = [&](std::int64_t a, std::int64_t b) { return a + (b - a) * num / den; };
    for (int k = 1; k < 4; ++k) out.Position[k] = static_cast<std::int32_t>(mix(in.Position[k], to.Position[k]));
    out.Position[0] = plane * edge(out.Position[3], width);
    for (int k = 0; k < 3; ++k) out.Color[k] = static_cast<std::int32_t>(mix(in.Color[k], to.Color[k]));
    for (int k = 0; k < 2; ++k) out.TexCoords[k] = static_cast<std::int16_t>(mix(in.TexCoords[k], to.TexCoords[k]));
    out.Clipped = true;
}
// melonDS's clipping of one polygon against the left and right planes, at the wide edges.
template<class Vertex>
int clip(Vertex* vertices, int count, int start, unsigned view_width) {
    const unsigned width = count > 0 ? clip_width(vertices[std::min(start, count - 1)], view_width) : view_width;
    Vertex temp[10];
    const auto pass = [&](Vertex* from, Vertex* to, int n, int plane) {
        const auto in = [&](const Vertex& v) { return inside(v.Position[0], v.Position[3], width, plane) >= 0; };
        int c = start;
        for (int i = start; i < n; ++i) {
            const Vertex v = from[i];
            if (in(v)) { to[c++] = v; continue; }
            for (const int j : {i ? i - 1 : n - 1, i + 1 < n ? i + 1 : 0})
                if (in(from[j])) cut(to[c++], v, from[j], width, plane);
        }
        return c;
    };
    if (start == 2) { temp[0] = vertices[0]; temp[1] = vertices[1]; }
    count = pass(vertices, temp, count, 1);
    count = pass(temp, vertices, count, -1);
    for (int i = 0; i < count; ++i)
        for (auto& k : vertices[i].Color) k = (k & ~0xFFF) + 0xFFF; // checkme (melonDS)
    return count;
}
// Is this the right-hand vertex of a layer drawn across the DS picture? The game ends such layers on
// the picture's edge (256) or one column past it. `side`: columns added on the left.
constexpr bool ds_right_edge(std::int32_t x, std::int32_t side) { return x == side + 256 || x == side + 257; }
// The same for the left-hand vertex. While the camera moves back for a summon, the sky begins one column before the
// picture.
constexpr bool ds_left_edge(std::int32_t x, std::int32_t side) { return x == side || x == side - 1; }
// Does a layer reach over the whole width of the DS picture? While the camera zooms, the game scales the sky together
// with the map, so its two ends can lie any number of columns outside the picture.
constexpr bool covers_ds_picture(std::int32_t left, std::int32_t right, std::int32_t side) {
    return left <= side && right >= side + 256;
}
} // namespace dev_wide_clip
