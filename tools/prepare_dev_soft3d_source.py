# SPDX-License-Identifier: GPL-3.0-or-later
# Project Ivalice: stage reviewed edits to the pinned melonDS software 3D device (build tree only).
#
# The edit fragments below change melonDS's GPU3D_Soft.cpp and GPU3D.cpp and are therefore offered
# under the GNU General Public License version 3 or (at your option) any later version, like
# melonDS itself (melonDS: copyright 2016-2024 melonDS team; pinned ndsrecomp shims and
# modifications: copyright 2026 Matthew Stanley; Project Ivalice additions: 2026 Project Ivalice
# contributors). The staged file keeps melonDS's own copyright and licence header unchanged. See
# docs/THIRD_PARTY_NOTICES.md, docs/licenses/GPL-3.0-ndsrecomp.txt and docs/DECISIONS.md
# (2026-11-27, staged software 3D renderer). This program is distributed WITHOUT ANY WARRANTY.
"""Stage reviewed edits to the pinned melonDS software 3D renderer into the build tree.

The pinned ndsrecomp checkout's `runner/vendor/melonds/GPU3D_Soft.cpp` (melonDS, GPL-3.0-or-later)
renders each 3D frame on one worker thread. These byte edits add opt-in switches that are off by
default, so the staged renderer behaves exactly like the pinned one unless a switch is set:

- IVALICE_DEV_3D_BANDS=2..4: render one frame's 192 rows in that many bands at the same time (the
  render thread does band 0; helper threads with their own buffers, polygon list and stencil do
  the others) and publish the finished rows in line order as before.
- IVALICE_DEV_3D_BANDS_CHECK=1: also render every banded frame with the original serial code from
  a copy of the same starting buffers and stop on any difference.
- IVALICE_DEV_3D_STATS=1: diagnostic counters printed at shutdown.
- the render thread calls `dev_time_sample_adopt_thread` so the time sampler can sample it
  (IVALICE_DEV_TIME_SAMPLE_THREAD=3d).

Same pattern as prepare_dev_video_source.py: check the pinned source (LF SHA-256), apply each
reviewed edit exactly once, check the result's SHA-256, write it to `BUILD/dev-soft3d-source/`.
The pinned checkout is never changed and this repository never receives a copy of the file.
docs/DEV_LOG_SOFT3D_20261127.md explains why each edit gives the same pixels.

The same run stages `runner/vendor/melonds/GPU3D.cpp` (the geometry engine) with one change that is
always on for pictures wider than 256: vertices keep the game's own x, so whatever lies in the middle
256 columns gets the same pixels as in the 256-wide picture (runtime/dev_wide_clip.hpp explains the
fault). A 256-wide picture takes the original code, and the visibility test the game can read
(BoxTest) is unchanged at every width.

The renderer's header `GPU3D_Soft.h` is staged as well (`BUILD/dev-soft3d-header/`), for one number: how wide a picture may be.
A Scion's summon fills both DS screens, 384 rows, and 16:9 at that height is 684 columns wide; the
pinned header stops at 448 (runtime/dev_two_screen_scene.hpp).
"""
import argparse
import hashlib
from pathlib import Path
from tempfile import NamedTemporaryFile
from typing import NamedTuple


SOURCE = Path('runner/vendor/melonds/GPU3D_Soft.cpp')
STAGED = Path('dev-soft3d-source/GPU3D_Soft.cpp')
REVISION = '54967a4e26bcd6ad46445d51bab3214decc3fd59'
SOURCE_LF_SHA256 = 'de55d8fa0e4f2cfe4c1570b28c9f76f7d8a983d3441f28b87174580c7f5f5e2a'
COMPILED_SHA256 = '6c8384e1337d0dbb8a63880575ee96a22522f6dbe534290b2ca361adcc24e568'

SOFT3D_EDITS = (
    # 1. Standard headers for the helper threads.
    (b'''#include "NDS.h"
#include "GPU.h"
''', b'''#include "NDS.h"
#include "GPU.h"
// Project Ivalice (prepare_dev_soft3d_source.py): standard headers for the opt-in additions.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
'''),
    # 2. Switches, statistics and the helper-thread pool (namespace scope, no private access).
    (b'''void RenderThreadFunc();

''', rb'''void RenderThreadFunc();

// Project Ivalice (tools/prepare_dev_soft3d_source.py; build tree only; GPL-3.0-or-later like the
// rest of this file; docs/DEV_LOG_SOFT3D_20261127.md). Opt-in additions; with none of these
// switches set the renderer behaves exactly as before.
//   IVALICE_DEV_3D_BANDS=2..4     render a frame's rows in that many bands at once: band 0 on the
//                                 render thread, the others on helper threads that have their own
//                                 buffers, polygon list and stencil. Rows are still published in
//                                 line order. Frames with shadow polygons, or with polygons that
//                                 start above the screen, use the original serial code.
//   IVALICE_DEV_3D_BANDS_CHECK=1  also render each banded frame with the original serial code
//                                 from a copy of the same starting buffers; any difference stops.
//   IVALICE_DEV_3D_BANDS_MAIN=25..150  band 0's share of the estimated work, in percent of an
//                                 equal share (default 80; tuning only, no effect on pixels).
//   IVALICE_DEV_3D_STATS=1        diagnostic counters, printed when the renderer is destroyed.
// The render thread also calls dev_time_sample_adopt_thread (IVALICE_DEV_TIME_SAMPLE_THREAD=3d).
extern "C" void dev_time_sample_adopt_thread(void);
extern "C" void dev_fail(const char* message);

namespace
{
int IvBandCount()
{
    static const int count = [] {
        const char* value = std::getenv("IVALICE_DEV_3D_BANDS");
        if (!value || !*value || !strcmp(value, "1"))
            return 1;
        if (value[0] >= '2' && value[0] <= '4' && !value[1])
            return value[0] - '0';
        dev_fail("IVALICE_DEV_3D_BANDS must be 1, 2, 3 or 4");
        return 1;
    }();
    return count;
}

bool IvSwitchOn(const char* name)
{
    const char* value = std::getenv(name);
    if (!value || !*value || !strcmp(value, "0"))
        return false;
    if (!strcmp(value, "1"))
        return true;
    dev_fail("IVALICE_DEV_3D_BANDS_CHECK and IVALICE_DEV_3D_STATS must be 0 or 1");
    return false;
}

bool IvBandsCheck()
{
    static const bool on = IvSwitchOn("IVALICE_DEV_3D_BANDS_CHECK");
    return on;
}

bool IvStatsOn()
{
    static const bool on = IvSwitchOn("IVALICE_DEV_3D_STATS");
    return on;
}

int IvMainShare()
{
    static const int share = [] {
        const char* value = std::getenv("IVALICE_DEV_3D_BANDS_MAIN");
        if (!value || !*value)
            return 80;
        const int parsed = atoi(value);
        if (parsed < 25 || parsed > 150)
            dev_fail("IVALICE_DEV_3D_BANDS_MAIN must be 25..150");
        return parsed;
    }();
    return share;
}

// IVALICE_DEV_3D_STATS (render thread only).
struct IvStats
{
    const void* owner = nullptr;
    unsigned long long frames = 0, skipped = 0, polygons = 0, same_inputs = 0, shadows = 0;
    unsigned long long antialias = 0, edges = 0, fog = 0, rear = 0, blending = 0;
    double clear = 0.0, render = 0.0, slowest = 0.0;
    unsigned long long hash = 0;
    bool hashed = false;
};
IvStats iv_stats;

IvStats& IvStatsFor(const void* owner)
{
    if (iv_stats.owner != owner)
    {
        iv_stats = IvStats{};
        iv_stats.owner = owner;
    }
    return iv_stats;
}

// FNV-1a over the frame's render inputs, to count frames whose inputs equal the previous frame's.
struct IvHash
{
    unsigned long long value = 14695981039346656037ull;
    void Bytes(const void* data, size_t size)
    {
        const unsigned char* bytes = static_cast<const unsigned char*>(data);
        for (size_t i = 0; i < size; i++)
        {
            value ^= bytes[i];
            value *= 1099511628211ull;
        }
    }
    template<typename T> void Add(const T& item)
    {
        Bytes(&item, sizeof item);
    }
};

void IvStatsFrame(const void* owner, const GPU& gpu, Polygon* const* polygons, int npolys, int width)
{
    IvStats& stats = IvStatsFor(owner);
    const GPU3D& gpu3d = gpu.GPU3D;
    stats.frames++;
    stats.polygons += static_cast<unsigned long long>(npolys);
    if (gpu3d.RenderDispCnt & (1<<3))
        stats.blending++;
    if (gpu3d.RenderDispCnt & (1<<4))
        stats.antialias++;
    if (gpu3d.RenderDispCnt & (1<<5))
        stats.edges++;
    if (gpu3d.RenderDispCnt & (1<<7))
        stats.fog++;
    if (gpu3d.RenderDispCnt & (1<<14))
        stats.rear++;
    IvHash hash;
    hash.Add(gpu3d.RenderDispCnt);
    hash.Add(gpu3d.RenderAlphaRef);
    hash.Add(gpu3d.RenderToonTable);
    hash.Add(gpu3d.RenderEdgeTable);
    hash.Add(gpu3d.RenderFogColor);
    hash.Add(gpu3d.RenderFogOffset);
    hash.Add(gpu3d.RenderFogShift);
    hash.Add(gpu3d.RenderFogDensityTable);
    hash.Add(gpu3d.RenderClearAttr1);
    hash.Add(gpu3d.RenderClearAttr2);
    hash.Add(gpu.TextureViewVersion);
    hash.Add(gpu.TexPalViewVersion);
    hash.Add(width);
    hash.Add(npolys);
    bool shadow = false;
    for (int i = 0; i < npolys; i++)
    {
        const Polygon* polygon = polygons[i];
        const u8 flags = static_cast<u8>((polygon->WBuffer ? 1 : 0) | (polygon->Degenerate ? 2 : 0) |
            (polygon->FacingView ? 4 : 0) | (polygon->Translucent ? 8 : 0) |
            (polygon->IsShadowMask ? 16 : 0) | (polygon->IsShadow ? 32 : 0));
        if (polygon->IsShadowMask || polygon->IsShadow)
            shadow = true;
        hash.Add(flags);
        hash.Add(polygon->NumVertices);
        hash.Add(polygon->Attr);
        hash.Add(polygon->TexParam);
        hash.Add(polygon->TexPalette);
        hash.Add(polygon->Type);
        hash.Add(polygon->VTop);
        hash.Add(polygon->VBottom);
        hash.Add(polygon->YTop);
        hash.Add(polygon->YBottom);
        hash.Add(polygon->XTop);
        hash.Add(polygon->XBottom);
        const u32 count = std::min<u32>(polygon->NumVertices, 10);
        for (u32 v = 0; v < count; v++)
        {
            const Vertex* vertex = polygon->Vertices[v];
            hash.Add(polygon->FinalZ[v]);
            hash.Add(polygon->FinalW[v]);
            hash.Add(vertex->FinalPosition);
            hash.Add(vertex->FinalColor);
            hash.Add(vertex->TexCoords);
        }
    }
    if (shadow)
        stats.shadows++;
    if (stats.hashed && stats.hash == hash.value)
        stats.same_inputs++;
    stats.hash = hash.value;
    stats.hashed = true;
}

void IvStatsSkipped(const void* owner)
{
    if (IvStatsOn())
        IvStatsFor(owner).skipped++;
}

std::chrono::steady_clock::time_point IvNow()
{
    return std::chrono::steady_clock::now();
}

void IvStatsTimes(const void* owner, std::chrono::steady_clock::time_point start,
                  std::chrono::steady_clock::time_point cleared, std::chrono::steady_clock::time_point end)
{
    IvStats& stats = IvStatsFor(owner);
    const double clear = std::chrono::duration<double>(cleared - start).count();
    const double render = std::chrono::duration<double>(end - cleared).count();
    stats.clear += clear;
    stats.render += render;
    if (clear + render > stats.slowest)
        stats.slowest = clear + render;
}

// IVALICE_DEV_3D_BANDS counters (render thread only).
struct IvBandCounts
{
    const void* owner = nullptr;
    unsigned long long banded = 0, serial_shadow = 0, serial_above = 0, serial_small = 0, checked = 0;
};
IvBandCounts iv_bands;

IvBandCounts& IvBandCountsFor(const void* owner)
{
    if (iv_bands.owner != owner)
    {
        iv_bands = IvBandCounts{};
        iv_bands.owner = owner;
    }
    return iv_bands;
}

void IvReport(const void* renderer)
{
    if (IvStatsOn() && iv_stats.owner == renderer)
    {
        const IvStats& s = iv_stats;
        fprintf(stderr, "DEV_3D_STATS frames=%llu skipped=%llu polygons=%llu same_inputs=%llu shadow_frames=%llu "
            "blending=%llu antialias=%llu edges=%llu fog=%llu rear=%llu clear_ms=%.1f render_ms=%.1f slowest_ms=%.3f\n",
            s.frames, s.skipped, s.polygons, s.same_inputs, s.shadows, s.blending, s.antialias, s.edges, s.fog,
            s.rear, s.clear * 1000.0, s.render * 1000.0, s.slowest * 1000.0);
    }
    if (IvBandCount() > 1 && iv_bands.owner == renderer)
    {
        const IvBandCounts& b = iv_bands;
        fprintf(stderr, "DEV_3D_BANDS bands=%d banded=%llu serial_shadow=%llu serial_above=%llu serial_small=%llu "
            "checked=%llu mismatches=0\n", IvBandCount(), b.banded, b.serial_shadow, b.serial_above, b.serial_small,
            b.checked);
    }
}

// One helper thread of IVALICE_DEV_3D_BANDS and its private renderer (buffers, polygon list,
// stencil). The helper renders rows [first, end) into its own buffers. Without edge marking it
// copies each finished row into the real buffers itself (nobody else touches those rows during
// the frame); with edge marking the render thread copies them. The render thread publishes the
// rows in line order.
struct IvBandWorker
{
    std::unique_ptr<SoftRenderer> renderer;
    std::thread thread;
    std::mutex mutex;
    std::condition_variable wake;
    unsigned long long started = 0; // guarded by mutex
    bool quit = false;              // guarded by mutex
    // Frame parameters: written by the render thread before a start, read by the helper after it.
    const GPU* gpu = nullptr;
    Polygon** polygons = nullptr;
    int npolys = 0;
    int first = 0;
    int end = 0;
    bool edges = false;        // edge marking: the rows next to the band are rasterized too
    std::atomic<int> done{0};  // rows below this are final in the helper's buffers
};

struct IvBandPool
{
    SoftRenderer* owner = nullptr;
    std::vector<std::unique_ptr<IvBandWorker>> workers;
    std::unique_ptr<SoftRenderer> checker;
    std::atomic<int> copied{0};  // helpers that have copied this frame's starting rows
    std::mutex mutex;
    std::condition_variable progress;
    std::atomic<bool> waiting{false};

    IvBandPool() = default;
    IvBandPool(const IvBandPool&) = delete;
    IvBandPool& operator=(const IvBandPool&) = delete;
    ~IvBandPool()
    {
        for (auto& worker : workers)
        {
            {
                std::lock_guard<std::mutex> lock(worker->mutex);
                worker->quit = true;
            }
            worker->wake.notify_one();
        }
        for (auto& worker : workers)
        {
            if (worker->thread.joinable())
                worker->thread.join();
        }
    }
    // Helper side, after a sequentially consistent progress store.
    void Notify()
    {
        if (waiting.load())
        {
            {
                std::lock_guard<std::mutex> lock(mutex);
            }
            progress.notify_all();
        }
    }
    // Render thread side (the only waiter).
    template<typename Ready> void WaitFor(Ready ready)
    {
        for (int spin = 0; spin < 64; spin++)
        {
            if (ready())
                return;
            std::this_thread::yield();
        }
        std::unique_lock<std::mutex> lock(mutex);
        waiting.store(true);
        progress.wait(lock, ready);
        waiting.store(false);
    }
};
IvBandPool* iv_pool = nullptr;

void IvRelease(const SoftRenderer* renderer)
{
    IvReport(renderer);
    if (iv_pool && iv_pool->owner == renderer)
    {
        IvBandPool* const pool = iv_pool;
        iv_pool = nullptr;
        delete pool;
    }
}
} // namespace

'''),
    # 3. Release the helper threads (after the render thread has stopped) and print counters.
    (b'''SoftRenderer::~SoftRenderer()
{
    StopRenderThread();
''', b'''SoftRenderer::~SoftRenderer()
{
    StopRenderThread();
    IvRelease(this); // Project Ivalice (prepare_dev_soft3d_source.py): opt-in helpers/counters
'''),
    # 4. The banded frame. Everything else in RenderPolygons is unchanged.
    (b'''void SoftRenderer::RenderPolygons(const GPU& gpu, bool threaded, Polygon** polygons, int npolys)
{
    int j = 0;
''', rb'''void SoftRenderer::RenderPolygons(const GPU& gpu, bool threaded, Polygon** polygons, int npolys)
{
    // Project Ivalice (prepare_dev_soft3d_source.py): opt-in banded rendering (IVALICE_DEV_3D_BANDS,
    // described at the top of this file). IvBanded is a local class so that it may use this
    // renderer's private members, as this member function may.
    //
    // Why the pixels are the same: rasterizing row y reads and writes only row y of the colour,
    // depth and attribute buffers (both layers), the stencil row y&1 and the polygon list's edge
    // state; the final pass of row y writes only row y and reads rows y-1 and y+1 (edge marking:
    // polygon ID and depth, which no final pass changes). A band therefore needs (a) the starting
    // contents of its rows (and, with edge marking, of the one row above and below), copied from
    // this renderer after ClearBuffers and before anyone writes them, (b) each polygon's edge state as the serial
    // renderer has it when the band's first row starts (Setup below) and (c) the stencil and
    // PrevIsShadowMask state, which only shadow polygons use (such frames stay serial). The
    // serial renderer leaves PrevIsShadowMask false after any drawn polygon, which is restored
    // at the end; the stencil is untouched without shadow polygons.
    struct IvBanded
    {
        // Screen rows [from, to] (-1 and 192 are the edge-marking border rows), buffer columns
        // [c0, c1) (0 and RenderWidth+1 are the border columns), both layers of all three buffers.
        static void Copy(SoftRenderer& dst, const SoftRenderer& src, int from, int to, int c0, int c1)
        {
            const size_t bytes = static_cast<size_t>(c1 - c0) * sizeof(u32);
            for (int layer = 0; layer < 2; layer++)
            {
                for (int y = from; y <= to; y++)
                {
                    const int at = layer * BufferSize + (y + 1) * ScanlineWidth + c0;
                    memcpy(&dst.ColorBuffer[at], &src.ColorBuffer[at], bytes);
                    memcpy(&dst.DepthBuffer[at], &src.DepthBuffer[at], bytes);
                    memcpy(&dst.AttrBuffer[at], &src.AttrBuffer[at], bytes);
                }
            }
        }

        // The polygon list as the serial renderer has it when it starts row `first` (no polygon
        // starts above row 0). The serial renderer sets an edge up at its top row and at each
        // vertex it passes, and steps it once per row; Slope::Setup at row y gives the same state
        // as an earlier Setup on the same vertex pair stepped to row y (dx grows by Increment
        // per row, the interpolator depends only on y), and the vertex walk in
        // SetupPolygonLeftEdge/RightEdge reaches the same vertex pair as the serial row-by-row
        // walk. Polygons not drawn on row `first` keep the state SetupPolygon gives them.
        static int Setup(SoftRenderer& renderer, Polygon** polygons, int npolys, s32 first)
        {
            int count = 0;
            for (int i = 0; i < npolys; i++)
            {
                Polygon* polygon = polygons[i];
                if (polygon->Degenerate)
                    continue;
                RendererPolygon* rp = &renderer.PolygonList[count++];
                renderer.SetupPolygon(rp, polygon);
                if (polygon->YTop != polygon->YBottom && polygon->YTop < first && polygon->YBottom > first)
                {
                    renderer.SetupPolygonLeftEdge(rp, first);
                    renderer.SetupPolygonRightEdge(rp, first);
                }
            }
            return count;
        }

        // Helper thread.
        static void Work(IvBandPool& pool, IvBandWorker& worker)
        {
            unsigned long long seen = 0;
            for (;;)
            {
                {
                    std::unique_lock<std::mutex> lock(worker.mutex);
                    worker.wake.wait(lock, [&] { return worker.quit || worker.started != seen; });
                    if (worker.quit)
                        return;
                    seen = worker.started;
                }
                SoftRenderer& renderer = *worker.renderer;
                const GPU3D& gpu3d = worker.gpu->GPU3D;
                const s32 first = worker.first;
                const s32 end = worker.end;
                // Without edge marking only the band's own rows are read and written, by this
                // helper alone; with it the rows next to the band are read too, before the render
                // thread may write them (it waits for `copied`).
                const bool direct = !worker.edges;
                if (direct)
                {
                    Copy(renderer, *pool.owner, first, end - 1, 0, renderer.RenderWidth + 2);
                }
                else
                {
                    Copy(renderer, *pool.owner, std::max(first - 1, -1), std::min(end, 192), 0, renderer.RenderWidth + 2);
                    pool.copied.fetch_add(1);
                    pool.Notify();
                }
                renderer.PrevIsShadowMask = false;
                const s32 top = (worker.edges && first > 0) ? first - 1 : first;
                const s32 bottom = (worker.edges && end < 192) ? end : end - 1;
                const int count = Setup(renderer, worker.polygons, worker.npolys, top);
                for (s32 y = top; y <= bottom; y++)
                {
                    renderer.RenderScanline(*worker.gpu, y, count);
                    // With edge marking a row's final pass needs the next row rasterized.
                    const s32 row = worker.edges ? y - 1 : y;
                    if (row >= first && row < end)
                    {
                        renderer.ScanlineFinalPass(gpu3d, row);
                        if (direct)
                            Copy(*pool.owner, renderer, row, row, 1, renderer.RenderWidth + 1);
                        worker.done.store(row + 1);
                        pool.Notify();
                    }
                }
                if (worker.edges && bottom == end - 1)
                {
                    renderer.ScanlineFinalPass(gpu3d, end - 1);
                    worker.done.store(end);
                    pool.Notify();
                }
            }
        }

        static void Mismatch(const SoftRenderer& a, const SoftRenderer& b, unsigned long long frame)
        {
            const u32* const buffers[3][2] = {{a.ColorBuffer, b.ColorBuffer}, {a.DepthBuffer, b.DepthBuffer},
                                              {a.AttrBuffer, b.AttrBuffer}};
            for (int k = 0; k < 3; k++)
            {
                for (int i = 0; i < BufferSize * 2; i++)
                {
                    if (buffers[k][0][i] != buffers[k][1][i])
                    {
                        const int layer = i / BufferSize, row = (i % BufferSize) / ScanlineWidth - 1;
                        const int column = (i % BufferSize) % ScanlineWidth - 1;
                        fprintf(stderr, "DEV_3D_BANDS_CHECK mismatch frame=%llu buffer=%d layer=%d row=%d x=%d "
                            "banded=%08x serial=%08x\n", frame, k, layer, row, column, buffers[k][0][i], buffers[k][1][i]);
                        return;
                    }
                }
            }
            fprintf(stderr, "DEV_3D_BANDS_CHECK mismatch frame=%llu in stencil or PrevIsShadowMask\n", frame);
        }

        // Render thread. Returns false (nothing changed) when the frame must stay serial.
        static bool Render(SoftRenderer& self, const GPU& gpu, Polygon** polygons, int npolys)
        {
            IvBandCounts& counts = IvBandCountsFor(&self);
            const int helpers = IvBandCount() - 1;
            const int width = self.RenderWidth;
            // Eligibility, and an estimate of each row's cost (the x extent of every polygon
            // drawn on it) to place the band edges. The estimate only moves the edges.
            long long change[193] = {};
            bool drawn = false;
            for (int i = 0; i < npolys; i++)
            {
                const Polygon* polygon = polygons[i];
                if (polygon->Degenerate)
                    continue;
                if (polygon->IsShadowMask || polygon->IsShadow)
                {
                    counts.serial_shadow++;
                    return false;
                }
                if (polygon->YTop < 0)
                {
                    counts.serial_above++;
                    return false;
                }
                const s32 top = polygon->YTop;
                const s32 stop = std::min<s32>(polygon->YBottom == polygon->YTop ? top + 1 : polygon->YBottom, 192);
                if (top >= stop)
                    continue;
                drawn = true;
                s32 left = width;
                s32 right = -1;
                for (u32 v = 0; v < polygon->NumVertices; v++)
                {
                    const s32 x = polygon->Vertices[v]->FinalPosition[0];
                    left = std::min(left, x);
                    right = std::max(right, x);
                }
                left = std::max<s32>(left, 0);
                right = std::min<s32>(right, width - 1);
                const long long span = std::max<long long>(right - left + 1, 1);
                change[top] += span;
                change[stop] -= span;
            }
            constexpr long long RowBase = 64; // per-row work besides polygons (final pass, copies)
            constexpr long long SmallFrame = 8192; // below this many estimated pixels: serial
            long long row_cost[192] = {};
            long long pixels = 0, total = 0, running = 0;
            for (int y = 0; y < 192; y++)
            {
                running += change[y];
                pixels += running;
                row_cost[y] = running + RowBase;
                total += row_cost[y];
            }
            if (pixels < SmallFrame)
            {
                counts.serial_small++;
                return false;
            }
            // Band b covers rows [edge[b], edge[b + 1]); every band gets at least one row.
            int edge[5] = {0, 192, 192, 192, 192};
            {
                const double main_share = static_cast<double>(total) / (helpers + 1) * IvMainShare() / 100.0;
                const double helper_share = (static_cast<double>(total) - main_share) / helpers;
                double target = main_share;
                long long sum = 0;
                int band = 1;
                for (int y = 0; y < 192 && band <= helpers; y++)
                {
                    sum += row_cost[y];
                    const int rows_left = 191 - y;
                    const int bands_left = helpers + 1 - band;
                    if (rows_left >= bands_left && (static_cast<double>(sum) >= target || rows_left == bands_left))
                    {
                        edge[band++] = y + 1;
                        target += helper_share;
                    }
                }
                edge[helpers + 1] = 192;
            }

            if (!iv_pool)
            {
                iv_pool = new IvBandPool;
                iv_pool->owner = &self;
            }
            IvBandPool& pool = *iv_pool;
            if (pool.owner != &self)
                dev_fail("IVALICE_DEV_3D_BANDS helpers belong to another renderer");
            while (static_cast<int>(pool.workers.size()) < helpers)
            {
                auto worker = std::make_unique<IvBandWorker>();
                worker->renderer = std::make_unique<SoftRenderer>();
                IvBandWorker* const raw = worker.get();
                IvBandPool* const shared = &pool;
                worker->thread = std::thread([shared, raw] { Work(*shared, *raw); });
                pool.workers.push_back(std::move(worker));
            }
            const bool check = IvBandsCheck();
            if (check)
            {
                if (!pool.checker)
                    pool.checker = std::make_unique<SoftRenderer>();
                SoftRenderer& checker = *pool.checker;
                memcpy(checker.ColorBuffer, self.ColorBuffer, sizeof self.ColorBuffer);
                memcpy(checker.DepthBuffer, self.DepthBuffer, sizeof self.DepthBuffer);
                memcpy(checker.AttrBuffer, self.AttrBuffer, sizeof self.AttrBuffer);
                memcpy(checker.StencilBuffer, self.StencilBuffer, sizeof self.StencilBuffer);
                checker.PrevIsShadowMask = self.PrevIsShadowMask;
                checker.RenderWidth = width;
            }

            const bool edges = (gpu.GPU3D.RenderDispCnt & (1<<5)) != 0;
            pool.copied.store(0);
            for (int h = 0; h < helpers; h++)
            {
                IvBandWorker& worker = *pool.workers[h];
                worker.renderer->RenderWidth = width;
                worker.gpu = &gpu;
                worker.polygons = polygons;
                worker.npolys = npolys;
                worker.first = edge[h + 1];
                worker.end = edge[h + 2];
                worker.edges = edges;
                worker.done.store(worker.first);
                {
                    std::lock_guard<std::mutex> lock(worker.mutex);
                    worker.started++;
                }
                worker.wake.notify_one();
            }

            auto publish = [&self](int rows) {
                self.RenderedScanlines.store(rows, std::memory_order_release);
                Platform::Semaphore_Post(self.Sema_ScanlineCount);
            };
            // Band 0, exactly as the serial loop below does it, up to its last row (plus the
            // next row, rasterized for edge marking and later replaced by the helper's row).
            const int count = Setup(self, polygons, npolys, 0);
            const s32 end0 = edge[1];
            const s32 last = edges ? end0 : end0 - 1;
            bool barrier = false;
            auto rasterize = [&](s32 y) {
                // With edge marking the helpers copy their starting rows (row end0 - 1 and
                // below) from these buffers; this thread writes those rows only after every
                // helper has done so. Without it no helper reads a row of band 0.
                if (edges && !barrier && y >= end0 - 1)
                {
                    pool.WaitFor([&pool, helpers] { return pool.copied.load() == helpers; });
                    barrier = true;
                }
                self.RenderScanline(gpu, y, count);
            };
            rasterize(0);
            for (s32 y = 1; y <= last; y++)
            {
                rasterize(y);
                self.ScanlineFinalPass(gpu.GPU3D, y - 1);
                publish(y);
            }
            if (!edges)
            {
                self.ScanlineFinalPass(gpu.GPU3D, end0 - 1);
                publish(end0);
            }
            // The helpers' rows, in line order (copied here only with edge marking).
            for (int h = 0; h < helpers; h++)
            {
                IvBandWorker& worker = *pool.workers[h];
                int row = worker.first;
                while (row < worker.end)
                {
                    pool.WaitFor([&worker, row] { return worker.done.load() > row; });
                    const int ready = std::min(worker.done.load(), worker.end);
                    if (edges)
                        Copy(self, *worker.renderer, row, ready - 1, 1, width + 1);
                    row = ready;
                    publish(row);
                }
            }
            if (drawn)
                self.PrevIsShadowMask = false;
            counts.banded++;

            if (check)
            {
                SoftRenderer& checker = *pool.checker;
                checker.RenderPolygons(gpu, false, polygons, npolys);
                if (memcmp(checker.ColorBuffer, self.ColorBuffer, sizeof self.ColorBuffer) ||
                    memcmp(checker.DepthBuffer, self.DepthBuffer, sizeof self.DepthBuffer) ||
                    memcmp(checker.AttrBuffer, self.AttrBuffer, sizeof self.AttrBuffer) ||
                    memcmp(checker.StencilBuffer, self.StencilBuffer, sizeof self.StencilBuffer) ||
                    checker.PrevIsShadowMask != self.PrevIsShadowMask)
                {
                    Mismatch(self, checker, counts.banded);
                    dev_fail("banded 3D frame differs from the serial frame");
                }
                counts.checked++;
            }
            return true;
        }
    };
    if (threaded && IvStatsOn())
        IvStatsFrame(this, gpu, polygons, npolys, RenderWidth);
    if (threaded && IvBandCount() > 1 && IvBanded::Render(*this, gpu, polygons, npolys))
        return;

    int j = 0;
'''),
    # 5. Render thread: time sampler hook and IVALICE_DEV_3D_STATS timing.
    (b'''        Platform::Semaphore_Wait(Sema_RenderStart);
        if (!RenderThreadRunning) return;
''', b'''        Platform::Semaphore_Wait(Sema_RenderStart);
        if (!RenderThreadRunning) return;
        dev_time_sample_adopt_thread(); // Project Ivalice: no-op unless IVALICE_DEV_TIME_SAMPLE_THREAD=3d
'''),
    (b'''        if (FrameIdentical)
        { // If no rendering is needed, just say we're done.
            RenderedScanlines.store(192, std::memory_order_release);
            Platform::Semaphore_Post(Sema_ScanlineCount, 192);
        }
        else
        {
            ClearBuffers(gpu);
            RenderPolygons(gpu, true, &gpu.GPU3D.RenderPolygonRAM[0], gpu.GPU3D.RenderNumPolygons);
        }
''', b'''        if (FrameIdentical)
        { // If no rendering is needed, just say we're done.
            IvStatsSkipped(this); // Project Ivalice: IVALICE_DEV_3D_STATS only
            RenderedScanlines.store(192, std::memory_order_release);
            Platform::Semaphore_Post(Sema_ScanlineCount, 192);
        }
        else
        {
            // Project Ivalice: IVALICE_DEV_3D_STATS timing only.
            const bool iv_timed = IvStatsOn();
            const auto iv_start = iv_timed ? IvNow() : std::chrono::steady_clock::time_point{};
            ClearBuffers(gpu);
            const auto iv_cleared = iv_timed ? IvNow() : iv_start;
            RenderPolygons(gpu, true, &gpu.GPU3D.RenderPolygonRAM[0], gpu.GPU3D.RenderNumPolygons);
            if (iv_timed)
                IvStatsTimes(this, iv_start, iv_cleared, IvNow());
        }
'''),
)


GEOMETRY_SOURCE = Path('runner/vendor/melonds/GPU3D.cpp')
GEOMETRY_STAGED = Path('dev-soft3d-source/GPU3D.cpp')
GEOMETRY_LF_SHA256 = '08d1cd2ff2e4cdea97e7aa5dc19b8e01e570e26fcb194a2c39724bd208393727'
GEOMETRY_COMPILED_SHA256 = '74304740440461d17eaf9f7007359b680702d760a49738535faf1d43a51d3cbc'

GEOMETRY_EDITS = (
    # 1. The arithmetic, and when it applies.
    (b'''#include "GPU3D.h"

namespace melonDS
{
''', b'''#include "GPU3D.h"
// Project Ivalice (tools/prepare_dev_soft3d_source.py; build tree only; GPL-3.0-or-later like the
// rest of this file; changed 2026-12-21): exact widescreen clipping and projection.
#include "dev_wide_clip.hpp"

namespace melonDS
{
// Project Ivalice: the renderer's MaxRenderWidth (GPU3D_Soft.h).
static constexpr u32 IvWidestPicture = 684;

// Project Ivalice: the whole-screen viewport of a picture wider than the DS's.
static bool IvWideView(const GPU3D& gpu)
{
    return !gpu.GetGuestWideProjection() && gpu.GetRenderWidth() > 256 &&
        gpu.Viewport[0] == 0 && gpu.Viewport[4] == 256;
}

'''),
    # 2. Drawn polygons only (attribs): BoxTest keeps its scaled x and the original planes.
    (b'''    // X clipping
    nverts = ClipAgainstPlane<0, attribs>(gpu, vertices, nverts, clipstart);
''', b'''    // X clipping
    if constexpr (attribs) // Project Ivalice: at the wide edges, with x as the game sent it
        if (IvWideView(gpu))
            return dev_wide_clip::clip(vertices, nverts, clipstart, gpu.GetRenderWidth());
    nverts = ClipAgainstPlane<0, attribs>(gpu, vertices, nverts, clipstart);
'''),
    # 3. The DS's own pixel plus the width of one side.
    (b'''    vtx->FinalPosition[0] = posX & 0x1FF;
''', b'''    const bool iv_wide = IvWideView(*this); // Project Ivalice
    vtx->FinalPosition[0] = iv_wide ? dev_wide_clip::pixel(vtx->Position[0], w, RenderWidth) : posX & 0x1FF;
'''),
    (b'''        vtx->HiresPosition[0] = posX & 0x1FFF;
''', b'''        vtx->HiresPosition[0] = iv_wide ? dev_wide_clip::sixteenth(vtx->Position[0], w, RenderWidth) : posX & 0x1FFF;
'''),
    # 4. x is no longer scaled to a whole number before clipping.
    (b'''    // Preserve the native horizontal pixel scale while expanding the clip
    // volume and full-width viewport. Scaling clip X by 256/output_width is
    // equivalent to a wider horizontal projection; the vertical projection,
    // depth, guest matrices, and hardware registers remain unchanged.
    // Skipped under GuestWideProjection: the guest's own frustum is already
    // band-wide there, and applying both widenings compounds the FOV.
    if (!GuestWideProjection &&
        RenderWidth > 256 && Viewport[0] == 0 && Viewport[4] == 256)
        vertextrans->Position[0] = static_cast<s32>(
            (static_cast<s64>(vertextrans->Position[0]) * 256) /
            RenderWidth);
''', b'''    // Project Ivalice: x is not scaled by 256/RenderWidth here any more. The rounded result put
    // pixels right of the centre one column left; ClipPolygon and ProjectVertex widen the view.
'''),
    # 5. Pictures as wide as the staged header allows, and scrolled lines with room for them.
    # The class keeps its own two buffers: GPU3D.h is read by files that are not staged.
    (b'''    if (width > 448) width = 448;
''', b'''    if (width > IvWidestPicture) width = IvWidestPicture; // Project Ivalice
'''),
    (b'''u32* GPU3D::GetLine(int line) noexcept
{
''', b'''u32* GPU3D::GetLine(int line) noexcept
{
    static u32 ScrolledLine[IvWidestPicture]; // Project Ivalice: used in place of the shorter member
'''),
    (b'''const u32* GPU3D::GetAttrLine(int line) noexcept
{
''', b'''const u32* GPU3D::GetAttrLine(int line) noexcept
{
    static u32 ScrolledAttrLine[IvWidestPicture]; // Project Ivalice: used in place of the shorter member
'''),
)


HEADER_SOURCE = Path('runner/vendor/melonds/GPU3D_Soft.h')
# Not beside the sources: builds of older commits refuse a header there, and people share build folders and go back.
HEADER_STAGED = Path('dev-soft3d-header/GPU3D_Soft.h')
HEADER_LF_SHA256 = 'f5f82bdcef32ff84fc0d1ccbf8321a7adb56e5601c8b00ce5d953fd5d1e4c8f6'
HEADER_COMPILED_SHA256 = '03a3ba24572d0d547f8634b752c229b186879047af2fca7516c3288806843216'

HEADER_EDITS = (
    (b'''    static constexpr int MaxRenderWidth = 448;
''', b'''    // Project Ivalice (tools/prepare_dev_soft3d_source.py; build tree only; GPL-3.0-or-later like the
    // rest of this file; changed 2026-12-23): 448 in the original. 684 is 16:9 for a scene over
    // both DS screens.
    static constexpr int MaxRenderWidth = 684;
'''),
)


class Source(NamedTuple):
    what: str
    source: Path
    staged: Path
    lf_sha256: str
    compiled_sha256: str
    edits: tuple


def renderer():
    return Source('software 3D renderer', SOURCE, STAGED, SOURCE_LF_SHA256, COMPILED_SHA256, SOFT3D_EDITS)


def geometry():
    return Source('geometry engine', GEOMETRY_SOURCE, GEOMETRY_STAGED, GEOMETRY_LF_SHA256,
                  GEOMETRY_COMPILED_SHA256, GEOMETRY_EDITS)


def header():
    return Source('software 3D renderer header', HEADER_SOURCE, HEADER_STAGED, HEADER_LF_SHA256,
                  HEADER_COMPILED_SHA256, HEADER_EDITS)


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def read_pinned_source(upstream, file):
    original = (upstream / file.source).read_bytes()
    normalized = original.replace(b'\r\n', b'\n')
    if sha256(normalized) != file.lf_sha256:
        raise ValueError('pinned melonDS %s source differs' % file.what)
    return original, normalized


def staged_source(upstream, build, file):
    destination = build / file.staged
    if destination.resolve() == (upstream / file.source).resolve() or destination.is_symlink():
        raise ValueError('a separate %s build output is required' % file.what)
    # Every other quoted include of a staged file must still resolve to the pinned melonDS headers.
    for name in ('GPU3D.h', 'GPU.h', 'NDS.h', 'Platform.h', 'types.h', 'FIFO.h',
                 'Savestate.h', 'NonStupidBitfield.h', 'GPU3D_ProjectionCache.h', 'SPI.h', 'SPI_Firmware.h',
                 'dev_wide_clip.hpp', 'GPU3D_Soft.h'):
        if name == file.staged.name:
            continue
        if (destination.parent / name).exists():
            raise ValueError('generated software 3D renderer directory shadows a header: ' + name)
    return destination


def adjusted(upstream, file):
    _, source = read_pinned_source(upstream, file)
    for old, new in file.edits:
        if source.count(old) != 1:
            raise ValueError('expected one pinned %s edit location' % file.what)
        source = source.replace(old, new)
    return source


def reviewed(upstream, file):
    source = adjusted(upstream, file)
    if sha256(source) != file.compiled_sha256:
        raise ValueError('adjusted %s source differs from its reviewed identity: %s' % (file.what, sha256(source)))
    return source


def prepare(upstream, build):
    # Check every file before writing one.
    files = (renderer(), header(), geometry())
    ready = [(staged_source(upstream, build, file), reviewed(upstream, file)) for file in files]
    for destination, source in ready:
        if destination.is_file() and destination.read_bytes() == source:
            continue
        destination.parent.mkdir(parents=True, exist_ok=True)
        # Replace an old generated file without following any hard link it may have.
        with NamedTemporaryFile(dir=destination.parent, delete=False) as temp:
            temporary = Path(temp.name)
            temp.write(source)
        try:
            temporary.replace(destination)
        finally:
            if temporary.exists():
                temporary.unlink()


def identity(upstream, build, file):
    original, _ = read_pinned_source(upstream, file)
    compiled = sha256(staged_source(upstream, build, file).read_bytes())
    if compiled != file.compiled_sha256:
        raise ValueError('compiled %s source differs from its reviewed identity' % file.what)
    return dict(reference_revision=REVISION, source=file.source.as_posix(), source_sha256=sha256(original),
                source_lf_sha256=file.lf_sha256, compiled_source=file.staged.as_posix(), compiled_sha256=compiled)


def soft3d_identity(upstream, build):
    return dict(identity(upstream, build, renderer()), header=identity(upstream, build, header()),
                geometry=identity(upstream, build, geometry()))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('upstream', type=Path)
    parser.add_argument('build', type=Path)
    parser.add_argument('--check', action='store_true',
                        help='only verify the pinned sources and the reviewed edits; write nothing')
    args = parser.parse_args()
    if args.check:
        for file in (renderer(), header(), geometry()):
            print('ok', file.staged.name, sha256(reviewed(args.upstream, file)))
    else:
        prepare(args.upstream, args.build)
