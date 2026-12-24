// SPDX-License-Identifier: GPL-3.0-or-later
#include "dev_terrain_projection.hpp"
#include <algorithm>
#include <climits>
#include <cstdio>
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); return 1; } } while (0)

// A vertex as the geometry engine has it, for the comparison with the staged clipping itself.
struct Vertex { std::int32_t Position[4]{}, Color[3]{}; std::int16_t TexCoords[2]{}; bool Clipped = false; };

int main() {
    using namespace terrain_projection;
    Projected p{};
    Tile t{256, 32, 272, 48, 300, 0, 384, 256, 640};
    CHECK(extra(t, 342, p));
    CHECK(p.x.first == 299 && p.x.last == 315 && p.y.first == 32 && p.y.last == 48);
    CHECK(p.x.texFirst == 0 && p.x.texLast == 256 && p.depth == 15547904);
    CHECK(p.x.subFirst / 16 == p.x.first && p.y.subLast / 16 == p.y.last);
    t.left = 255;
    CHECK(!extra(t, 342, p)); // already visible
    t = {-16, 0, 0, 16, 0, 256, 0, 0, 256};
    CHECK(extra(t, 342, p) && p.x.first == 27 && p.x.last == 43 && p.x.texFirst == 256);
    t.right = 1;
    CHECK(!extra(t, 342, p));
    t = {-70, 176, -38, 208, 4095, 0, 0, 512, 512};
    CHECK(extra(t, 342, p) && p.x.first == 0 && p.y.last == 192);
    CHECK(p.x.texFirst == 432 && p.y.texLast < 512); // 27 of the tile's 32 columns are outside
    t.right = -43;
    CHECK(!extra(t, 342, p));
    t = {272, -24, 304, 56, 42, 2048, 0, 2560, 1280};
    CHECK(extra(t, 342, p) && p.x.last == 342 && p.y.first == 0);
    CHECK(p.x.texLast == 2480 && p.y.texFirst == 383);
    // Exact multiples of three used to select the next texture row.
    Tile clipped{260, -3, 276, 69, 42, 0, 0, 256, 1152};
    CHECK(extra(clipped, 342, p));
    CHECK(p.y.first == 0 && p.y.last == 69 && p.y.texFirst == 47 && p.y.texLast == 1152);
    clipped.v0 = 1152;
    clipped.v1 = 0;
    CHECK(extra(clipped, 342, p) && p.y.texFirst == 1105 && p.y.texLast == 0);
    clipped.top = 0;
    clipped.bottom = 192;
    CHECK(extra(clipped, 342, p) && p.y.texFirst == 1152 && p.y.texLast == 0);
    CHECK(p.y.first == 0 && p.y.last == 192);
    CHECK(detail::clip_y(-32768) < -4096 && detail::clip_y(32767) > 4096);
    CHECK(!extra(t, 256, p) && !extra(t, 341, p) && !extra(t, INT_MAX, p));
    t.left = 299;
    CHECK(!extra(t, 342, p));
    t.left = 256;
    t.top = INT_MIN;
    CHECK(!extra(t, 342, p));
    t.top = 192;
    t.bottom = INT_MAX;
    CHECK(!extra(t, 342, p));
    t.top = 16;
    t.bottom = 16;
    CHECK(!extra(t, 342, p));
    t.bottom = 32;
    t.u0 = INT_MAX;
    CHECK(!extra(t, 342, p));
    // Every place across the picture: the tile is where the staged clipping puts the same four
    // corners, and that is its DS pixel plus one side. The old rounding fails right of the centre.
    for (const int size : {8, 16, 24, 32, 96})
        for (const bool mirrored : {false, true})
            for (int x = -43 - size; x <= 300; ++x) {
                Tile m{x, 40, x + size, 56, 7, 512, 0, 512 + 16 * size, 256};
                if (mirrored) std::swap(m.u0, m.u1);
                const bool seen = project(m, 342, p);
                CHECK(seen == (x + size > -43 && x < 299));
                if (!seen) continue;
                CHECK(p.x.first == std::max(x + 43, 0) && p.x.last == std::min(x + size + 43, 342));
                CHECK(p.x.subFirst == 16 * p.x.first && p.x.subLast == 16 * p.x.last);
                Vertex v[10]{};
                for (int i = 0; i < 4; ++i) {
                    const bool right = i >= 2;
                    v[i].Position[0] = ((right ? m.right : m.left) - 128) * 32;
                    v[i].Position[1] = i == 1 || i == 2 ? -256 : 256;
                    v[i].Position[3] = 4096;
                    v[i].TexCoords[0] = std::int16_t(right ? m.u1 : m.u0);
                }
                CHECK(dev_wide_clip::clip(v, 4, 0, 342) == 4);
                int firsts = 0, lasts = 0;
                for (int i = 0; i < 4; ++i) {
                    const int at = dev_wide_clip::pixel(v[i].Position[0], 4096, 342);
                    firsts += at == p.x.first && v[i].TexCoords[0] == p.x.texFirst;
                    lasts += at == p.x.last && v[i].TexCoords[0] == p.x.texLast;
                }
                CHECK(firsts == 2 && lasts == 2);
            }
    return 0;
}
