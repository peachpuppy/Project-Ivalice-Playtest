// SPDX-License-Identifier: GPL-3.0-or-later
// The staged melonDS geometry engine and software renderer, driven with authored random polygons:
// what lies in the DS's 256 columns must come out the same in a wider picture, shifted by one side.
// Prints a hash of the 256-wide results; the same test built from the pinned GPU3D.cpp
// (-DIVALICE_PINNED_GEOMETRY, which skips the wide checks) must print the same one.
#include "NDS.h"
#include "GPU3D_Soft.h"
#include "Platform.h"
#ifndef IVALICE_PINNED_GEOMETRY
#include "dev_geometry_backdrop.hpp"
#include "dev_geometry_displays.hpp"
#include "dev_wide_effect.hpp"
#include "dev_geometry_system_pages.hpp"
#include "dev_geometry_roster_scenes.hpp"
#include "dev_geometry_world_map.hpp"
#include "dev_battle_sky_memory.hpp"
#include "dev_wide_background.hpp"
#endif
#include <cstdio>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <random>
#include <vector>

#ifndef IVALICE_PINNED_GEOMETRY
#include "dev_geometry_bands.hpp"

// The wide geometry test has no video backend. Supply only the texture bytes read by the band.
static std::array<uint8_t, 512 * 1024> test_texture;
static uint64_t test_texture_generation;

uint64_t nds_vram_texture_generation() {
    return test_texture_generation;
}

void nds_vram_copy_texture(uint8_t* destination) {
    std::memcpy(destination, test_texture.data(), test_texture.size());
}
#endif

namespace melonDS {
void NDS::SetIRQ(u32, u32) {}
void NDS::ClearIRQ(u32, u32) {}
void NDS::CheckDMAs(u32, u32) {}
void NDS::GXFIFOStall() {}
void NDS::GXFIFOUnstall() {}
bool GPU::MakeVRAMFlat_TextureCoherent(NonStupidBitField<1024>&) noexcept { return false; }
bool GPU::MakeVRAMFlat_TexPalCoherent(NonStupidBitField<256>&) noexcept { return false; }
namespace Platform {
struct Thread {};
struct Semaphore {};
void Log(LogLevel, const char*, ...) {}
Thread* Thread_Create(std::function<void()>) { std::abort(); }
void Thread_Free(Thread*) {}
void Thread_Wait(Thread*) {}
Semaphore* Semaphore_Create() { return new Semaphore; }
void Semaphore_Free(Semaphore* s) { delete s; }
void Semaphore_Reset(Semaphore*) {}
void Semaphore_Wait(Semaphore*) {}
void Semaphore_Post(Semaphore*, int) {}
}
}
extern "C" void dev_time_sample_adopt_thread(void) {}
extern "C" void dev_fail(const char* why) { std::fprintf(stderr, "%s\n", why); std::exit(86); }

namespace {
using namespace melonDS;
unsigned long long checks;
#define CHECK(x) do { ++checks; if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

struct Screen {
    std::unique_ptr<NDS> nds = std::make_unique<NDS>();
    GPU3D& gpu = nds->GPU.GPU3D;
    explicit Screen(unsigned width) {
        gpu.Reset(); gpu.SetEnabled(true, true); gpu.SetRenderWidth(width);
        command(0x60, {0xbfff0000u});
    }
    void command(u32 c, std::initializer_list<u32> params) {
        gpu.WriteToGXFIFO(c);
        for (const u32 p : params) gpu.WriteToGXFIFO(p);
        if (!params.size()) gpu.WriteToGXFIFO(0);
        nds->ARM9Timestamp += 100000; gpu.Run();
    }
    void finish() { command(0x50, {0}); gpu.VBlank(); }
};
struct Corner { int x, y, z; };
struct Shape { unsigned mode, color, count; Corner at[12]; };
struct Scene { bool perspective; int w; std::vector<Shape> shapes; };

// The projection keeps x and y and gives w = the scene's w, or the vertex's own z.
void draw(Screen& s, const Scene& scene) {
    const u32 w = u32(scene.w);
    s.command(0x10, {0});
    if (scene.perspective) s.command(0x16, {4096,0,0,0, 0,4096,0,0, 0,0,2048,4096, 0,0,0,0});
    else s.command(0x16, {4096,0,0,0, 0,4096,0,0, 0,0,4096,0, 0,0,0,w});
    s.command(0x10, {1}); s.command(0x15, {});
    unsigned tag = 0;
    for (const Shape& p : scene.shapes) {
        s.command(0x29, {0x001f00c0u | (tag & 63u) << 24}); s.command(0x2b, {++tag});
        s.command(0x40, {p.mode});
        for (unsigned i = 0; i < p.count; ++i) {
            s.command(0x20, {(p.color * 7919u * (i + 1)) & 0x7fffu});
            s.command(0x22, {(i * 48u) & 0xffffu});
            s.command(0x23, {(u32(p.at[i].x) & 0xffffu) | u32(p.at[i].y) << 16, u32(p.at[i].z) & 0xffffu});
        }
        s.command(0x41, {});
    }
    s.finish();
}
// `reach`: how far shapes may go, in halves of the DS's width; 100 = exactly its edges.
Scene make(std::mt19937& r, bool perspective, int reach, bool whole) {
    const auto pick = [&](int a, int b) { return a + int(r() % unsigned(b - a + 1)); };
    Scene scene{perspective, whole ? 4096 : pick(1500, 9000), {}};
    for (int k = 0; k < 160; ++k) {
        Shape p{unsigned(pick(0, 3)), unsigned(r()), 0, {}}; // mt19937 gives 64-bit values on Linux
        p.count = p.mode == 0 ? 3 : p.mode == 1 ? 4 : p.mode == 2 ? 7 : 8;
        for (unsigned i = 0; i < p.count; ++i) {
            const int z = perspective ? pick(2000, 12000) : pick(-1000, 1000);
            const int w = perspective ? z : scene.w, limit = int(std::int64_t(w) * reach / 100);
            p.at[i] = {std::min(32000, std::max(-32000, pick(-limit, limit))), pick(-w, w), z};
            if (whole) p.at[i] = {pick(-128, 128) * 32, pick(-96, 96) * 4096 / 96, z};
        }
        if (p.mode == 1) { // an upright rectangle, as the game's pages use
            p.at[1] = {p.at[0].x, p.at[2].y, p.at[0].z}; p.at[3] = {p.at[2].x, p.at[0].y, p.at[0].z}; p.at[2].z = p.at[0].z;
            if (perspective && reach == 100) for (Corner& c : p.at) c.x = std::min(p.at[0].z, std::max(-p.at[0].z, c.x)); // its own depth's edges
        }
        scene.shapes.push_back(p);
    }
    return scene;
}
void mix(unsigned long long& h, long long v) { h = (h ^ static_cast<unsigned long long>(v)) * 1099511628211ull; }
void hash_list(unsigned long long& h, GPU3D& gpu) {
    mix(h, gpu.RenderNumPolygons);
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        const Polygon& p = *gpu.RenderPolygonRAM[i];
        for (const long long v : {(long long)p.NumVertices, (long long)p.TexPalette, (long long)p.SortKey, (long long)p.XTop, (long long)p.XBottom, (long long)p.Degenerate}) mix(h, v);
        for (unsigned j = 0; j < p.NumVertices; ++j) {
            const Vertex& v = *p.Vertices[j];
            for (const long long n : {(long long)v.FinalPosition[0], (long long)v.FinalPosition[1], (long long)v.HiresPosition[0], (long long)v.HiresPosition[1],
                                      (long long)v.TexCoords[0], (long long)v.TexCoords[1], (long long)v.FinalColor[0], (long long)p.FinalZ[j], (long long)p.FinalW[j]}) mix(h, n);
        }
    }
}
#ifndef IVALICE_PINNED_GEOMETRY
bool same(const Polygon& a, const Polygon& b, int side) {
    if (a.NumVertices != b.NumVertices || a.SortKey != b.SortKey || a.Degenerate != b.Degenerate || a.FacingView != b.FacingView ||
        a.Type != b.Type || a.VTop != b.VTop || a.VBottom != b.VBottom || a.XTop + side != b.XTop || a.XBottom + side != b.XBottom) return false;
    for (unsigned j = 0; j < a.NumVertices; ++j) {
        const Vertex& p = *a.Vertices[j]; const Vertex& q = *b.Vertices[j];
        if (p.FinalPosition[0] + side != q.FinalPosition[0] || p.FinalPosition[1] != q.FinalPosition[1] ||
            p.HiresPosition[0] + side * 16 != q.HiresPosition[0] || p.HiresPosition[1] != q.HiresPosition[1] ||
            std::memcmp(p.TexCoords, q.TexCoords, sizeof p.TexCoords) || std::memcmp(p.FinalColor, q.FinalColor, sizeof p.FinalColor) ||
            a.FinalZ[j] != b.FinalZ[j] || a.FinalW[j] != b.FinalW[j]) return false;
    }
    return true;
}

struct MapQuad {
    Polygon piece{};
    Vertex corners[4]{};

    MapQuad(GPU3D& gpu, int extra, const dev_ui::Card& card, int depth) {
        piece.NumVertices = 4;
        for (int i = 0; i < 4; ++i) {
            const int x = i < 2 ? card.x0 : card.x1 + 1;
            corners[i].FinalPosition[0] = x + extra;
            corners[i].FinalPosition[1] = i == 1 || i == 2 ? card.y1 + 1 : card.y0;
            corners[i].TexCoords[0] = static_cast<s16>((x - card.x0) * 16);
            piece.Vertices[i] = &corners[i];
            piece.FinalZ[i] = depth;
        }
        gpu.RenderPolygonRAM[gpu.RenderNumPolygons++] = &piece;
    }
};

void check_band_piece(const Polygon& piece, int left, int right, int texture_left, int texture_right) {
    CHECK(piece.XTop == left && piece.XBottom == right);
    for (unsigned i = 0; i < 4; ++i) {
        const Vertex& vertex = *piece.Vertices[i];
        const int x = i < 2 ? left : right;
        CHECK(vertex.FinalPosition[0] == x);
        CHECK(vertex.HiresPosition[0] == x * 16);
        CHECK(vertex.TexCoords[0] == (i < 2 ? texture_left : texture_right));
    }
}

// The letters stay in place, only the two flat columns stretch, and the next picture gets the original back.
void complete_band_extensions() {
    constexpr int width = 256;
    constexpr int extra = 43;
    constexpr int rows = 4;
    constexpr int first_row = 1;
    constexpr dev_ui::Card card{0, 40, width - 1, 40 + rows - 1};
    Screen screen(width + 2 * extra);
    GPU3D& gpu = screen.gpu;
    gpu.RenderNumPolygons = 0;
    MapQuad band(gpu, extra, card, 0);
    band.piece.TexParam = (1u << 26) | (5u << 20); // A3I5, 256 columns
    band.piece.VBottom = 2;
    band.piece.XTop = extra;
    band.piece.XBottom = extra + width;
    for (Vertex& vertex : band.corners) {
        vertex.HiresPosition[0] = vertex.FinalPosition[0] * 16;
        vertex.TexCoords[1] = static_cast<s16>((first_row + vertex.FinalPosition[1] - card.y0) * 16);
    }
    std::fill_n(test_texture.begin() + first_row * width, rows * width, 0xe0);
    ++test_texture_generation;
    CHECK(!dev_geometry::widen_complete_band(gpu, &band.piece, card, extra, false));
    ++band.corners[3].TexCoords[1];
    CHECK(!dev_geometry::widen_complete_band(gpu, &band.piece, card, extra, true));
    --band.corners[3].TexCoords[1];
    CHECK(gpu.RenderNumPolygons == 1 && !dev_geometry::band_undo.piece);

    CHECK(dev_geometry::widen_complete_band(gpu, &band.piece, card, extra, true));
    CHECK(gpu.RenderNumPolygons == 4 && dev_geometry::added_piece_count == 3);
    constexpr int split = 191; // lower middle column of the flat run from 128 through 255
    constexpr int middle = split * 16 + 8;
    check_band_piece(band.piece, extra, extra + split, 0, split * 16);
    check_band_piece(*gpu.RenderPolygonRAM[1], 0, extra, 8, 8);
    check_band_piece(*gpu.RenderPolygonRAM[2], extra + split, 2 * extra + split, middle, middle);
    check_band_piece(*gpu.RenderPolygonRAM[3], 2 * extra + split, 2 * extra + width, split * 16, width * 16);

    dev_geometry::band_undo.restore();
    gpu.RenderNumPolygons = dev_geometry::first_added_piece;
    dev_geometry::added_piece_count = 0;
    check_band_piece(band.piece, extra, extra + width, 0, width * 16);
    test_texture[first_row * width] = 0; // the changed texture no longer reaches the left edge
    ++test_texture_generation;
    CHECK(!dev_geometry::widen_complete_band(gpu, &band.piece, card, extra, true));
}

// A late description box keeps its text still. Markers move with the map even below the box's top edge.
void overworld_description_last() {
    constexpr int extra = 43;
    constexpr unsigned map_texture = (3u << 26) | (6u << 20); // 16 colours, 512 columns
    constexpr unsigned frame_texture = 1u << 26;
    constexpr unsigned frame_palette = 7;
    Screen screen(256 + 2 * extra);
    GPU3D& gpu = screen.gpu;
    gpu.RenderNumPolygons = 0;
    MapQuad map(gpu, extra, {0, 0, 255, 191}, dev_ui::map_picture_depth);
    map.piece.TexParam = map_texture;
    MapQuad marker(gpu, extra, {117, 150, 147, 180}, dev_ui::marker_depth_min);
    marker.piece.TexParam = frame_texture;
    marker.piece.TexPalette = frame_palette + 1;
    MapQuad name(gpu, extra, {33, 141, 48, 156}, 0);
    MapQuad text(gpu, extra, {38, 142, 53, 157}, 0);
    MapQuad frame(gpu, extra, {0, 0, 7, 191}, dev_ui::marker_depth_min);
    frame.piece.TexParam = frame_texture;
    frame.piece.TexPalette = frame_palette;
    MapQuad description(gpu, extra, {0, 142, 255, 191}, 562688);

    dev_geometry::OverworldScene scene;
    dev_geometry::find_overworld(gpu, scene, extra, frame_texture, frame_palette, nullptr);
    CHECK(scene.map == &map.piece && scene.shift == -extra);
    CHECK(scene.ui_bottom == 142 && scene.piece_count == 3);
    CHECK(scene.pieces[0] == &map.piece);
    CHECK(scene.pieces[1] == &marker.piece);
    CHECK(scene.pieces[2] == &name.piece);

    // Without the box, the same letter goes with the map. A different palette releases the frame too.
    description.piece.Degenerate = true;
    dev_geometry::find_overworld(gpu, scene, extra, frame_texture, frame_palette + 2, nullptr);
    CHECK(scene.ui_bottom == 192 && scene.piece_count == 5);
    CHECK(scene.pieces[3] == &text.piece);
    CHECK(scene.pieces[4] == &frame.piece);
}

// A spell's glow stands in the scene and is drawn in quarters. Its left half comes near enough to pass for a display
// and moved to the edge without the right half. Only the portrait is a display here.
void glow_is_no_display() {
    constexpr int extra = 43;
    constexpr int left_end = 2862592; // depths along the glow; the displays end at 3,000,000
    constexpr int middle = 3669504;
    constexpr int right_end = 4761088;
    Screen screen(256 + 2 * extra);
    GPU3D& gpu = screen.gpu;
    gpu.RenderNumPolygons = 0;
    MapQuad left_half(gpu, extra, {-43, 39, 79, 191}, left_end);
    MapQuad right_half(gpu, extra, {80, 39, 245, 191}, right_end);
    left_half.piece.FinalZ[2] = left_half.piece.FinalZ[3] = middle;
    right_half.piece.FinalZ[0] = right_half.piece.FinalZ[1] = middle;
    MapQuad portrait(gpu, extra, {0, 0, 63, 30}, 500000);

    dev_geometry::DisplayCards displays;
    dev_geometry::read_displays(gpu, extra, displays);
    CHECK(displays.count == 1 && &displays.piece_of(gpu, 0) == &portrait.piece);
}

// Widen only the middle of the Save header, even when neighbouring pieces share a corner.
void check_save_header(int extra) {
    constexpr int wide_left = 4;
    constexpr int end_width = 8;
    const int wide_right = 256 + 2 * extra - wide_left;
    Screen screen(static_cast<unsigned>(256 + 2 * extra));
    GPU3D& gpu = screen.gpu;
    gpu.RenderNumPolygons = 0;
    MapQuad left(gpu, extra, {4, 5, 11, 24}, 1);
    MapQuad middle(gpu, extra, {12, 5, 244, 24}, 2);
    MapQuad right(gpu, extra, {245, 5, 252, 24}, 3);
    MapQuad letter(gpu, extra, {4, 5, 19, 20}, 4);
    constexpr unsigned bar_texture = 1u << 26;
    constexpr unsigned letter_texture = (2u << 26) | (1u << 20);
    left.piece.TexParam = bar_texture;
    middle.piece.TexParam = bar_texture;
    right.piece.TexParam = bar_texture;
    letter.piece.TexParam = letter_texture;
    middle.piece.Vertices[0] = &left.corners[3];
    middle.piece.VBottom = 2;
    constexpr int fraction = 5;
    left.corners[3].HiresPosition[0] = (12 + extra) * 16 + fraction;

    // A crowded row must be rejected before moving any corner.
    const unsigned before = dev_geometry::save_header_frames;
    const unsigned original_count = gpu.RenderNumPolygons;
    constexpr unsigned bar_pieces = 3;
    constexpr unsigned too_many = 33;
    for (unsigned i = bar_pieces; i < too_many; ++i) {
        gpu.RenderPolygonRAM[gpu.RenderNumPolygons++] = &middle.piece;
    }
    dev_geometry::lay_out_save_header(gpu, extra);
    CHECK(dev_geometry::save_header_frames == before);
    CHECK(left.corners[0].FinalPosition[0] == wide_left + extra);

    gpu.RenderNumPolygons = original_count;
    dev_geometry::lay_out_save_header(gpu, extra);
    CHECK(dev_geometry::save_header_frames == before + 1);
    CHECK(left.piece.XTop == wide_left);
    CHECK(middle.piece.XTop == wide_left + end_width);
    CHECK(middle.piece.XBottom == wide_right - end_width);
    CHECK(right.corners[3].FinalPosition[0] == wide_right);
    CHECK(left.corners[3].HiresPosition[0] == (wide_left + end_width) * 16 + fraction);
    CHECK(letter.corners[0].FinalPosition[0] == wide_left + extra);
}

// Only full-width light bands and matching pattern tiles belong to the floor.
void read_floor_layers() {
    constexpr int width = 342;
    Screen screen(width);
    auto& views = screen.nds->GPU;
    Polygon band{};
    Vertex corners[4]{};
    band.NumVertices = 4;
    for (unsigned i = 0; i < 4; ++i) {
        const bool right = i >= 2;
        const bool bottom = i == 1 || i == 2;
        corners[i].FinalPosition[0] = right ? width : 0;
        corners[i].FinalPosition[1] = bottom ? 96 : 12;
        corners[i].FinalColor[1] = bottom ? 77 : 99;
        // Reversed coordinates must keep their direction.
        corners[i].TexCoords[0] = right ? -12 : 44;
        corners[i].TexCoords[1] = bottom ? 31 : 52;
        band.Vertices[i] = &corners[i];
        band.FinalZ[i] = scene_room::backdrop_depth;
    }

    // A5I3, 128 by 128, starting eight bytes before texture memory wraps.
    Polygon tile = band;
    tile.TexParam = (6u << 26) | (4u << 23) | (4u << 20) | 0xffffu;
    tile.TexPalette = 1;
    tile.Attr = 19u << 16;
    views.VRAMFlat_Texture[0x7fff8] = 29;
    views.VRAMFlat_Texture[0] = 43;
    views.VRAMFlat_TexPal[16] = 0x34;
    views.VRAMFlat_TexPal[17] = 0x12;
    Polygon mismatch = tile;
    ++mismatch.TexPalette;
    screen.gpu.RenderPolygonRAM[0] = &band;
    screen.gpu.RenderPolygonRAM[1] = &tile;
    screen.gpu.RenderPolygonRAM[2] = &mismatch;
    screen.gpu.RenderNumPolygons = 3;
    dev_geometry::read_roster_floor(screen.gpu, views);
    const auto& floor = dev_geometry::floor_pieces;
    CHECK(floor.frame == width && floor.bands == 1 && floor.tiles == 1 && floor.strange == 1);
    CHECK(floor.band[0].y0 == 12 && floor.band[0].y1 == 96);
    CHECK(floor.band[0].c0[1] == 99 && floor.band[0].c1[1] == 77);
    CHECK(floor.tile[0].s0 == 44 && floor.tile[0].s1 == -12);
    CHECK(floor.tile[0].t0 == 52 && floor.tile[0].t1 == 31);
    CHECK(floor.alpha == 19 && floor.texel[0] == 29 && floor.texel[8] == 43 && floor.colour[0] == 0x1234);

    // A nearer polygon is ignored. Uneven shading makes both remaining rectangles unrecognisable.
    band.FinalZ[3] -= 1;
    ++corners[3].FinalColor[1];
    dev_geometry::read_roster_floor(screen.gpu, views);
    CHECK(!floor.any() && floor.frame == 0 && floor.alpha == 0 && floor.strange == 2);
    screen.gpu.AbortFrame = true;
    dev_geometry::read_roster_floor(screen.gpu, views);
    CHECK(!floor.any() && floor.strange == 0);
}

// A spell's whole-screen layer (runtime/dev_wide_effect.hpp), as the engine now places it: DS columns
// 0..256. Its two strips meet it exactly and go on at its own slope.
void spell_layer() {
    for (const int span : {2048, 1792, 1433}) {
        Screen s(342);
        Polygon layer{};
        Vertex corner[4]{};
        for (unsigned i = 0; i < 4; ++i) {
            const bool right = i >= 2, bottom = i == 1 || i == 2;
            corner[i].FinalPosition[0] = 43 + (right ? 256 : 0); corner[i].FinalPosition[1] = bottom ? 192 : 0;
            corner[i].HiresPosition[0] = corner[i].FinalPosition[0] * 16;
            corner[i].TexCoords[0] = s16(right ? 100 + span : 100); corner[i].TexCoords[1] = s16(bottom ? 1500 : 0);
            layer.Vertices[i] = &corner[i]; layer.FinalZ[i] = 16645632; layer.FinalW[i] = 4096;
        }
        layer.NumVertices = 4; layer.VTop = 0; layer.VBottom = 1; layer.Translucent = true;
        layer.TexParam = 1u << 26; layer.Attr = 0xc0;
        s.gpu.RenderPolygonRAM[0] = &layer; s.gpu.RenderNumPolygons = 1;
        dev_wide_effect::SpellWings wings;
        wings.install(s.gpu, true);
        CHECK(s.gpu.RenderNumPolygons == 3 && s.gpu.RenderPolygonRAM[0] == &layer);
        const Polygon& left = *s.gpu.RenderPolygonRAM[1]; const Polygon& right = *s.gpu.RenderPolygonRAM[2];
        CHECK(left.Vertices[0]->FinalPosition[0] == 0 && left.Vertices[3]->FinalPosition[0] == 43);
        CHECK(right.Vertices[0]->FinalPosition[0] == 299 && right.Vertices[3]->FinalPosition[0] == 342);
        CHECK(left.Vertices[3]->TexCoords[0] == 100 && right.Vertices[0]->TexCoords[0] == 100 + span);
        const int side = right.Vertices[3]->TexCoords[0] - (100 + span);
        CHECK(std::abs(side * 256 - span * 43) <= 128 && 100 - left.Vertices[0]->TexCoords[0] == side);
        wings.restore(s.gpu);
        CHECK(s.gpu.RenderNumPolygons == 1);
    }
}

// Widening keeps the original texels. An endpoint outside signed 16-bit range leaves the whole quad untouched.
void check_backdrop(int left, int right, int expected_left, int expected_right, bool widened) {
    constexpr int ds_width = 256;
    constexpr int wide_width = 342;
    constexpr int margin = (wide_width - ds_width) / 2;
    constexpr unsigned textured = 1u << 26;
    constexpr unsigned repeat_s = 1u << 16;
    constexpr unsigned polygon_id = 5;
    Screen screen(wide_width);
    Polygon layer{};
    Vertex corners[4]{};
    layer.NumVertices = 4;
    layer.TexParam = textured;
    layer.Attr = polygon_id << 24;
    layer.XTop = margin;
    layer.XBottom = margin + ds_width;
    layer.VBottom = 2;
    for (int i = 0; i < 4; ++i) {
        Vertex& vertex = corners[i];
        vertex.FinalPosition[0] = i < 2 ? margin : margin + ds_width;
        vertex.FinalPosition[1] = i == 1 || i == 2 ? 192 : 0;
        vertex.HiresPosition[0] = vertex.FinalPosition[0] * 16;
        vertex.TexCoords[0] = static_cast<s16>(i < 2 ? left : right);
        layer.Vertices[i] = &vertex;
        layer.FinalZ[i] = dev_geometry::backdrop_depth;
    }
    screen.gpu.RenderPolygonRAM[0] = &layer;
    screen.gpu.RenderNumPolygons = 1;
    const auto accepted = dev_geometry::backdrop_widened;
    const auto refused = dev_geometry::backdrop_refused;
    const int old_mode = dev_geometry::backdrop_mode;
    dev_geometry::backdrop_mode = 1;
    dev_geometry::widen_backdrop(screen.gpu, dev_wide_effect::SpellWings{});
    dev_geometry::backdrop_mode = old_mode;

    CHECK(dev_geometry::backdrop_widened == accepted + widened);
    CHECK(dev_geometry::backdrop_refused == refused + !widened);
    CHECK(dev_geometry::backdrop_ids[0] == (widened ? 1ull << polygon_id : 0));
    CHECK(dev_geometry::backdrop_ids[1] == 0);
    CHECK(layer.TexParam == (widened ? textured | repeat_s : textured));
    CHECK(layer.XTop == (widened ? 0 : margin));
    CHECK(layer.XBottom == (widened ? wide_width : margin + ds_width));
    for (int i = 0; i < 4; ++i) {
        const int x = i < 2 ? layer.XTop : layer.XBottom;
        CHECK(corners[i].FinalPosition[0] == x);
        CHECK(corners[i].HiresPosition[0] == x * 16);
        CHECK(corners[i].TexCoords[0] == (i < 2 ? expected_left : expected_right));
    }
}

// A bar ending at DS column 253 reaches the widened map frame. At column 252 it stays put.
void check_map_bar_edges() {
    constexpr int extra = (342 - 256) / 2; // columns on each side of the DS picture
    constexpr int last_column = 255;
    constexpr dev_ui::Card touching{3, 8, 253, 23};
    constexpr dev_ui::Card inset{4, 8, 252, 23};
    constexpr unsigned no_group = 0;

    const auto frame = dev_geometry::find_bar_ends(touching, no_group, extra, true);
    CHECK(touching.x0 + frame.left == -extra);
    CHECK(touching.x1 + frame.right == last_column + extra);
    const auto inside = dev_geometry::find_bar_ends(inset, no_group, extra, true);
    CHECK(inside.left == 0 && inside.right == 0);
    const auto plain = dev_geometry::find_bar_ends(touching, no_group, extra, false);
    CHECK(plain.left == 0 && plain.right == 0);

    // The right end can follow its own group. Only the left end then reaches the frame.
    const auto following = dev_geometry::find_bar_ends(touching, dev_ui::follows_right, extra, true);
    CHECK(following.left == frame.left && following.right == extra);
}

void backdrop_texture_endpoints() {
    // Several pairs preserve the samples in all 256 columns. The search tries the smallest left coordinate first.
    check_backdrop(100, 2140, -247, 2487, true);
    check_backdrop(2140, 100, 2478, -238, true);
    // Extending by 43 pixels at 16 units per pixel takes the right endpoint to 33440.
    check_backdrop(28656, 32752, 28656, 32752, false);
}

// ---- the background of a battle beside the DS picture (runtime/dev_wide_background.hpp) ----

constexpr int wide_side = 43;
constexpr int wide_width = 256 + 2 * wide_side;

struct ListPiece {
    Polygon piece{};
    std::vector<Vertex> corners;

    ListPiece(GPU3D& gpu, const std::vector<std::array<int, 2>>& places, int depth) : corners(places.size()) {
        piece.NumVertices = static_cast<u32>(places.size());
        piece.Attr = 0x001f00c0;
        piece.FacingView = true;
        for (unsigned i = 0; i < places.size(); ++i) {
            for (int axis = 0; axis < 2; ++axis) {
                corners[i].FinalPosition[axis] = places[i][static_cast<size_t>(axis)];
                corners[i].HiresPosition[axis] = corners[i].FinalPosition[axis] * 16;
            }
            piece.Vertices[i] = &corners[i];
            piece.FinalZ[i] = depth;
            piece.FinalW[i] = 4096;
            const auto below = [](const Vertex& a, const Vertex& b) {
                return a.FinalPosition[1] > b.FinalPosition[1] ||
                       (a.FinalPosition[1] == b.FinalPosition[1] && a.FinalPosition[0] > b.FinalPosition[0]);
            };
            if (corners[i].FinalPosition[1] < corners[piece.VTop].FinalPosition[1]) {
                piece.VTop = i;
            }
            if (below(corners[i], corners[piece.VBottom])) {
                piece.VBottom = i;
            }
        }
        piece.YTop = corners[piece.VTop].FinalPosition[1];
        piece.XTop = corners[piece.VTop].FinalPosition[0];
        piece.YBottom = corners[piece.VBottom].FinalPosition[1];
        piece.XBottom = corners[piece.VBottom].FinalPosition[0];
        gpu.RenderPolygonRAM[gpu.RenderNumPolygons++] = &piece;
    }

    void colour_like(const battle_sky::Sky& sky) {
        for (Vertex& corner : corners) {
            const auto colour = sky.colour_at(corner.FinalPosition[1]);
            std::copy(colour.begin(), colour.end(), corner.FinalColor);
        }
    }
};

std::vector<u32> picture_of(Screen& screen) {
    screen.gpu.RenderFrameIdentical = false;
    screen.gpu.VCount215(screen.nds->GPU);
    std::vector<u32> pixels;
    for (int y = 0; y < 192; ++y) {
        const u32* row = screen.gpu.GetLine(y);
        pixels.insert(pixels.end(), row, row + wide_width);
    }
    return pixels;
}

constexpr auto nobody_continues = [](const Polygon&, int) { return false; };

// The map covers the sky's lower left on the DS, so the game sends only the lower right. The left strip was black.
void sky_fills_both_strips() {
    const SkyMemory memory;
    Screen screen(wide_width);
    screen.gpu.RenderNumPolygons = 0;
    ListPiece upper(screen.gpu, {{0, 0}, {0, 72}, {wide_width, 72}, {wide_width, 0}}, wide_background::sky_depth);
    ListPiece lower_right(screen.gpu, {{217, 72}, {217, 192}, {wide_width, 192}, {wide_width, 72}},
                          wide_background::sky_depth);
    upper.colour_like(memory.sky());
    lower_right.colour_like(memory.sky());

    const auto before = picture_of(screen);
    wide_background::Strips strips;
    strips.install(screen.gpu, memory.bytes.data(), true, nobody_continues);
    CHECK(strips.sky_pictures == 1 && screen.gpu.RenderNumPolygons == 3 && strips.guest_count(3) == 2);
    const auto after = picture_of(screen);
    for (int y = 0; y < 192; ++y) {
        const size_t row = static_cast<size_t>(y) * wide_width;
        for (int x = 0; x < wide_width; ++x) {
            const u32 pixel = after[row + static_cast<size_t>(x)];
            if (x >= wide_side && x < wide_width - wide_side) {
                CHECK(pixel == before[row + static_cast<size_t>(x)]);
            } else {
                CHECK((pixel & 0xffffff) == (before[row + wide_width - 1] & 0xffffff));
            }
        }
        CHECK(y < 72 || (before[row] & 0xffffff) == 0); // the fault itself
    }

    // The same list once more, while the game already prepares a darker one: the sky stays as it was.
    strips.restore(screen.gpu);
    SkyMemory later;
    later.write(SkyMemory::background + battle_sky::sky_light, 0x0f1f1f1f, 4);
    strips.install(screen.gpu, later.bytes.data(), false, nobody_continues);
    CHECK(picture_of(screen) == after);

    // A flash: the memory holds the next picture's colours already when this one's list comes.
    strips.restore(screen.gpu);
    strips.install(screen.gpu, later.bytes.data(), true, nobody_continues);
    CHECK(picture_of(screen) == after && strips.other_pictures == 0);

    strips.restore(screen.gpu);
    CHECK(screen.gpu.RenderNumPolygons == 2 && screen.gpu.RenderPolygonRAM[0] == &upper.piece &&
          screen.gpu.RenderPolygonRAM[1] == &lower_right.piece);
}

// No piece of the sky at all: a summon begins like that and shows none, or the map covers the whole DS picture.
void sky_without_pieces_needs_the_map_before_it() {
    using namespace battle_sky;
    constexpr uint32_t list = 0x02220000;
    SkyMemory memory;
    Screen screen(wide_width);
    screen.gpu.RenderNumPolygons = 0;
    ListPiece ground(screen.gpu, {{43, 0}, {43, 192}, {299, 192}, {299, 0}}, 14000000);
    wide_background::Strips strips;
    strips.install(screen.gpu, memory.bytes.data(), true, nobody_continues);
    CHECK(screen.gpu.RenderNumPolygons == 1);

    memory.write(SkyMemory::view + view_flags, uses_covered_places, 4);
    memory.write(SkyMemory::view + covered_places_pointer, list, 4);
    memory.write(list + covered_count, 1, 1);
    memory.write(list + first_covered + 4, 256, 2);
    memory.write(list + first_covered + 6, 512, 2);
    strips.install(screen.gpu, memory.bytes.data(), true, nobody_continues);
    CHECK(strips.sky_pictures == 1 && screen.gpu.RenderNumPolygons == 5); // two bands at each side
}

// The clan's room: the game's own pieces fill both strips, and dev_roster_floor.hpp reads them from the list.
void full_sky_gets_no_piece() {
    const SkyMemory memory;
    Screen screen(wide_width);
    screen.gpu.RenderNumPolygons = 0;
    ListPiece upper(screen.gpu, {{0, 0}, {0, 72}, {wide_width, 72}, {wide_width, 0}}, wide_background::sky_depth);
    ListPiece lower(screen.gpu, {{0, 72}, {0, 192}, {wide_width, 192}, {wide_width, 72}}, wide_background::sky_depth);
    upper.colour_like(memory.sky());
    lower.colour_like(memory.sky());
    wide_background::Strips strips;
    strips.install(screen.gpu, memory.bytes.data(), true, nobody_continues);
    CHECK(strips.sky_pictures == 0 && screen.gpu.RenderNumPolygons == 2);
}

// The wall of a cave before the sky: tiles of 128 pixels, with the sky's hole at the lower left.
struct CaveWall {
    static constexpr int hole_top = 104, hole_bottom = 136;
    std::vector<std::unique_ptr<ListPiece>> pieces;

    static std::array<int, 2> texel(int x, int y) { return {16 * (x - 43), 16 * (y - 96)}; }

    void add(GPU3D& gpu, int left, int top, int right, int bottom) {
        pieces.push_back(std::make_unique<ListPiece>(
            gpu, std::vector<std::array<int, 2>>{{left, top}, {left, bottom}, {right, bottom}, {right, top}},
            16774656));
        ListPiece& tile = *pieces.back();
        tile.piece.Translucent = true;
        tile.piece.Attr = 0x171400c0;
        tile.piece.TexParam = (6u << 26) | (4u << 23) | (4u << 20) | 0xa800u;
        const int first_row = texel(0, top)[1] < 0 ? -2048 : 0; // each tile counts from its own upper left corner
        const int first_column = left >= 171 ? 2048 : 0;
        for (Vertex& corner : tile.corners) {
            const auto place = texel(corner.FinalPosition[0], corner.FinalPosition[1]);
            corner.TexCoords[0] = static_cast<s16>(place[0] - first_column);
            corner.TexCoords[1] = static_cast<s16>(place[1] - first_row);
        }
    }
};

void tiles_fill_the_same_holes() {
    const SkyMemory memory;
    Screen screen(wide_width);
    screen.gpu.RenderNumPolygons = 0;
    ListPiece upper(screen.gpu, {{0, 0}, {0, 104}, {wide_width, 104}, {wide_width, 0}}, wide_background::sky_depth);
    ListPiece right(screen.gpu, {{267, 104}, {267, 136}, {wide_width, 136}, {wide_width, 104}},
                    wide_background::sky_depth);
    ListPiece lower(screen.gpu, {{0, 136}, {0, 192}, {wide_width, 192}, {wide_width, 136}},
                    wide_background::sky_depth);
    for (ListPiece* piece : {&upper, &right, &lower}) {
        piece->colour_like(memory.sky());
    }
    CaveWall wall;
    wall.add(screen.gpu, 0, 0, 171, 96);
    wall.add(screen.gpu, 0, 96, 171, CaveWall::hole_top);
    wall.add(screen.gpu, 0, CaveWall::hole_bottom, 171, 192);
    wall.add(screen.gpu, 171, 0, wide_width, 96);
    wall.add(screen.gpu, 171, 96, wide_width, CaveWall::hole_top);
    wall.add(screen.gpu, 267, CaveWall::hole_top, wide_width, CaveWall::hole_bottom);
    wall.add(screen.gpu, 171, CaveWall::hole_bottom, wide_width, 192);
    wide_background::Strips strips;
    strips.install(screen.gpu, memory.bytes.data(), true, nobody_continues);
    CHECK(screen.gpu.RenderNumPolygons == 12); // one piece of the sky and one of the wall

    const Polygon& added = *screen.gpu.RenderPolygonRAM[11];
    CHECK(added.Attr == 0x171400c0 && added.FinalZ[0] == 16774656);
    CHECK((added.TexParam & (3u << 16)) == 3u << 16);
    CHECK(added.YTop == CaveWall::hole_top && added.YBottom == CaveWall::hole_bottom);
    for (unsigned i = 0; i < 4; ++i) {
        const Vertex& corner = *added.Vertices[i];
        const int x = corner.FinalPosition[0], y = corner.FinalPosition[1];
        CHECK(x == 0 || x == wide_side);
        CHECK(corner.TexCoords[0] == CaveWall::texel(x, y)[0] && corner.TexCoords[1] == CaveWall::texel(x, y)[1]);
    }

    // Without its other tiles at that side it could be a single cloud that ends there.
    strips.restore(screen.gpu);
    screen.gpu.RenderPolygonRAM[5] = screen.gpu.RenderPolygonRAM[4];
    strips.install(screen.gpu, memory.bytes.data(), true, nobody_continues);
    CHECK(screen.gpu.RenderNumPolygons == 11);
}

// Another background, or memory that has gone on to the next picture: nothing is added.
void strange_sky_is_left_alone() {
    const SkyMemory memory;
    Screen screen(wide_width);
    screen.gpu.RenderNumPolygons = 0;
    ListPiece upper(screen.gpu, {{0, 0}, {0, 72}, {wide_width, 72}, {wide_width, 0}}, wide_background::sky_depth);
    upper.colour_like(memory.sky());
    upper.corners[1].FinalColor[2] -= 64;
    wide_background::Strips strips;
    strips.install(screen.gpu, memory.bytes.data(), true, nobody_continues);
    CHECK(strips.other_pictures == 1 && screen.gpu.RenderNumPolygons == 1);

    screen.gpu.RenderNumPolygons = 0;
    ListPiece ground(screen.gpu, {{43, 0}, {43, 192}, {299, 192}, {299, 0}}, 14000000);
    SkyMemory no_map;
    no_map.write(battle_sky::map_view_pointer, 0, 4);
    strips.install(screen.gpu, no_map.bytes.data(), true, nobody_continues);
    CHECK(screen.gpu.RenderNumPolygons == 1);
}

// The clouds of a battle: a turned square, cut at the edges of the wide picture. Its slanted sides showed there.
void clouds_reach_the_edges() {
    const SkyMemory memory;
    Screen screen(wide_width);
    screen.gpu.RenderNumPolygons = 0;
    ListPiece ground(screen.gpu, {{100, 100}, {100, 192}, {200, 192}, {200, 100}}, 14000000);
    ListPiece clouds(screen.gpu, {{0, 75}, {42, 192}, {342, 192}, {342, 117}, {299, 0}, {0, 0}}, 16711168);
    clouds.piece.Translucent = true;
    clouds.piece.Attr = 0x361000c0;
    clouds.piece.TexParam = (6u << 26) | (4u << 23) | (4u << 20) | (3u << 16); // A5I3, 128 by 128, repeats
    for (Vertex& corner : clouds.corners) {
        const int x = corner.FinalPosition[0], y = corner.FinalPosition[1];
        corner.TexCoords[0] = static_cast<s16>(12 * x - 4 * y);
        corner.TexCoords[1] = static_cast<s16>(4 * x + 12 * y);
    }
    wide_background::Strips strips;
    strips.install(screen.gpu, memory.bytes.data(), true, [](const Polygon&, int) { return true; });
    CHECK(strips.cloud_pictures == 0);
    strips.restore(screen.gpu);
    strips.install(screen.gpu, memory.bytes.data(), true, nobody_continues);
    CHECK(strips.cloud_pictures == 1);

    // After the ground's piece come the clouds, then what continues them.
    unsigned place = 0;
    while (screen.gpu.RenderPolygonRAM[place] != &clouds.piece) {
        ++place;
    }
    CHECK(place == 1 && screen.gpu.RenderNumPolygons == place + 3);
    for (unsigned i = place + 1; i < screen.gpu.RenderNumPolygons; ++i) {
        const Polygon& piece = *screen.gpu.RenderPolygonRAM[i];
        CHECK(piece.Attr == clouds.piece.Attr && piece.Translucent);
        for (unsigned corner = 0; corner < 4; ++corner) {
            const Vertex& vertex = *piece.Vertices[corner];
            const int x = vertex.FinalPosition[0], y = vertex.FinalPosition[1];
            CHECK(x <= wide_side || x >= wide_width - wide_side);
            CHECK(std::abs(vertex.TexCoords[0] - (12 * x - 4 * y)) <= 1);
            CHECK(std::abs(vertex.TexCoords[1] - (4 * x + 12 * y)) <= 1);
        }
    }
}

// While a box is open the game cuts the clouds in front of the map into upright pieces around it.
void cut_clouds_reach_the_edges() {
    const SkyMemory memory;
    Screen screen(wide_width);
    screen.gpu.RenderNumPolygons = 0;
    std::vector<std::unique_ptr<ListPiece>> clouds;
    const auto add_piece = [&](int left, int top, int right, int bottom, int first_texel) {
        clouds.push_back(std::make_unique<ListPiece>(
            screen.gpu, std::vector<std::array<int, 2>>{{left, top}, {left, bottom}, {right, bottom}, {right, top}},
            wide_background::mist_depth));
        ListPiece& cloud = *clouds.back();
        cloud.piece.Translucent = true;
        cloud.piece.Attr = 0x001000c0 | static_cast<u32>(clouds.size()) << 24;
        cloud.piece.TexParam = (6u << 26) | (4u << 23) | (4u << 20) | (3u << 16);
        for (Vertex& corner : cloud.corners) {
            const int x = corner.FinalPosition[0], y = corner.FinalPosition[1];
            corner.TexCoords[0] = static_cast<s16>(first_texel + 16 * x - 4 * y);
            corner.TexCoords[1] = static_cast<s16>(4 * x + 16 * y);
        }
    };
    const auto add_layer = [&](int first_texel) { // a box at 40..221 x 99..188
        add_piece(17, 99, 40, 188, first_texel);
        add_piece(221, 99, 324, 188, first_texel);
        add_piece(17, 188, 324, 192, first_texel);
        add_piece(17, 0, 324, 99, first_texel);
    };
    add_layer(0);
    add_layer(500);
    wide_background::Strips strips;
    strips.install(screen.gpu, memory.bytes.data(), true, nobody_continues);
    CHECK(strips.cloud_pictures == 1);

    int covered[2][2]{}; // rows of each layer that reach the picture's left and right edge now
    for (unsigned i = 0; i < screen.gpu.RenderNumPolygons; ++i) {
        const Polygon& piece = *screen.gpu.RenderPolygonRAM[i];
        if (!piece.Translucent) {
            continue;
        }
        const unsigned number = (piece.Attr >> 24) & 63u;
        const int layer = number > 4 ? 1 : 0;
        const int first_texel = layer ? 500 : 0;
        int left = wide_width, right = 0;
        for (unsigned corner = 0; corner < 4; ++corner) {
            const Vertex& vertex = *piece.Vertices[corner];
            const int x = vertex.FinalPosition[0], y = vertex.FinalPosition[1];
            CHECK(vertex.TexCoords[0] == first_texel + 16 * x - 4 * y && vertex.TexCoords[1] == 4 * x + 16 * y);
            left = std::min(left, x);
            right = std::max(right, x);
        }
        const int rows = piece.YBottom - piece.YTop;
        if (left == 0) {
            CHECK(right == 17);
            covered[layer][0] += rows;
        }
        if (right == wide_width) {
            CHECK(left == 324);
            covered[layer][1] += rows;
        }
    }
    for (const auto& layer : covered) {
        CHECK(layer[0] == 192 && layer[1] == 192);
    }
}

// The attack preview over mist: the game cuts the mist around the places of its two panels on the DS. In 16:9 they
// stand further out, and the map showed there without mist. The panels themselves are left out here: what is seen
// where they stood has to be the same as with a layer that nobody has cut.
struct MistPicture {
    Screen screen{wide_width};
    std::vector<std::unique_ptr<ListPiece>> pieces;

    MistPicture() {
        constexpr u32 textures_and_blending = 1u << 0 | 1u << 3;
        screen.gpu.RenderDispCnt = textures_and_blending;
        screen.gpu.RenderNumPolygons = 0;
        GPU& memory = screen.nds->GPU;
        for (size_t texel = 0; texel < 128 * 128; ++texel) {
            memory.VRAMFlat_Texture[texel] = static_cast<u8>((texel * 37 + texel / 128 * 11) & 0xffu);
        }
        for (size_t byte = 0; byte < 16; ++byte) {
            memory.VRAMFlat_TexPal[byte] = static_cast<u8>(byte * 29 & 0x7fu);
        }
        add({0, 0, wide_width, 192}, wide_background::tile_depth - 1, 0); // the map
        pieces.back()->piece.TexParam = 0;
        pieces.back()->piece.Translucent = false;
    }

    void add(const wide_background::Box& box, int depth, int first_texel) {
        pieces.push_back(std::make_unique<ListPiece>(
            screen.gpu,
            std::vector<std::array<int, 2>>{
                {box.left, box.top}, {box.left, box.bottom}, {box.right, box.bottom}, {box.right, box.top}},
            depth));
        ListPiece& added = *pieces.back();
        added.piece.Translucent = true;
        added.piece.Attr = 0x001f00c0 | static_cast<u32>(pieces.size()) << 24;
        added.piece.TexParam = (6u << 26) | (4u << 23) | (4u << 20) | (3u << 16); // A5I3, 128 by 128, repeats
        for (Vertex& corner : added.corners) {
            const int x = corner.FinalPosition[0], y = corner.FinalPosition[1];
            corner.TexCoords[0] = static_cast<s16>(first_texel + 16 * x - 4 * y);
            corner.TexCoords[1] = static_cast<s16>(4 * x + 16 * y);
            std::fill_n(corner.FinalColor, 3, 511);
        }
    }

    void add_layer(const std::vector<wide_background::Box>& boxes, int depth, int first_texel) {
        for (const auto& box : boxes) {
            add(box, depth, first_texel);
        }
    }
};

// `whole`: the layer while no box is open.
void check_filled_layer(const wide_background::Box& whole, int depth, const std::vector<wide_background::Box>& cut) {
    const SkyMemory memory;
    std::vector<u32> pictures[2];
    for (const bool is_cut : {false, true}) {
        MistPicture mist;
        for (const int first_texel : {0, 500}) { // two layers, one behind the other
            mist.add_layer(is_cut ? cut : std::vector<wide_background::Box>{whole}, depth, first_texel);
        }
        const unsigned own_pieces = mist.screen.gpu.RenderNumPolygons;
        wide_background::Strips strips;
        strips.install(mist.screen.gpu, memory.bytes.data(), true, nobody_continues);
        pictures[is_cut] = picture_of(mist.screen);
        strips.restore(mist.screen.gpu);
        CHECK(mist.screen.gpu.RenderNumPolygons == own_pieces);
    }
    CHECK(pictures[0] == pictures[1]);
    for (const int column : {0, wide_side / 2, wide_width / 2, wide_width - 1}) { // the layer is seen everywhere
        std::vector<u32> pixels;
        for (size_t y = 0; y < 192; ++y) {
            pixels.push_back(pictures[0][y * wide_width + static_cast<size_t>(column)]);
        }
        CHECK(std::adjacent_find(pixels.begin(), pixels.end(), std::not_equal_to<>()) != pixels.end());
    }
}

void mist_is_whole_behind_boxes_that_move() {
    const wide_background::Box mist{17, 0, 324, 192};
    constexpr int depth = wide_background::mist_depth;
    // As recorded: the panels on their way in (picture 18583) and at rest (18590).
    check_filled_layer(mist, depth, {{114, 144, 224, 188}, {17, 188, 324, 192}, {17, 0, 324, 144}});
    check_filled_layer(mist, depth,
                       {{299, 144, 324, 188}, {151, 144, 187, 188}, {17, 188, 324, 192}, {17, 144, 40, 188},
                        {17, 0, 324, 144}});
    // Two boxes that overlap leave a hole with a step in it.
    check_filled_layer(mist, depth,
                       {{17, 0, 324, 40}, {17, 40, 80, 90}, {200, 40, 324, 60}, {260, 60, 324, 120},
                        {17, 90, 140, 120}, {17, 120, 324, 192}});
}

// Rain ends exactly at the edges of the DS picture. A speech box comes in from the right (recorded, picture 6769).
void rain_reaches_the_edges_behind_a_box() {
    constexpr int rain_depth = 2659840;
    check_filled_layer({43, 0, 299, 192}, rain_depth,
                       {{43, 24, 287, 76}, {43, 76, 299, 192}, {43, 0, 299, 24}});
}
#endif
}

int main() {
#ifndef IVALICE_PINNED_GEOMETRY
    check_save_header(8); // the shared corner lands on the old left edge
    check_save_header(43);
    overworld_description_last();
    glow_is_no_display();
    read_floor_layers();
    spell_layer();
    check_map_bar_edges();
    backdrop_texture_endpoints();
    complete_band_extensions();
    sky_fills_both_strips();
    sky_without_pieces_needs_the_map_before_it();
    full_sky_gets_no_piece();
    tiles_fill_the_same_holes();
    strange_sky_is_left_alone();
    clouds_reach_the_edges();
    cut_clouds_reach_the_edges();
    mist_is_whole_behind_boxes_that_move();
    rain_reaches_the_edges_behind_a_box();
#endif
    std::mt19937 random(20261221);
    unsigned long long hash = 14695981039346656037ull;
    for (int round = 0; round < 120; ++round) {
        const bool perspective = round % 3 == 1, whole = round % 3 == 0;
        const int reach = round % 2 ? 100 : 260; // inside the DS's columns, or far over both edges
        const Scene scene = make(random, perspective, reach, whole);
        Screen ds(256);
        draw(ds, scene);
        ds.gpu.VCount215(ds.nds->GPU);
        hash_list(hash, ds.gpu);
        for (int y = 0; y < 192; ++y) for (int x = 0; x < 256; ++x) mix(hash, ds.gpu.GetLine(y)[x]);
#ifndef IVALICE_PINNED_GEOMETRY
        for (const unsigned width : {342u, 384u, 684u}) { // 684: a scene over both DS screens
            const int side = int(width - 256) / 2;
            Screen wide(width);
            draw(wide, scene);
            wide.gpu.VCount215(wide.nds->GPU);
            if (whole || reach == 100) { // nothing passes the DS's edges: same list, same picture
                CHECK(ds.gpu.RenderNumPolygons == wide.gpu.RenderNumPolygons && ds.gpu.RenderNumPolygons > 20);
                for (unsigned i = 0; i < ds.gpu.RenderNumPolygons; ++i)
                    CHECK(same(*ds.gpu.RenderPolygonRAM[i], *wide.gpu.RenderPolygonRAM[i], side));
                for (int y = 0; y < 192; ++y)
                    CHECK(!std::memcmp(ds.gpu.GetLine(y), wide.gpu.GetLine(y) + side, 256 * sizeof(u32)));
            }
            unsigned at_left = 0, at_right = 0;
            for (unsigned i = 0; i < wide.gpu.RenderNumPolygons; ++i) {
                const Polygon& p = *wide.gpu.RenderPolygonRAM[i];
                for (unsigned j = 0; j < p.NumVertices; ++j) {
                    const int x = p.Vertices[j]->FinalPosition[0];
                    CHECK(x >= 0 && x <= int(width));
                    at_left += !x; at_right += x == int(width);
                }
            }
            if (!whole && reach * 256 / 100 > int(width)) CHECK(at_left > 20 && at_right > 20); // cut at the wide edges themselves
        }
#endif
    }
    std::printf("WIDE_GEOMETRY_PASS checks=%llu ds_hash=%016llx\n", checks, hash);
    return 0;
}
