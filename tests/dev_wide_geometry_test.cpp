// SPDX-License-Identifier: GPL-3.0-or-later
// The staged melonDS geometry engine and software renderer, driven with authored random polygons:
// what lies in the DS's 256 columns must come out the same in a wider picture, shifted by one side.
// Prints a hash of the 256-wide results; the same test built from the pinned GPU3D.cpp
// (-DIVALICE_PINNED_GEOMETRY, which skips the wide checks) must print the same one.
#include "NDS.h"
#include "GPU3D_Soft.h"
#include "Platform.h"
#ifndef IVALICE_PINNED_GEOMETRY
#include "dev_wide_effect.hpp"
#endif
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <random>
#include <vector>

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
#endif
}

int main() {
#ifndef IVALICE_PINNED_GEOMETRY
    spell_layer();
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
