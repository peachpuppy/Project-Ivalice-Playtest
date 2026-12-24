// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "dev_wide_clip.hpp"
#include <cstdint>

// Projection experiment for axis-aligned map tiles at normal zoom. Coordinates
// are relative to the original camera. The caller owns the texture and layer.
// Pure arithmetic only: this helper cannot modify the simulated machine.
namespace terrain_projection {
struct Tile {
    int left, top, right, bottom, depth;
    int u0, v0, u1, v1; // signed sixteenths of a texel
};
struct Axis {
    int first, last;       // projected pixels, last exclusive
    int subFirst, subLast; // projected sixteenths of a pixel
    int texFirst, texLast;
};
struct Projected {
    Axis x, y;
    int depth;
};

namespace detail {
constexpr int limit = 4096;
constexpr bool tex_range(int t) { return t >= -32768 && t <= 32767; }

// Clip from the outside endpoint toward the inside. The direction matters
// because the integer quotient truncates toward zero.
constexpr int cut(int from, int to, int distance, int span) {
    return from + static_cast<int>(std::int64_t(to - from) * distance / span);
}
constexpr bool project_axis(int a, int b, int t0, int t1, int pixels, Axis& dst) {
    if (b <= a || b <= -limit || a >= limit || !tex_range(t0) || !tex_range(t1)) return false;
    if (a < -limit) {
        t0 = cut(t0, t1, -limit - a, b - a);
        a = -limit;
    }
    if (b > limit) {
        t1 = cut(t1, t0, b - limit, b - a);
        b = limit;
    }
    const int left = ((a + limit) * pixels * 16) / (2 * limit);
    const int right = ((b + limit) * pixels * 16) / (2 * limit);
    dst = {left / 16, right / 16, left, right, t0, t1};
    return dst.first < dst.last;
}
// Across the picture the staged geometry engine keeps the game's own x (32 units per DS pixel) and
// clips at the edges of the wide view, so a tile lies on its DS pixel plus the width of one side
// (dev_wide_clip.hpp). The same functions are used here: a second formula could drift from them.
constexpr bool project_x(int left, int right, int t0, int t1, int width, Axis& dst) {
    constexpr int w = limit; // one, in the hardware's 20.12 numbers
    const unsigned view = static_cast<unsigned>(width);
    int a = (left - 128) * 32, b = (right - 128) * 32;
    const int edge = dev_wide_clip::edge(w, view);
    if (b <= a || b <= -edge || a >= edge || !tex_range(t0) || !tex_range(t1)) return false;
    const int span = (b - a) * 256;
    const auto beyondLeft = dev_wide_clip::inside(a, w, view, -1), beyondRight = dev_wide_clip::inside(b, w, view, 1);
    const int u0 = t0, u1 = t1;
    if (beyondLeft < 0) { t0 = cut(u0, u1, static_cast<int>(-beyondLeft), span); a = -edge; }
    if (beyondRight < 0) { t1 = cut(u1, u0, static_cast<int>(-beyondRight), span); b = edge; }
    dst = {dev_wide_clip::pixel(a, w, view), dev_wide_clip::pixel(b, w, view),
           dev_wide_clip::sixteenth(a, w, view), dev_wide_clip::sixteenth(b, w, view), t0, t1};
    return dst.first < dst.last;
}
constexpr int clip_y(int y) {
    // Normal zoom uses a negative 20.12 coefficient. Reflecting the
    // fixed-point result into screen space rounds toward positive infinity.
    // Using 8192/192 instead loses one unit at positive multiples of three,
    // which shifts the texture when a tile crosses the top of the view.
    const std::int64_t scaled = std::int64_t(y) * 174763;
    return static_cast<int>((scaled + (scaled > 0 ? 4095 : 0)) / 4096) - limit;
}
} // namespace detail

// Input edges describe a rectangle, before clipping. The original camera
// begins at (0,0) even when the output includes the side strips.
constexpr bool project(const Tile& t, int width, Projected& out) {
    if (width <= 256 || width > 510 || (width & 1) || t.left >= t.right ||
        t.top >= t.bottom || t.bottom <= 0 || t.top >= 192 ||
        t.depth < 0 || t.depth > 4095) return false;
    const int pad = (width - 256) / 2;
    if (t.right <= -pad || t.left >= 256 + pad ||
        t.left < -32768 || t.right > 32767 || t.top < -32768 || t.bottom > 32767) return false;
    Projected v{};
    if (!detail::project_x(t.left, t.right, t.u0, t.u1, width, v.x) ||
        !detail::project_axis(detail::clip_y(t.top), detail::clip_y(t.bottom), t.v0, t.v1, 192, v.y))
        return false;
    v.depth = 16776704 - t.depth * 4096;
    out = v;
    return true;
}
// The four corners are drawn in the order top-left, bottom-left, bottom-right,
// top-right. Clipping may start the ring at another corner, so compare by
// corner instead of by index.
template<class Poly>
bool drawn_as(const Poly& p, const Projected& q) {
    unsigned seen = 0;
    if (p.NumVertices != 4 || p.Type != 0 || p.Degenerate) return false;
    for (unsigned j = 0; j < 4; ++j) {
        const auto& v = *p.Vertices[j];
        const bool right = v.FinalPosition[0] == q.x.last;
        const bool bottom = v.FinalPosition[1] == q.y.last;
        if (p.FinalW[j] != 4096 || p.FinalZ[j] != q.depth ||
            v.FinalPosition[0] != (right ? q.x.last : q.x.first) ||
            v.FinalPosition[1] != (bottom ? q.y.last : q.y.first) ||
            v.TexCoords[0] != (right ? q.x.texLast : q.x.texFirst) ||
            v.TexCoords[1] != (bottom ? q.y.texLast : q.y.texFirst)) return false;
        seen |= 1u << ((right ? 1 : 0) | (bottom ? 2 : 0));
    }
    return seen == 15;
}
// Never submit a second copy of a tile that straddles the old boundary.
constexpr bool extra(const Tile& t, int width, Projected& out) {
    return (t.right <= 0 || t.left >= 256) && project(t, width, out);
}
} // namespace terrain_projection
