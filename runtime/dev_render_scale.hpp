// SPDX-License-Identifier: GPL-3.0-or-later
// Project Ivalice: presentation-only internal render scale for the 3D layer (2026-12-01).
//
// Draws the frame's polygon list a second time at N times the DS resolution (N = 1..4) with the
// same melonDS software rasterizer the game's own picture uses. The pinned renderer file is not
// changed: its buffers hold at most 448x192 pixels, so the large picture is drawn in tiles. Each
// tile is the polygon list with every vertex moved to N times its position (from the vertex's
// 1/16-pixel HiresPosition, which melonDS keeps for its GPU renderers) minus the tile's corner.
// Tiles overlap by one pixel on every side so edge marking sees its real neighbours.
//
// Textures are still sampled per pixel with nearest texels (crisp pixel art); polygon edges get
// N times finer. Nothing here is read by the guest: the game's own 256-pixel picture, its
// instructions and its saves never depend on this.
//
// Derived from melonDS (GPU3D.cpp polygon bounds, GPU3D_Soft.cpp RenderPolygons loop), copyright
// 2016-2024 melonDS team, GPL-3.0-or-later; see docs/THIRD_PARTY_NOTICES.md.
#pragma once
#include "GPU3D_Soft.h"
#include "dev_picture_width.hpp"
#include "dev_render_workers.hpp"
#include "dev_sprite_texture.hpp"
#include "dev_top_edge.hpp"
#include <algorithm>
#include <atomic>
#include <climits>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace dev_render_scale {
namespace detail {
// melonDS SoftRenderer buffer geometry (GPU3D_Soft.h): border columns at both sides, 192 + 2 rows.
constexpr int ScanlineWidth = picture_width::scanline, FirstPixelOffset = ScanlineWidth + 1, Rows = 192;
constexpr int MaxWidth = picture_width::widest_one_screen; // the widest tile
// Explicit instantiation may name private members (the same technique as dev_geometry_renderer.hpp's
// DevRowsAccess); the renderer class is used as it is. Each tag declares a fixed-signature
// friend that the instantiation below defines, so the private types are never named here.
struct Ops {
    friend void setup_polygon(Ops, melonDS::SoftRenderer& s, int index, melonDS::Polygon* p, bool from_row0);
    friend void clear_buffers(Ops, melonDS::SoftRenderer& s, const melonDS::GPU& gpu);
    friend void render_rows(Ops, melonDS::SoftRenderer& s, const melonDS::GPU& gpu, int npolys, int rows);
    friend const melonDS::u32* color_buffer(Ops, melonDS::SoftRenderer& s);
};
template<typename Tag, auto Setup, auto Left, auto Right, auto List, auto Clear, auto Scan, auto Final, auto Color, auto Shadow>
struct OpsImpl {
    static_assert(sizeof(std::declval<melonDS::SoftRenderer&>().*Color) == sizeof(melonDS::u32) * ScanlineWidth * 194 * 2,
                  "melonDS SoftRenderer buffer layout changed");
    friend void setup_polygon(Tag, melonDS::SoftRenderer& s, int index, melonDS::Polygon* p, bool from_row0) {
        auto* rp = &(s.*List)[index];
        (s.*Setup)(rp, p);
        // A polygon that starts above the tile: melonDS steps each edge one row at a time from
        // YTop, so set its edges up directly at row 0 (Slope::Setup takes the row).
        if (from_row0) { (s.*Left)(rp, 0); (s.*Right)(rp, 0); }
    }
    friend void clear_buffers(Tag, melonDS::SoftRenderer& s, const melonDS::GPU& gpu) { (s.*Clear)(gpu); s.*Shadow = false; }
    // melonDS RenderPolygons, unthreaded, for polygons already set up.
    friend void render_rows(Tag, melonDS::SoftRenderer& s, const melonDS::GPU& gpu, int npolys, int rows) {
        (s.*Scan)(gpu, 0, npolys);
        for (int y = 1; y < rows; ++y) { (s.*Scan)(gpu, y, npolys); (s.*Final)(gpu.GPU3D, y - 1); }
        (s.*Final)(gpu.GPU3D, rows - 1);
    }
    friend const melonDS::u32* color_buffer(Tag, melonDS::SoftRenderer& s) { return s.*Color; }
};
template struct OpsImpl<Ops, &melonDS::SoftRenderer::SetupPolygon, &melonDS::SoftRenderer::SetupPolygonLeftEdge,
    &melonDS::SoftRenderer::SetupPolygonRightEdge, &melonDS::SoftRenderer::PolygonList, &melonDS::SoftRenderer::ClearBuffers,
    &melonDS::SoftRenderer::RenderScanline, &melonDS::SoftRenderer::ScanlineFinalPass, &melonDS::SoftRenderer::ColorBuffer,
    &melonDS::SoftRenderer::PrevIsShadowMask>;
}


// High-resolution sprite packs (IVALICE_DEV_SPRITE_PACK=<file>.ivsp; owner brief
// hires-sprite-packs-brief-20261201.md). A pack is built offline by tools/make_sprite_pack.py from the
// player's own ROM and hand-made art; nothing is resampled at run time. Each entry replaces one
// 8-bit-texel (A3I5) texture of a unit frame part, matched on its texel bytes AND its 32 palette colours
// (so a pack can apply to the own side only), with art at `art_scale` times its size.
// File: "IVSP", u32 version 1, u32 count, then per entry: u64 texel hash, u64 palette hash (0 = any),
// u16 width, u16 height (texels of the original texture), u16 art scale, u16 0, then
// (width*scale) x (height*scale) u16 texels in the DS direct-colour format (bit 15 = opaque, BGR555).
inline uint64_t fnv64(const uint8_t* p, size_t n, uint64_t h = 0xcbf29ce484222325ull) {
    for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 0x100000001b3ull; }
    return h;
}
struct SpritePack {
    struct Entry { uint64_t texels, palette; unsigned w, h, scale; std::vector<uint16_t> art; };
    std::vector<Entry> entries;
    std::unordered_map<uint64_t, std::vector<unsigned>> by_texels;
    std::string error;
    bool load(const char* path) {
        std::FILE* f = std::fopen(path, "rb");
        if (!f) { error = "cannot open"; return false; }
        auto rd = [&](void* d, size_t n) { return std::fread(d, 1, n, f) == n; };
        char magic[4]; uint32_t version = 0, count = 0;
        bool ok = rd(magic, 4) && !std::memcmp(magic, "IVSP", 4) && rd(&version, 4) && version == 1 && rd(&count, 4) && count < 65536;
        for (uint32_t i = 0; ok && i < count; ++i) {
            Entry e; uint16_t hdr[4];
            ok = rd(&e.texels, 8) && rd(&e.palette, 8) && rd(hdr, 8) && hdr[0] && hdr[0] <= 64 && hdr[1] && hdr[1] <= 64 && hdr[2] >= 1 && hdr[2] <= 4;
            if (!ok) break;
            e.w = hdr[0]; e.h = hdr[1]; e.scale = hdr[2];
            e.art.resize(static_cast<size_t>(e.w * e.scale) * (e.h * e.scale));
            ok = rd(e.art.data(), e.art.size() * 2);
            if (ok) { by_texels[e.texels].push_back(static_cast<unsigned>(entries.size())); entries.push_back(std::move(e)); }
        }
        std::fclose(f);
        if (!ok) { entries.clear(); by_texels.clear(); error = "not a version 1 sprite pack"; }
        return ok;
    }
};

// Why a frame could not be drawn at scale (it is then shown as the 1x picture, enlarged).
enum Refusal : unsigned { REFUSE_NONE, REFUSE_SCROLL, REFUSE_CLEAR_BITMAP, REFUSE_COUNT };
inline const char* refusal_name(unsigned r) {
    static const char* const names[] = {"none", "render_x_scroll", "clear_bitmap"};
    return r < REFUSE_COUNT ? names[r] : "?";
}

class Renderer {
public:
    ~Renderer() {
        {
            std::lock_guard<std::mutex> guard(work_mutex);
            stopping = true;
        }
        work_ready.notify_all();
        for (auto& helper : helpers)
            if (helper.thread.joinable()) helper.thread.join();
    }
    // Explicit tile sizes for the seam test override automatic sizing at every scale.
    void set_tile(int w, int h) {
        custom_tile = true;
        tile_w = std::clamp(w, 8, detail::MaxWidth - 2);
        tile_h = std::clamp(h, 8, detail::Rows - 2);
    }
    // Draws the polygon list that is in gpu.GPU3D now. width = the 1x render width (256 or the
    // widescreen width); the result is (width*scale) x (192*scale), melonDS colour format
    // (6-bit r | g<<8 | b<<16 | 5-bit alpha<<24). Returns nullptr when the frame is refused.
    const uint32_t* render(melonDS::GPU& gpu, unsigned width, unsigned scale, unsigned* refused) {
        using namespace detail;
        if (refused) *refused = REFUSE_NONE;
        auto& g3 = gpu.GPU3D;
        if (const Refusal why = refusal_of(g3); why != REFUSE_NONE) {
            if (refused) {
                *refused = why;
            }
            return nullptr;
        }
        if (!primary.soft) primary.soft = std::make_unique<melonDS::SoftRenderer>();
        const int n = static_cast<int>(scale);
        out_w = static_cast<int>(width) * n; out_h = Rows * n;
        frame.assign(static_cast<size_t>(out_w) * static_cast<size_t>(out_h), 0u);
        prepare(g3, n);
        is_stopped = false;
        if (!pack.entries.empty() && n > 1) apply_pack(gpu,scale); // never in the scale-1 self-test
        draw_with_helpers(gpu, n > 1 ? scaled_workers(scale, width) : 1);
        restore_texture(gpu);
        return frame.data();
    }
    // Copies the polygon list as it is now, with the map pieces at the upper edge in step. draw_taken() draws the copy
    // at the DS's own size, perhaps later and on another thread, when the list itself has changed again. False if the
    // frame is refused.
    bool take(const melonDS::GPU& gpu, unsigned width) {
        if (refusal_of(gpu.GPU3D) != REFUSE_NONE) {
            return false;
        }
        if (!primary.soft) {
            primary.soft = std::make_unique<melonDS::SoftRenderer>();
        }
        out_w = static_cast<int>(width);
        out_h = detail::Rows;
        prepare(gpu.GPU3D, 1);
        for (melonDS::Polygon& piece : primary.polys) {
            top_edge::put_in_step(piece);
        }
        return true;
    }
    // The same for the sharper picture, which leaves the map pieces as the game has them. Not for a sprite pack: its
    // art is lent to the texture memory, and the game's own drawing may be reading that.
    bool take_scaled(const melonDS::GPU& gpu, unsigned width, unsigned scale) {
        if (!pack.entries.empty() || refusal_of(gpu.GPU3D) != REFUSE_NONE) {
            return false;
        }
        if (!primary.soft) {
            primary.soft = std::make_unique<melonDS::SoftRenderer>();
        }
        out_w = static_cast<int>(width * scale);
        out_h = detail::Rows * static_cast<int>(scale);
        prepare(gpu.GPU3D, static_cast<int>(scale));
        return true;
    }
    // `workers` counts the calling thread too. The picture is the same with any number of them.
    const uint32_t* draw_taken(const melonDS::GPU& gpu, unsigned workers = 1) {
        frame.assign(static_cast<size_t>(out_w) * static_cast<size_t>(out_h), 0u);
        draw_with_helpers(gpu, workers);
        return frame.data();
    }
    // From another thread: nobody needs the picture that draw_taken() is drawing. It ends after the tiles it has begun.
    void stop() { is_stopped = true; }
    // Before draw_taken() is given to another thread.
    void allow_drawing() { is_stopped = false; }
    // Hands over the finished pixels, so that the next picture can be drawn while somebody still reads them.
    void swap_pixels(std::vector<uint32_t>& pixels) { std::swap(frame, pixels); }

    static unsigned scaled_workers(unsigned scale, unsigned width) {
#ifdef _WIN32
        constexpr bool windows = true;
#else
        constexpr bool windows = false;
#endif
        return drawing_workers(scale, width, processors(), windows, worker_setting());
    }
    // For the DS-sized field under a page of ours (dev_field_rows.hpp).
    static unsigned field_workers() { return dev_render_scale::field_workers(processors(), worker_setting()); }
    // How many rows at the top of the 1x picture can be out of step with the map (dev_top_edge.hpp). Usually 0.
    static int rows_out_of_step(const melonDS::GPU& gpu, unsigned width) {
        const auto& g3 = gpu.GPU3D;
        if (refusal_of(g3) != REFUSE_NONE || static_cast<int>(width) > detail::MaxWidth - 2) {
            return 0;
        }
        int rows = 0;
        for (unsigned i = 0; i < g3.RenderNumPolygons; ++i) {
            rows = std::max(rows, top_edge::rows_out_of_step(*g3.RenderPolygonRAM[i]));
        }
        return std::min(rows, detail::Rows - 2);
    }
    // These rows once more, with the map pieces at the upper edge in step.
    const uint32_t* render_top_rows(const melonDS::GPU& gpu, unsigned width, unsigned rows) {
        if (!primary.soft) {
            primary.soft = std::make_unique<melonDS::SoftRenderer>();
        }
        out_w = static_cast<int>(width);
        out_h = static_cast<int>(rows);
        frame.assign(static_cast<size_t>(out_w) * static_cast<size_t>(out_h), 0u);
        prepare(gpu.GPU3D, 1);
        for (melonDS::Polygon& piece : primary.polys) {
            top_edge::put_in_step(piece);
        }
        draw_tile(gpu, primary, 0, 0, out_w, out_h);
        return frame.data();
    }
    // Diagnostic (IVALICE_DEV_SPRITE_DUMP=1, captures only): one block per distinct 8-bit-texel texture
    // (A3I5/A5I3) of the current polygon list: its parameters, screen and texture boxes, the texels its
    // texture coordinates cover (hex, row by row) and its 32 palette colours. Read-only.
    static void dump_sprites(const melonDS::GPU& gpu, std::FILE* out) {
        const auto& g3 = gpu.GPU3D;
        std::vector<unsigned long long> seen;
        for (unsigned i = 0; i < g3.RenderNumPolygons; ++i) {
            const melonDS::Polygon* p = g3.RenderPolygonRAM[i];
            const unsigned tp = p->TexParam, fmt = (tp >> 26) & 7;
            if (fmt != 1 && fmt != 6) continue;
            const unsigned long long key = (static_cast<unsigned long long>(tp) << 32) | p->TexPalette;
            if (std::find(seen.begin(), seen.end(), key) != seen.end()) continue;
            seen.push_back(key);
            const int tw = 8 << ((tp >> 20) & 7), th = 8 << ((tp >> 23) & 7);
            int x0 = INT_MAX, x1 = INT_MIN, y0 = INT_MAX, y1 = INT_MIN, s0 = INT_MAX, s1 = INT_MIN, t0 = INT_MAX, t1 = INT_MIN;
            for (unsigned v = 0; v < p->NumVertices && v < 10; ++v) {
                const melonDS::Vertex* q = p->Vertices[v];
                x0 = std::min(x0, q->FinalPosition[0]); x1 = std::max(x1, q->FinalPosition[0]);
                y0 = std::min(y0, q->FinalPosition[1]); y1 = std::max(y1, q->FinalPosition[1]);
                s0 = std::min<int>(s0, q->TexCoords[0]); s1 = std::max<int>(s1, q->TexCoords[0]);
                t0 = std::min<int>(t0, q->TexCoords[1]); t1 = std::max<int>(t1, q->TexCoords[1]);
            }
            std::fprintf(out, "P i=%u tp=%08x pal=%04x fmt=%u tex=%dx%d alpha=%u attr=%08x screen=%d..%d,%d..%d st=%d..%d,%d..%d z=%d color=%d,%d,%d\n",
                i, tp, p->TexPalette, fmt, tw, th, (p->Attr >> 16) & 31, p->Attr, x0, x1, y0, y1, s0, s1, t0, t1, p->FinalZ[0],
                p->Vertices[0]->FinalColor[0], p->Vertices[0]->FinalColor[1], p->Vertices[0]->FinalColor[2]);
            const int cs0 = std::max(0, s0 >> 4), cs1 = std::min(tw, (s1 + 15) >> 4), ct0 = std::max(0, t0 >> 4), ct1 = std::min(th, (t1 + 15) >> 4);
            if (cs1 > cs0 && ct1 > ct0 && (cs1 - cs0) * (ct1 - ct0) <= 4096) {
                const unsigned base = (tp & 0xffffu) << 3;
                std::fprintf(out, "T %d %d", cs1 - cs0, ct1 - ct0);
                for (int t = ct0; t < ct1; ++t) {
                    std::fputc(' ', out);
                    for (int s = cs0; s < cs1; ++s) std::fprintf(out, "%02x", gpu.VRAMFlat_Texture[(base + static_cast<unsigned>(t * tw + s)) & 0x7ffffu]);
                }
                std::fputc('\n', out);
            }
            const unsigned pal = (p->TexPalette & 0x1fffu) << 4;
            std::fprintf(out, "C");
            for (unsigned c = 0; c < 32; ++c)
                std::fprintf(out, " %02x%02x", gpu.VRAMFlat_TexPal[(pal + 2 * c + 1) & 0x1ffffu], gpu.VRAMFlat_TexPal[(pal + 2 * c) & 0x1ffffu]);
            std::fputc('\n', out);
        }
    }
    // Sprite pack: load once; counters for the log.
    bool load_pack(const char* path) { return pack.load(path); }
    const std::string& pack_error() const { return pack.error; }
    size_t pack_entries() const { return pack.entries.size(); }
    unsigned long long pack_replaced() const { return replaced; }
    unsigned long long pack_no_room() const { return no_room; }
    unsigned width() const { return static_cast<unsigned>(out_w); }
    unsigned height() const { return static_cast<unsigned>(out_h); }
    unsigned long long frames_drawn() const { return frames; }
    unsigned long long tiles_drawn() const { return tiles; }

private:
    struct Scaled { int x0, y0, x1, y1; }; // bounding box at scale
    struct TileScratch {
        std::unique_ptr<melonDS::SoftRenderer> soft;
        std::vector<melonDS::Polygon> polys;
        std::vector<melonDS::Vertex> verts;

        void resize(size_t count) {
            polys.resize(count);
            verts.resize(count * 10u);
        }
        void copy_prepared(const TileScratch& src) {
            std::copy(src.polys.begin(), src.polys.end(), polys.begin());
            for (size_t i = 0; i < polys.size(); ++i) {
                const unsigned nv = std::min<unsigned>(polys[i].NumVertices, 10);
                const size_t start = i * 10u;
                std::copy_n(src.verts.data() + start, nv, verts.data() + start);
                for (unsigned v = 0; v < nv; ++v)
                    polys[i].Vertices[v] = &verts[start + v];
            }
        }
    };
    struct Helper {
        TileScratch scratch;
        std::thread thread;
        const melonDS::GPU* job = nullptr;
        bool attempted = false;
    };
    TileScratch primary;
    Helper helpers[3];
    std::mutex work_mutex;
    std::condition_variable work_ready, work_done;
    std::atomic<int> next_tile{0};
    std::atomic<bool> is_stopped{false};
    unsigned pending_helpers = 0;
    bool stopping = false;
    std::vector<int> base;                  // scaled vertex positions, 20 per polygon (x, y)
    std::vector<Scaled> boxes;
    std::vector<uint32_t> frame;
    int out_w = 0, out_h = 0;
    bool custom_tile = false;
    int tile_w = detail::MaxWidth - 2, tile_h = detail::Rows - 2;
    unsigned long long frames = 0, tiles = 0, replaced = 0, no_room = 0;
    SpritePack pack;
    // Texture bytes lent to pack art for one scaled frame: address and the original bytes (restored after).
    unsigned lent_at = 0; std::vector<uint8_t> lent_bytes;

    static Refusal refusal_of(const melonDS::GPU3D& g3) {
        constexpr unsigned clear_picture = 1u << 14; // the tiles cannot draw a picture as the background
        if (g3.GetRenderXPos() != 0) {
            return REFUSE_SCROLL;
        }
        return g3.RenderDispCnt & clear_picture ? REFUSE_CLEAR_BITMAP : REFUSE_NONE;
    }

    void draw_with_helpers(const melonDS::GPU& gpu, unsigned workers) {
        const unsigned helper_count = enable_helpers(workers - 1);
        if (!custom_tile) {
            tile_w = column_width(detail::MaxWidth - 2, false, out_w, out_h, helper_count + 1);
            tile_h = row_count(detail::Rows - 2, out_h, helper_count + 1);
        }
        // Each rasterizer owns the polygons and vertices it moves into tile coordinates. Texture bytes are read-only
        // until all renderers finish, and tile interiors have disjoint output.
        for (unsigned i = 0; i < helper_count; ++i) {
            helpers[i].scratch.resize(primary.polys.size());
            helpers[i].scratch.copy_prepared(primary);
        }
        {
            std::lock_guard<std::mutex> guard(work_mutex);
            next_tile.store(0, std::memory_order_relaxed);
            pending_helpers = helper_count;
            for (unsigned i = 0; i < helper_count; ++i) {
                helpers[i].job = &gpu;
            }
        }
        work_ready.notify_all();
        draw_pending_tiles(gpu, primary);
        {
            std::unique_lock<std::mutex> lock(work_mutex);
            work_done.wait(lock, [this] { return pending_helpers == 0; });
        }
        tiles += columns() * rows();
        ++frames;
    }

    int columns() const { return (out_w + tile_w - 1) / tile_w; }
    int rows() const { return (out_h + tile_h - 1) / tile_h; }

    void run_helper(Helper& helper) {
        std::unique_lock<std::mutex> lock(work_mutex);
        for (;;) {
            work_ready.wait(lock, [&] { return stopping || helper.job; });
            if (stopping) return;
            const auto* gpu = helper.job;
            lock.unlock();
            draw_pending_tiles(*gpu, helper.scratch);
            lock.lock();
            helper.job = nullptr;
            if (--pending_helpers == 0) work_done.notify_one();
        }
    }

    static unsigned processors() {
        static const unsigned count = std::thread::hardware_concurrency();
        return count;
    }
    static const std::string& worker_setting() {
        static const std::string setting = [] {
            const char* value = std::getenv("IVALICE_DEV_FINE_WORKERS");
            return std::string(value ? value : "");
        }();
        return setting;
    }

    // Returns how many helpers there are, perhaps fewer than wanted.
    unsigned enable_helpers(unsigned wanted) {
        for (unsigned i = 0; i < wanted; ++i) {
            auto& helper = helpers[i];
            if (!helper.attempted) {
                helper.attempted = true;
                try {
                    helper.scratch.soft = std::make_unique<melonDS::SoftRenderer>();
                    helper.thread = std::thread(&Renderer::run_helper, this, std::ref(helper));
                    if (i >= 1 && i + 1 == wanted) {
                        std::fprintf(stderr, "DEV_FINE_WORKERS scale=%d active=%u\n", out_h / detail::Rows, i + 2);
                    }
                } catch (const std::system_error&) {
                    helper.scratch.soft.reset();
                }
            }
            if (!helper.thread.joinable()) return i;
        }
        return wanted;
    }

    void draw_pending_tiles(const melonDS::GPU& gpu, TileScratch& scratch) {
        const int nx = columns(), count = nx * rows();
        for (;;) {
            const int i = next_tile.fetch_add(1, std::memory_order_relaxed);
            if (i >= count || is_stopped) return;
            const int ox = (i % nx) * tile_w, oy = (i / nx) * tile_h;
            draw_tile(gpu, scratch, ox, oy, std::min(tile_w, out_w - ox), std::min(tile_h, out_h - oy));
        }
    }

    // Bytes of texture memory a texture uses (and, for compressed 4x4 textures, its index data).
    static void texture_span(unsigned tp, std::vector<std::pair<unsigned, unsigned>>& used) {
        static const unsigned bits[8] = {0, 8, 2, 4, 8, 2, 8, 16};
        const unsigned fmt = (tp >> 26) & 7; if (!fmt) return;
        const unsigned tw = 8u << ((tp >> 20) & 7), th = 8u << ((tp >> 23) & 7), addr = (tp & 0xffffu) << 3;
        used.emplace_back(addr, addr + tw * th * bits[fmt] / 8);
        if (fmt == 5) { const unsigned slot = 0x20000u + ((addr & 0x1ffffu) >> 1) + (addr >= 0x40000u ? 0x10000u : 0u); used.emplace_back(slot, slot + tw * th / 8); }
    }
    // Replace matched unit textures in the scaled copy of the polygon list: the polygon samples pack art
    // (direct colour, written into texture memory nothing in this frame uses) with its texture
    // coordinates multiplied by the art scale. Everything else (depth, terrain in front, modulation,
    // translucency, fog) stays the unchanged rasterizer's work.
    void apply_pack(melonDS::GPU& gpu,unsigned scale) {
        struct Job { melonDS::Polygon* p; const SpritePack::Entry* e; };
        std::vector<Job> jobs; std::vector<const SpritePack::Entry*> arts;
        std::vector<std::pair<unsigned, unsigned>> used;
        for (melonDS::Polygon& p : primary.polys) {
            texture_span(p.TexParam, used);
            const unsigned tp = p.TexParam;
            if (((tp >> 26) & 7) != 1 || p.Degenerate) continue;
            const unsigned tw = 8u << ((tp >> 20) & 7), th = 8u << ((tp >> 23) & 7), addr = (tp & 0xffffu) << 3;
            if (tw > 64 || th > 64 || addr + tw * th > 0x80000u) continue;
            const auto it = pack.by_texels.find(fnv64(gpu.VRAMFlat_Texture + addr, tw * th));
            if (it == pack.by_texels.end()) continue;
            const unsigned pal = (p.TexPalette & 0x1fffu) << 4;
            const uint64_t palette = pal + 64u <= sizeof gpu.VRAMFlat_TexPal ? fnv64(gpu.VRAMFlat_TexPal + pal, 64) : 0;
            const SpritePack::Entry* chosen=nullptr;
            for (unsigned k : it->second) {
                const SpritePack::Entry& e = pack.entries[k];
                if (e.scale>scale || e.w!=tw || e.h!=th || (e.palette && e.palette!=palette))continue;
                if(!chosen || e.scale>chosen->scale)chosen=&e;
                if(e.scale==scale)break;
            }
            if(chosen){
                jobs.push_back({&p,chosen});
                if(std::find(arts.begin(),arts.end(),chosen)==arts.end())arts.push_back(chosen);
            }
        }
        if (jobs.empty()) return;
        // Room: the highest free run of texture memory no polygon of this frame reads.
        std::vector<unsigned> offset(arts.size()); unsigned need = 0;
        for (size_t i = 0; i < arts.size(); ++i) {
            const auto& art=*arts[i];
            const unsigned size=sprite_texture::bytes(art.w*art.scale,art.h*art.scale);
            if(size>0x80000u-need){no_room+=jobs.size();return;}
            offset[i]=need;need+=size;
        }
        // Merge the used spans, then take the highest gap that fits.
        std::sort(used.begin(), used.end());
        std::vector<std::pair<unsigned, unsigned>> merged;
        for (auto u : used) {
            u.second = std::min(u.second, 0x80000u); if (u.first >= u.second) continue;
            if (!merged.empty() && u.first <= merged.back().second) merged.back().second = std::max(merged.back().second, u.second);
            else merged.push_back(u);
        }
        unsigned at = 0; bool found = false;
        unsigned hi = 0x80000u;
        for (size_t i = merged.size() + 1; i-- > 0 && !found;) {
            const unsigned lo = i ? merged[i - 1].second : 0u;
            if (hi >= lo + need) { at = (hi - need) & ~7u; found = at >= lo; }
            if (i) hi = merged[i - 1].first;
        }
        if (!found) { no_room += jobs.size(); return; }
        lent_at = at; lent_bytes.assign(gpu.VRAMFlat_Texture + at, gpu.VRAMFlat_Texture + at + need);
        for (size_t i = 0; i < arts.size(); ++i) {
            const auto& art=*arts[i];
            sprite_texture::store(gpu.VRAMFlat_Texture+at+offset[i],art.w*art.scale,art.h*art.scale,art.art.data());
        }
        for (const Job& j : jobs) {
            const size_t i = static_cast<size_t>(std::find(arts.begin(), arts.end(), j.e) - arts.begin());
            const unsigned k = j.e->scale, aw = j.e->w * k, ah = j.e->h * k;
            const unsigned addr = (at + offset[i]) >> 3;
            j.p->TexParam = (j.p->TexParam & 0x000f0000u) | addr | (sprite_texture::size_code(aw) << 20) | (sprite_texture::size_code(ah) << 23) | (7u << 26);
            for (unsigned v = 0; v < j.p->NumVertices && v < 10; ++v) {
                j.p->Vertices[v]->TexCoords[0] = static_cast<melonDS::s16>(j.p->Vertices[v]->TexCoords[0] * static_cast<int>(k));
                j.p->Vertices[v]->TexCoords[1] = static_cast<melonDS::s16>(j.p->Vertices[v]->TexCoords[1] * static_cast<int>(k));
            }
            ++replaced;
        }
    }
    void restore_texture(melonDS::GPU& gpu) {
        if (lent_bytes.empty()) return;
        std::memcpy(gpu.VRAMFlat_Texture + lent_at, lent_bytes.data(), lent_bytes.size());
        lent_bytes.clear();
    }

    // One vertex coordinate at scale: N times the 1/16-pixel position, rounded down like the 1x
    // FinalPosition. A vertex moved by a presentation edit after projection (widescreen cards,
    // backdrop) keeps HiresPosition in step with FinalPosition; a vertex whose two values do not
    // agree (w = 0 leaves HiresPosition stale) uses its whole-pixel FinalPosition.
    static int scaled(int final_pos, int hires, int n) {
        if ((hires >> 4) != final_pos) hires = final_pos * 16;
        const long long v = static_cast<long long>(hires) * n;
        return static_cast<int>(v >= 0 ? v >> 4 : -((-v + 15) >> 4));
    }

    void prepare(const melonDS::GPU3D& g3, int n) {
        const unsigned count = g3.RenderNumPolygons;
        primary.resize(count);
        base.resize(static_cast<size_t>(count) * 20u); boxes.resize(count);
        for (unsigned i = 0; i < count; ++i) {
            const melonDS::Polygon* src = g3.RenderPolygonRAM[i];
            melonDS::Polygon& p = primary.polys[i];
            p = *src;
            const unsigned nv = std::min<unsigned>(p.NumVertices, 10u);
            Scaled box{INT_MAX, INT_MAX, INT_MIN, INT_MIN};
            for (unsigned v = 0; v < nv; ++v) {
                melonDS::Vertex& q = primary.verts[i * 10u + v];
                q = *src->Vertices[v];
                p.Vertices[v] = &q;
                const int x = scaled(q.FinalPosition[0], q.HiresPosition[0], n);
                const int y = scaled(q.FinalPosition[1], q.HiresPosition[1], n);
                base[i * 20u + v * 2u] = x; base[i * 20u + v * 2u + 1u] = y;
                box.x0 = std::min(box.x0, x); box.x1 = std::max(box.x1, x);
                box.y0 = std::min(box.y0, y); box.y1 = std::max(box.y1, y);
            }
            // Top and bottom vertex at scale, by melonDS's own rule (GPU3D::SubmitPolygon):
            // top = first vertex with the smallest y; bottom = largest y, ties to the larger x.
            unsigned vtop = 0, vbot = 0; int ytop = INT_MAX, ybot = INT_MIN, xbot = INT_MIN;
            for (unsigned v = 0; v < nv; ++v) {
                const int x = base[i * 20u + v * 2u], y = base[i * 20u + v * 2u + 1u];
                if (y < ytop) { ytop = y; vtop = v; }
                if (y > ybot || (y == ybot && x > xbot)) { xbot = x; ybot = y; vbot = v; }
            }
            p.VTop = vtop; p.VBottom = vbot;
            boxes[i] = box;
        }
    }

    void draw_tile(const melonDS::GPU& gpu, TileScratch& scratch, int ox, int oy, int w, int h) {
        using namespace detail;
        melonDS::SoftRenderer& s = *scratch.soft;
        // The renderer draws [ox-1, ox-1+rw) x [oy-1, oy-1+192); the outer pixel ring is the overlap.
        const int left = ox - 1, top = oy - 1, rw = w + 2;
        s.SetRenderWidth(static_cast<melonDS::u32>(std::max(rw, 256)));
        clear_buffers(Ops{}, s, gpu);
        const int maxw = std::max(rw, 256);
        int j = 0;
        const unsigned count = static_cast<unsigned>(scratch.polys.size());
        for (unsigned i = 0; i < count && j < 2048; ++i) {
            melonDS::Polygon& p = scratch.polys[i];
            if (p.Degenerate) continue;
            const Scaled& b = boxes[i];
            // Shadow masks are kept whatever their box: a shadow polygon in this tile needs them.
            if (!p.IsShadowMask && (b.x1 < left || b.x0 >= left + maxw || b.y1 < top || b.y0 >= top + Rows)) continue;
            const unsigned nv = std::min<unsigned>(p.NumVertices, 10u);
            for (unsigned v = 0; v < nv; ++v) {
                p.Vertices[v]->FinalPosition[0] = base[i * 20u + v * 2u] - left;
                p.Vertices[v]->FinalPosition[1] = base[i * 20u + v * 2u + 1u] - top;
            }
            p.YTop = p.Vertices[p.VTop]->FinalPosition[1]; p.XTop = p.Vertices[p.VTop]->FinalPosition[0];
            p.YBottom = p.Vertices[p.VBottom]->FinalPosition[1]; p.XBottom = p.Vertices[p.VBottom]->FinalPosition[0];
            setup_polygon(Ops{}, s, j, &p, p.YTop < 0 && p.YTop != p.YBottom);
            ++j;
        }
        render_rows(Ops{}, s, gpu, j, h + 2);
        const melonDS::u32* color = color_buffer(Ops{}, s);
        for (int y = 0; y < h; ++y) {
            const melonDS::u32* src = color + FirstPixelOffset + (y + 1) * ScanlineWidth + 1;
            std::copy_n(src, w, frame.data() + static_cast<size_t>(oy + y) * static_cast<size_t>(out_w) + static_cast<size_t>(ox));
        }
    }
};
}
