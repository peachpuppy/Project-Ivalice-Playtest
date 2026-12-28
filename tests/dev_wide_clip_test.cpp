// SPDX-License-Identifier: GPL-3.0-or-later
// Widescreen clipping and projection (runtime/dev_wide_clip.hpp). Authored vertices only.
#include "dev_wide_clip.hpp"
#include <cstdio>
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); return 1; } } while (0)

namespace {
struct Vertex { std::int32_t Position[4]{}, Color[3]{}; std::int16_t TexCoords[2]{}; bool Clipped = false; };
struct Point { int whole, fine; };
// The 256-wide picture: ProjectVertex as melonDS has it, for -w <= x <= w.
Point ds(int x, std::uint32_t w) {
    std::uint32_t from = std::uint32_t(x) + w, den = w;
    if (w > 0xFFFF) { from >>= 1; den >>= 1; }
    return {int((from * 256u / (den << 1)) & 0x1FF), int((std::int64_t(std::uint32_t(x) + w) * 256 << 4) / (std::int64_t(w) << 1))};
}
// How the pinned file widened the view: x scaled to a whole number first, rounded toward zero.
int scaled(int x, std::uint32_t w, unsigned width) {
    const int small = int(std::int64_t(x) * 256 / int(width));
    return int((std::uint32_t(small) + w) * width / (w << 1));
}
constexpr unsigned widths[] = {258, 342, 384, 448};
constexpr std::int32_t map_z = 8367616; // the big world map's depth

// An upright piece between two DS columns at one depth, one texel per pixel.
void upright_piece(int left, int right, std::int32_t depth, Vertex* v) {
    for (int i = 0; i < 4; ++i) {
        const bool is_right = i >= 2;
        v[i] = {};
        v[i].Position[0] = ((is_right ? right : left) - 128) * 32;
        v[i].Position[1] = i == 1 || i == 2 ? -4096 : 4096;
        v[i].Position[2] = depth / 2048 - 4096;
        v[i].Position[3] = 4096;
        v[i].TexCoords[0] = std::int16_t(is_right ? (right - left) * 16 : 0);
    }
}

// The big world map moves in 16:9 after the game has drawn it. What comes into the picture then has to be there.
bool map_pieces_go_on_beyond_the_view() {
    using namespace dev_wide_clip;
    Vertex v[10];
    surroundings = {43, 2800000};
    upright_piece(-109, 256, map_z, v); // the map with the camera in the far east
    if (clip(v, 4, 0, 342) != 4) return false;
    if (pixel(v[0].Position[0], 4096, 342) != -43 || v[0].TexCoords[0] != (109 - 86) * 16) return false;
    if (pixel(v[2].Position[0], 4096, 342) != 299 || v[2].Clipped) return false;
    upright_piece(303, 360, map_z, v); // a region wholly outside: columns 346 to 403 of the picture
    if (clip(v, 4, 0, 342) != 4) return false;
    if (pixel(v[0].Position[0], 4096, 342) != 346 || sixteenth(v[0].Position[0], 4096, 342) != 346 * 16) return false;
    if (pixel(v[2].Position[0], 4096, 342) != 385) return false;
    upright_piece(343, 360, map_z, v); // farther than the map ever moves
    if (clip(v, 4, 0, 342) != 0) return false;
    upright_piece(290, 306, 11776, v); // a menu in front of the map still ends at the view's edge
    if (clip(v, 4, 0, 342) != 4 || pixel(v[2].Position[0], 4096, 342) != 342) return false;
    upright_piece(303, 319, 11776, v);
    if (clip(v, 4, 0, 342) != 0) return false;
    upright_piece(290, 306, 0, v); // a region's name
    if (clip(v, 4, 0, 342) != 4 || pixel(v[2].Position[0], 4096, 342) != 349) return false;
    surroundings = {}; // no big map
    upright_piece(303, 360, map_z, v);
    return clip(v, 4, 0, 342) == 0;
}
}

int main() {
    using namespace dev_wide_clip;
    // Every whole DS column 0..256 lands on the same column plus one side, for several depths.
    for (const unsigned width : widths) for (const int w : {128, 1024, 4096, 5120, 12288, 65536, 0x40000}) {
        const int side = int(width - 256) / 2;
        for (int column = 0; column <= 256; ++column) {
            const int x = (column - 128) * (w / 128);
            CHECK(ds(x, w).whole == column);
            CHECK(pixel(x, w, width) == column + side && sixteenth(x, w, width) == (column + side) * 16);
        }
    }
    // The old way at 16:9: columns up to the centre right, every one after it one pixel left.
    for (int column = 0; column <= 256; ++column)
        CHECK(scaled((column - 128) * 32, 4096, 342) == column + 43 - (column > 128));
    // Positions between columns too: the 256-wide picture's own rounding, over its whole width.
    for (const unsigned width : widths) for (const std::uint32_t w : {1u, 3u, 127u, 1000u, 4095u, 4096u, 4097u, 65535u, 65536u, 65537u, 0xFFFFFFu}) {
        const int side = int(width - 256) / 2, step = w > 20000 ? int(w / 5000) : 1;
        for (std::int64_t at = -std::int64_t(w); at <= w; at += step) {
            const int x = int(at);
            CHECK(pixel(x, w, width) == ds(x, w).whole + side && sixteenth(x, w, width) == ds(x, w).fine + side * 16);
        }
    }
    // The sides: no step backwards, both edges reached exactly, nothing outside.
    for (const unsigned width : widths) for (const std::uint32_t w : {1u, 100u, 4096u, 65537u, 65538u}) {
        const int end = edge(int(w), width);
        CHECK(pixel(-end, w, width) == 0 && pixel(end, w, width) == int(width));
        CHECK(sixteenth(-end, w, width) == 0 && sixteenth(end, w, width) == int(width) * 16);
        int last = 0;
        for (int x = -end; x <= end; ++x) { const int p = pixel(x, w, width); CHECK(p >= last && p <= int(width)); last = p; }
    }
    CHECK(edge(4096, 342) == 5472 && edge(4096, 384) == 6144 && edge(1000, 342) == 1336 && !edge(0, 342));
    CHECK(!pixel(0, 0, 342) && !sixteenth(77, 0, 342));

    // A letter cell across the centre is 16 px wide, and the next one starts where the DS starts it.
    const auto quad = [](int left, int right, Vertex* v) {
        for (int i = 0; i < 4; ++i) {
            v[i] = {};
            v[i].Position[0] = ((i >= 2 ? right : left) - 128) * 32; v[i].Position[3] = 4096;
            v[i].Position[1] = i == 1 || i == 2 ? -4096 : 4096;
            v[i].TexCoords[0] = std::int16_t(i >= 2 ? 256 : 0);
            for (auto& c : v[i].Color) c = 0x1FFFF;
        }
    };
    Vertex v[10];
    quad(121, 137, v);
    CHECK(clip(v, 4, 0, 342) == 4);
    CHECK(pixel(v[0].Position[0], 4096, 342) == 164 && pixel(v[2].Position[0], 4096, 342) == 180);
    for (int i = 0; i < 4; ++i) CHECK(!v[i].Clipped && v[i].Color[0] == 0x1FFFF);

    // A tile over the right edge: cut there at its own texture position. Left mirrors it.
    quad(290, 306, v);
    CHECK(clip(v, 4, 0, 342) == 4);
    int cut_count = 0;
    for (int i = 0; i < 4; ++i) if (v[i].Clipped) {
        ++cut_count;
        CHECK(pixel(v[i].Position[0], 4096, 342) == 342 && v[i].TexCoords[0] == 9 * 16);
    }
    CHECK(cut_count == 2);
    quad(-50, -34, v);
    CHECK(clip(v, 4, 0, 342) == 4);
    for (int i = 0; i < 4; ++i) if (v[i].Clipped) CHECK(!pixel(v[i].Position[0], 4096, 342) && v[i].TexCoords[0] == 7 * 16);
    CHECK(map_pieces_go_on_beyond_the_view());
    // Wholly outside, exactly on the edge, and wider than the view.
    quad(300, 316, v);  CHECK(clip(v, 4, 0, 342) == 0);
    quad(283, 299, v);  CHECK(clip(v, 4, 0, 342) == 4 && !v[2].Clipped && pixel(v[2].Position[0], 4096, 342) == 342);
    quad(-100, 400, v); CHECK(clip(v, 4, 0, 342) == 4);
    for (int i = 0; i < 4; ++i) CHECK(v[i].Clipped);
    // A strip keeps the two vertices it shares with the polygon before.
    quad(283, 306, v);
    CHECK(clip(v, 4, 2, 342) == 4 && !v[0].Clipped && !v[1].Clipped && v[2].Clipped && v[3].Clipped);
    // Depth changes along the edge that is cut: the new vertex sits on the edge at its own depth.
    quad(120, 306, v);
    v[2].Position[3] = v[3].Position[3] = 3000;
    const int n = clip(v, 4, 0, 342);
    CHECK(n == 4);
    for (int i = 0; i < n; ++i) if (v[i].Clipped)
        CHECK(v[i].Position[3] > 3000 && v[i].Position[3] < 4096 && v[i].Position[0] == edge(v[i].Position[3], 342) &&
              pixel(v[i].Position[0], std::uint32_t(v[i].Position[3]), 342) == 342);
    for (int x = 0; x <= 342; ++x) CHECK(ds_right_edge(x, 43) == (x == 299 || x == 300));
    for (int x = 0; x <= 342; ++x) CHECK(ds_left_edge(x, 43) == (x == 42 || x == 43));
    // A sky that the zooming camera has scaled: it covers the picture however far its ends lie outside.
    CHECK(covers_ds_picture(43, 299, 43));
    CHECK(covers_ds_picture(42, 305, 43));
    CHECK(covers_ds_picture(42, 316, 43));
    CHECK(covers_ds_picture(20, 299, 43));
    CHECK(!covers_ds_picture(44, 316, 43)); // begins inside the picture
    CHECK(!covers_ds_picture(42, 298, 43)); // ends inside the picture
    return 0;
}
