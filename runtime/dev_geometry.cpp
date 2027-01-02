// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, 2026-11-11. Interfaces derive from
// melonDS, copyright2016-2024 melonDS team; pinned ndsrecomp shims/modifications
// copyright2026 Matthew Stanley. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
// Optional LOCAL development: no guest CPU, full runner or frontend linkage.
#include "dev_geometry.h"
#include "dev_geometry_added_pieces.hpp"
#include "dev_geometry_area_map.hpp"
#include "dev_geometry_area_panel.hpp"
#include "dev_geometry_backdrop.hpp"
#include "dev_geometry_bands.hpp"
#include "dev_geometry_config_page.hpp"
#include "dev_geometry_device.hpp"
#include "dev_geometry_display_cards.hpp"
#include "dev_geometry_displays.hpp"
#include "dev_geometry_full_pictures.hpp"
#include "dev_geometry_hidden_ui.hpp"
#include "dev_geometry_jumps.hpp"
#include "dev_geometry_late_text.hpp"
#include "dev_geometry_map_dial.hpp"
#include "dev_geometry_page_under_help.hpp"
#include "dev_geometry_pieces.hpp"
#include "dev_geometry_renderer.hpp"
#include "dev_geometry_resume.hpp"
#include "dev_job_resume.hpp"
#include "dev_geometry_roster_scenes.hpp"
#include "dev_geometry_second_drawing.hpp"
#include "dev_geometry_snapshot.hpp"
#include "dev_geometry_system_pages.hpp"
#include "dev_geometry_world_map.hpp"
#include "dev_gxwait.h"
#include "dev_video.h"
#include "dev_frame_profile.h"
#include "NDS.h"
#include "GPU3D_Soft.h"
#include "dev_picture_width.hpp"
#include "dev_snapshot.h"
#include "vram.h"
#include "dev_ui_card.hpp"
#include "dev_world_map_scene.hpp"
#include "dev_wide_clip.hpp"
#include "dev_render_scale.hpp"
#include "dev_top_rows.hpp"
#include "dev_scene_room.hpp"
#include "dev_page_resume.hpp"
#include "dev_roster_floor.hpp"
#include "dev_race_pages.hpp"
#include "dev_field_check.hpp"
#include "dev_fine_picture.hpp"

#include <memory>
#include <optional>
#include <array>
#include <vector>
#include <algorithm>
#include <cstring>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstdarg>

using dev_geometry::added_piece_count;
using dev_geometry::are_full_pictures_wanted;
using dev_geometry::area_panel_frames;
using dev_geometry::area_panel_top;
using dev_geometry::backdrop_clear_id;
using dev_geometry::backdrop_depth;
using dev_geometry::backdrop_ids;
using dev_geometry::backdrop_mode;
using dev_geometry::backdrop_refused;
using dev_geometry::backdrop_widened;
using dev_geometry::background_strips;
using dev_geometry::band_undo;
using dev_geometry::card_of;
using dev_geometry::config_frames;
using dev_geometry::device;
using dev_geometry::DevRowsRenderDone;
using dev_geometry::early_frames;
using dev_geometry::early_kept;
using dev_geometry::early_rerendered;
using dev_geometry::early_same;
using dev_geometry::early_started;
using dev_geometry::fifo_stalled;
using dev_geometry::find_full_picture;
using dev_geometry::find_map_frame;
using dev_geometry::finished_row;
using dev_geometry::first_added_piece;
using dev_geometry::floor_pieces;
using dev_geometry::forget_layout;
using dev_geometry::full_picture_print;
using dev_geometry::full_pictures_drawn;
using dev_geometry::has_menu_backdrop;
using dev_geometry::has_rows_under_help;
using dev_geometry::help_window;
using dev_geometry::irq_level;
using dev_geometry::is_backdrop_wanted;
using dev_geometry::is_dumping_pieces;
using dev_geometry::is_letter;
using dev_geometry::is_scene_drawn;
using dev_geometry::last_picture;
using dev_geometry::lay_out_displays;
using dev_geometry::lay_out_text_again;
using dev_geometry::list_again;
using dev_geometry::look_beyond_the_view;
using dev_geometry::machine;
using dev_geometry::menu_backdrop_count;
using dev_geometry::menu_seen;
using dev_geometry::moved_group_count;
using dev_geometry::moved_groups;
using dev_geometry::normal_width;
using dev_geometry::overworld;
using dev_geometry::overworld_frames;
using dev_geometry::palette_generation;
using dev_geometry::parchment_frames;
using dev_geometry::power;
using dev_geometry::presented_frame_room;
using dev_geometry::presented_frames;
using dev_geometry::presented_pieces;
using dev_geometry::presented_room;
using dev_geometry::presented_rows;
using dev_geometry::presented_rows_mode;
using dev_geometry::presented_rows_room;
using dev_geometry::presented_ui_mode;
using dev_geometry::presented_valid;
using dev_geometry::render_3d_frame;
using dev_geometry::render_page_under_help;
using dev_geometry::render_presentation;
using dev_geometry::report_page_under_help;
using dev_geometry::rows_under_help;
using dev_geometry::rows_wait_ns;
using dev_geometry::rows_waits;
using dev_geometry::save_header_frames;
using dev_geometry::save_or_load_device;
using dev_geometry::scene_requested;
using dev_geometry::SceneShift;
using dev_geometry::screen_layer_widened;
using dev_geometry::soft_renderer;
using dev_geometry::spell_wings;
using dev_geometry::terrain_preview;
using dev_geometry::text_relaid_frames;
using dev_geometry::texture_generation;
using dev_geometry::ui_jump_watch;
using dev_geometry::update_title;
using dev_geometry::widen_backdrop;
using dev_geometry::widen_menu_backdrop;
using dev_geometry::widen_parchment;
using dev_geometry::world_dial_frames;
using dev_geometry::world_dial_state;
using dev_geometry::world_map_watch;

static bool scenes_wanted; // the window shows the 16:9 view (dev_geometry_set_scene_view)

namespace melonDS {
void NDS::SetIRQ(u32 cpu, u32 bit) {
    if (cpu || bit != 21) {
        dev_fail("unexpected geometry IRQ");
    }
    irq_level |= 1u << bit;
}

void NDS::ClearIRQ(u32 cpu, u32 bit) {
    if (cpu || bit != 21) {
        dev_fail("unexpected geometry IRQ clear");
    }
    irq_level &= ~(1u << bit);
}

void NDS::CheckDMAs(u32 cpu, u32 mode) {
    if (cpu || mode != 7) {
        dev_fail("unexpected geometry DMA request"); /* Scheduler samples FIFO level; never recurse into DMA here. */
    }
}

void NDS::GXFIFOStall() {
    fifo_stalled = true;
}

void NDS::GXFIFOUnstall() {
    fifo_stalled = false;
}

template <size_t N, unsigned Bits>
static bool refresh(u8 (&view)[N], NonStupidBitField<Bits>& dirty, void (*copy)(uint8_t*), uint64_t& generation,
                    u64& version) {
    uint64_t now = nds_vram_texture_generation();
    if (now == generation) {
        return false;
    }
    generation = now;
    static std::array<uint8_t, N> fresh{};
    copy(fresh.data());
    bool changed = false;
    for (size_t offset = 0; offset < N; offset += VRAMDirtyGranularity) {
        if (std::memcmp(view + offset, fresh.data() + offset, VRAMDirtyGranularity)) {
            std::memcpy(view + offset, fresh.data() + offset, VRAMDirtyGranularity);
            dirty[static_cast<unsigned>(offset / VRAMDirtyGranularity)] = true;
            changed = true;
        }
    }
    if (changed) {
        ++version;
    }
    return changed;
}

bool GPU::MakeVRAMFlat_TextureCoherent(NonStupidBitField<1024>& dirty) noexcept {
    if (FrozenTextureViews) {
        return false;
    }
    return refresh(VRAMFlat_Texture, dirty, nds_vram_copy_texture, texture_generation, TextureViewVersion);
}

bool GPU::MakeVRAMFlat_TexPalCoherent(NonStupidBitField<256>& dirty) noexcept {
    if (FrozenTextureViews) {
        return false;
    }
    return refresh(VRAMFlat_TexPal, dirty, nds_vram_copy_texpal, palette_generation, TexPalViewVersion);
}

namespace Platform {
struct Thread {
    std::thread worker;
    explicit Thread(std::function<void()> job) : worker(std::move(job)) {}
};
void Log(LogLevel level, const char* format, ...) {
    if (level < Warn) {
        return;
    }
    va_list args;
    va_start(args, format);
    std::vfprintf(stderr, format, args);
    va_end(args);
}

Thread* Thread_Create(std::function<void()> job) {
    return new Thread(std::move(job));
}

void Thread_Wait(Thread* thread) {
    if (thread && thread->worker.joinable()) {
        thread->worker.join();
    }
}

void Thread_Free(Thread* thread) {
    Thread_Wait(thread);
    delete thread;
}

Semaphore* Semaphore_Create() {
    return new Semaphore;
}

void Semaphore_Free(Semaphore* semaphore) {
    delete semaphore;
}

void Semaphore_Reset(Semaphore* semaphore) {
    std::lock_guard lock(semaphore->mutex);
    semaphore->count = 0;
}

void Semaphore_Wait(Semaphore* semaphore) {
    std::unique_lock lock(semaphore->mutex);
    semaphore->condition.wait(lock, [&] { return semaphore->count != 0; });
    --semaphore->count;
}

void Semaphore_Post(Semaphore* semaphore, int count) {
    if (count < 0) {
        dev_fail("invalid geometry semaphore count");
    }
    {
        std::lock_guard lock(semaphore->mutex);
        semaphore->count += static_cast<unsigned>(count);
    }
    semaphore->condition.notify_all();
}
}
}

// The first rows of the picture being drawn, with the map pieces at the upper edge in step (dev_top_edge.hpp).
static top_edge::TopRows top_rows;

// The picture without the game's windows, for a battle's Unit Info.
static dev_geometry::FieldRows field_rows;
static dev_geometry::FieldCheck field_check;

// The sharper picture for the window, when the player has asked for one.
static dev_geometry::FinePicture fine_picture;

// All are drawn beside the picture itself and read its pieces and textures.
static void wait_for_extra_drawings() {
    top_rows.wait();
    field_rows.wait();
    fine_picture.wait();
}

static void forget_extra_drawings() {
    top_rows.forget();
    field_rows.forget();
    field_check.forget();
    fine_picture.forget();
}

extern "C" int dev_geometry_enabled() {
    return 1;
}

extern "C" void dev_geometry_reset() {
    forget_extra_drawings();
    machine.reset();
    terrain_preview.reset();
    spell_wings.reset();
    background_strips.reset();
    list_again.reset();
    geometry_resume::shifted = false;
    geometry_resume::pending = 0;
    ui_jump_watch.forget();
    world_map_watch.forget();
    last_picture.count = 0;
    irq_level = 0;
    fifo_stalled = false;
    power = 0;
    texture_generation = palette_generation = UINT64_MAX;
    machine = std::make_unique<melonDS::NDS>();
    auto& gpu = device();
    gpu.Reset();
    gpu.SetRenderWidth(256);
    normal_width = 256;
    scene_requested = false;
    gpu.SetGuestWideProjection(false);
    // Render each 3D frame on one worker thread, started at VCount215 from the
    // same latched polygons and texture snapshot. The 2D compositor waits per
    // scanline for finished rows and VCount144 waits for the whole frame
    // before the next VBlank swap, so the pixels are those of inline rendering.
    static_cast<melonDS::SoftRenderer&>(gpu.GetCurrentRenderer()).SetThreaded(true, machine->GPU);
    gpu.NativeProjectionCache.enabled = false;
}

static void rows_report();
static void early_report();
static void presented_report();
extern "C" void dev_geometry_shutdown() {
    if (machine) {
        rows_report();
        early_report();
        presented_report();
        field_check.report();
    }
    forget_extra_drawings();
    machine.reset();
    irq_level = 0;
    fifo_stalled = false;
}

extern "C" int dev_geometry_address(unsigned cpu, uint32_t address) {
    return !cpu && ((address >= 0x04000060 && address < 0x04000064) || (address >= 0x04000320 && address < 0x040006a4));
}

static void access(uint32_t address, unsigned size) {
    if ((size != 1 && size != 2 && size != 4) || (address & (size - 1)) || !dev_geometry_address(0, address) ||
        !dev_geometry_address(0, address + size - 1)) {
        dev_fail("invalid geometry register access");
    }
}

// Geometry busy-read census (IVALICE_DEV_NATIVE_GXWAIT, dev_gxwait.h): counts
// why a GXSTAT read found the engine busy. It never changes the engine.
static unsigned gx_census, gx_last_class;
static unsigned long long gx_busy_reads[DEV_GXWAIT_CLASSES];
// Wait jump (IVALICE_DEV_NATIVE_WAIT_JUMP=1): a held poll step reuses its first busy
// GXSTAT read; count the reads it did not perform in that read's class.
extern "C" void dev_geometry_native_wait_repeat(unsigned long long reads) {
    if (gx_census) {
        gx_busy_reads[gx_last_class] += reads;
    }
}

extern "C" void dev_geometry_set_native_wait(unsigned mode) {
    gx_census = mode != 0;
    for (auto& count : gx_busy_reads) {
        count = 0;
    }
}

extern "C" void dev_geometry_native_wait_report() {
    if (!gx_census) {
        return;
    }
    std::fprintf(stderr, "DEV_NATIVE_GXWAIT_CENSUS busy_reads=flush:%llu,queued:%llu,latency:%llu,disabled:%llu\n",
                 gx_busy_reads[DEV_GXWAIT_FLUSH], gx_busy_reads[DEV_GXWAIT_QUEUED], gx_busy_reads[DEV_GXWAIT_LATENCY],
                 gx_busy_reads[DEV_GXWAIT_DISABLED]);
}

static void busy_census(melonDS::GPU3D& gpu) {
    if (!(gpu.GXStat & DEV_GXWAIT_BUSY)) {
        return;
    }
    gx_last_class = dev_gxwait_class(gpu.GeometryEnabled, gpu.FlushRequest != 0,
                                     !gpu.CmdFIFO.IsEmpty() || !gpu.CmdPIPE.IsEmpty() || !gpu.CmdStallQueue.IsEmpty());
    ++gx_busy_reads[gx_last_class];
}

// Can the GXFIFO IRQ level change before the next VBlank without a CPU write?
// Not while a swap is pending (the engine is frozen until VBlank) or while
// nothing is queued (the FIFO level cannot move).
extern "C" int dev_geometry_fifo_static() {
    if (!machine) {
        return 1;
    }
    auto& gpu = device();
    return gpu.FlushRequest != 0 || (gpu.CmdFIFO.IsEmpty() && gpu.CmdPIPE.IsEmpty() && gpu.CmdStallQueue.IsEmpty());
}

extern "C" uint32_t dev_geometry_read(uint32_t address, unsigned size) {
    access(address, size);
    auto& gpu = device();
    if (gx_census && address <= 0x04000603u && address + size > 0x04000603u) {
        busy_census(gpu);
    }
    if (address >= 0x04000630 && address + size <= 0x04000636) {
        uint32_t value = 0;
        for (unsigned i = 0; i < size; ++i) {
            value |= uint32_t{gpu.Read16((address + i) & ~1u) >> (((address + i) & 1u) * 8) & 255u} << (8 * i);
        }
        return value;
    }
    if (!((address >= 0x04000060 && address + size <= 0x04000064) ||
          (address >= 0x04000320 && address + size <= 0x04000324) ||
          (address >= 0x04000600 && address + size <= 0x04000608) ||
          (address >= 0x04000620 && address + size <= 0x04000630) ||
          (address >= 0x04000640 && address + size <= 0x040006a4))) {
        dev_fail("geometry write-only/register read unavailable");
    }
    uint32_t value = gpu.Read32(address & ~3u);
    return (value >> ((address & 3u) * 8)) & (size == 4 ? UINT32_MAX : (1u << (8 * size)) - 1u);
}

extern "C" void dev_geometry_write(uint32_t address, uint32_t value, unsigned size) {
    access(address, size);
    auto& gpu = device();
    if (address >= 0x04000060 && address < 0x04000064) {
        if (address >= 0x04000062) {
            return;
        }
        unsigned shift = (address & 3u) * 8;
        uint32_t mask = size == 4 ? UINT32_MAX : ((1u << (8 * size)) - 1u) << shift;
        uint32_t result = (gpu.Read16(0x04000060) & ~mask & ~0x3000u) | ((value << shift) & mask);
        gpu.Write16(0x04000060, static_cast<uint16_t>(result));
        return;
    }
    if (size == 1) {
        gpu.Write8(address, static_cast<uint8_t>(value));
    } else if (size == 2) {
        gpu.Write16(address, static_cast<uint16_t>(value));
    } else {
        gpu.Write32(address, value);
    }
}

extern "C" void dev_geometry_power(uint16_t value) {
    power = value;
    device().SetEnabled((value & 8) != 0, (value & 4) != 0);
}

extern "C" void dev_geometry_time(uint64_t cycles) {
    if (!machine) {
        return;
    }
    if (cycles < machine->ARM9Timestamp) {
        return;
    }
    machine->ARM9Timestamp = cycles;
    const DevFprofMark mark = dev_fprof_enter();
    device().Run();
    dev_fprof_leave(DEV_FPROF_GEOMETRY, mark);
}

// IVALICE_DEV_3D_WAIT=vblank (region code, docs/DEV_LOG_REGION_CODE_20261126.md; default 144 =
// unchanged): wait for the 3D worker's whole frame just before the VBlank swap (line 192)
// instead of at line 144. The worker reads only what VBlank (polygon list, latched render
// registers) and VCount215 (texture snapshot) write, and the 2D lines 144..191 still wait in
// GetLine for each finished row, so pixels are the same; the game thread overlaps 48 more
// lines of its own work with the worker. No guest-visible state depends on the wait.
static bool waits_at_vblank() {
    static const int mode = [] {
        const char* text = std::getenv("IVALICE_DEV_3D_WAIT");
        if (!text || !*text || !std::strcmp(text, "144")) {
            return 0;
        }
        if (!std::strcmp(text, "vblank")) {
            return 1;
        }
        dev_fail("IVALICE_DEV_3D_WAIT must be 144 or vblank");
        return 0;
    }();
    return mode != 0;
}

// IVALICE_DEV_3D_ROWS=worker|check (gx rows, docs/DEV_LOG_GX_ROWS_20261126.md; default
// `submit` = unchanged): the staged 2D renderer (tools/prepare_dev_video_source.py) no longer
// copies a line's 3D row on the game thread at submit. dev_geometry_line_defer latches, at
// submit and in line order, exactly what GPU3D::GetLine reads from guest-written state (the
// RENDER X scroll and AbortFrame); the thread that later renders the 2D line calls
// dev_geometry_line_fetch, which waits until the 3D worker has finished that row
// (RenderedScanlines > y, the same condition SoftRenderer::GetLine waits for) without consuming
// scanline-semaphore tokens and scrolls it into the line job's own buffer instead of the shared
// GPU3D::ScrolledLine. Finished rows are not written again until the next 3D frame starts at
// VCount215 (or a line-0 restart), and every 2D line job is drained at line 192 first, so the
// pixels are those of the copy at submit. `check` also keeps every fetched row and compares it
// at line 192 with the finished frame's row.
static int deferred_rows_mode() {
    static const int mode = [] {
        const char* text = std::getenv("IVALICE_DEV_3D_ROWS");
        if (!text || !*text || !std::strcmp(text, "submit")) {
            return 0;
        }
        if (!std::strcmp(text, "worker")) {
            return 1;
        }
        if (!std::strcmp(text, "check")) {
            return 2;
        }
        dev_fail("IVALICE_DEV_3D_ROWS must be submit, worker or check");
        return 0;
    }();
    return mode;
}

static std::array<std::array<uint32_t, 256>, 192> rows_copy;
static std::array<uint32_t, 192> rows_token;
static unsigned long long rows_checked, rows_direct, rows_frames;
static constexpr uint32_t ROW_DEFERRED = 0x80000000u, ROW_ABORTED = 0x10000u;
extern "C" void dev_geometry_rows_wait(unsigned long long* waits, unsigned long long* nanoseconds) {
    *waits = rows_waits.load(std::memory_order_relaxed);
    *nanoseconds = rows_wait_ns.load(std::memory_order_relaxed);
}

// GPU3D::GetLine's RENDER X scroll at the fixed 256-pixel width, into a caller-owned row.
static void scrolled_row(const uint32_t* raw, uint32_t token, uint32_t* out) {
    if (token & ROW_ABORTED) {
        std::fill_n(out, 256, 0u);
        return;
    }
    const int first_column = static_cast<int>(token & 0x1ffu);
    if (!first_column) {
        std::copy_n(raw, 256, out);
        return;
    }
    if (first_column & 0x100) {
        const int shift = std::min(512 - first_column, 256);
        std::fill_n(out, shift, 0u);
        std::copy_n(raw, 256 - shift, out + shift);
    } else {
        std::copy_n(raw + first_column, 256 - first_column, out);
        std::fill_n(out + (256 - first_column), first_column, 0u);
    }
}

extern "C" int dev_geometry_rows_deferred() {
    return deferred_rows_mode() != 0;
}

extern "C" uint32_t dev_geometry_line_defer(int y) {
    // Widescreen (IVALICE_DEV_WIDE): rows stay copied at submit, where the wide row is captured too.
    if (!deferred_rows_mode() || device().GetRenderWidth() != 256u) {
        return 0;
    }
    if (y < 0 || y >= 192) {
        dev_fail("invalid geometry scanline");
    }
    auto& gpu = device();
    return ROW_DEFERRED | (gpu.AbortFrame ? ROW_ABORTED : 0u) | gpu.GetRenderXPos();
}

extern "C" void dev_geometry_line_fetch(int y, uint32_t token, uint32_t* out) {
    if (!(token & ROW_DEFERRED) || y < 0 || y >= 192) {
        dev_fail("invalid deferred 3D row");
    }
    scrolled_row((token & ROW_ABORTED) ? nullptr : finished_row(soft_renderer(), y), token, out);
    if (deferred_rows_mode() == 2) {
        std::copy_n(out, 256, rows_copy[static_cast<unsigned>(y)].data());
        rows_token[static_cast<unsigned>(y)] = token;
    }
}

// Line 192, after every 2D line job of the frame has been drained.
static void rows_check() {
    if (deferred_rows_mode() != 2) {
        return;
    }
    auto& soft = soft_renderer();
    std::array<uint32_t, 256> expected;
    for (int y = 0; y < 192; ++y) {
        const uint32_t token = rows_token[static_cast<unsigned>(y)];
        if (!token) {
            continue;
        }
        // Where the latched state still matches, compare with melonDS's own GetLine (no wait
        // and no token now; its shared scratch row is free once the 2D jobs are drained).
        auto& gpu = device();
        if (!(token & ROW_ABORTED) && !gpu.AbortFrame && (token & 0x1ffu) == gpu.GetRenderXPos()) {
            std::copy_n(gpu.GetLine(y), 256, expected.data());
            ++rows_direct;
        } else {
            scrolled_row((token & ROW_ABORTED) ? nullptr : finished_row(soft, y), token, expected.data());
        }
        if (expected != rows_copy[static_cast<unsigned>(y)]) {
            std::fprintf(stderr, "DEV_3D_ROWS_CHECK mismatch frame=%llu row=%d\n", rows_frames, y);
            dev_fail("deferred 3D row differs from the finished row");
        }
        rows_token[static_cast<unsigned>(y)] = 0;
        ++rows_checked;
    }
    ++rows_frames;
}

static void rows_report() {
    if (deferred_rows_mode() == 2) {
        std::fprintf(stderr, "DEV_3D_ROWS_CHECK rows=%llu against_getline=%llu frames=%llu mismatches=0\n",
                     rows_checked, rows_direct, rows_frames);
    }
}

// IVALICE_DEV_3D_START=192 (gx rows; default 215 = unchanged): start the 3D worker's next frame right after the VBlank
// swap at line 192 instead of at VCount215, 23 lines earlier. Everything the render reads is latched by VBlank (polygon
// list, render registers, tables) except the texture/palette snapshot that VCount215 takes. That snapshot changes only
// when nds_vram_texture_generation moves (VRAMCNT remap, capture write, reset): at line 215 an unchanged generation
// means VCount215 would have taken exactly the same snapshot, so the early frame stands; otherwise the early frame is
// finished and discarded and VCount215 renders the frame again as before. A moved generation with the same texture and
// palette bytes as the early snapshot also keeps the early frame: VCount215's refresh would then change no byte of the
// flat views (it compares content), so it would render from the same snapshot; only the remembered generation is
// advanced, as that refresh would do. The previous frame is complete at 192 (VCount144 waited at 144 or just before
// VBlank) and every 2D line job of it has been drained, so its rows are no longer read.
static int early_3d_start() {
    static const int mode = [] {
        const char* text = std::getenv("IVALICE_DEV_3D_START");
        if (!text || !*text || !std::strcmp(text, "215")) {
            return 0;
        }
        if (!std::strcmp(text, "192")) {
            return 1;
        }
        if (!std::strcmp(text, "check")) {
            return 2;
        }
        dev_fail("IVALICE_DEV_3D_START must be 215, 192 or check");
        return 0;
    }();
    return mode;
}

// Read-only: the 3D worker may be reading the flat views; this only compares them.
static bool snapshot_bytes_unchanged() {
    auto& gpu = machine->GPU;
    static std::array<uint8_t, sizeof gpu.VRAMFlat_Texture> texture;
    static std::array<uint8_t, sizeof gpu.VRAMFlat_TexPal> palette;
    nds_vram_copy_texture(texture.data());
    if (std::memcmp(texture.data(), gpu.VRAMFlat_Texture, texture.size())) {
        return false;
    }
    nds_vram_copy_texpal(palette.data());
    return !std::memcmp(palette.data(), gpu.VRAMFlat_TexPal, palette.size());
}

static unsigned long long early_checked;
static std::array<std::array<uint32_t, 256>, 192> early_rows;
// `check` (192 start plus this): every kept early frame is finished and kept aside, VCount215
// then renders the frame again exactly as the default does, and its 192 rows must equal the
// early frame's. The re-render compares the whole texture and palette content again (as if
// the generation had moved), so a snapshot that is not byte-equal would show up here too.
// The extra RenderDone token the check consumes is given back.
static void early_check(melonDS::GPU3D& gpu) {
    auto& soft = soft_renderer();
    gpu.VCount144(machine->GPU);
    for (int y = 0; y < 192; ++y) {
        std::copy_n(soft.GetLine(y), 256, early_rows[static_cast<unsigned>(y)].data());
    }
    texture_generation = palette_generation = UINT64_MAX;
    render_3d_frame(gpu, machine->GPU);
    melonDS::Platform::Semaphore* const done = soft.*dev_rows_member(DevRowsRenderDone{});
    melonDS::Platform::Semaphore_Wait(done);
    for (int y = 0; y < 192; ++y) {
        if (!std::equal(early_rows[static_cast<unsigned>(y)].begin(), early_rows[static_cast<unsigned>(y)].end(),
                        soft.GetLine(y))) {
            std::fprintf(stderr, "DEV_3D_START_CHECK mismatch frame=%llu row=%d\n", early_frames, y);
            dev_fail("early 3D frame differs from the VCount215 frame");
        }
    }
    melonDS::Platform::Semaphore_Post(done, 1);
    ++early_checked;
}

static void early_report() {
    if (early_3d_start()) {
        std::fprintf(stderr,
                     "DEV_3D_START early=%llu kept=%llu (same_bytes=%llu) rerendered=%llu checked=%llu mismatches=0\n",
                     early_frames, early_kept, early_same, early_rerendered, early_checked);
    }
}

// Diagnostic (IVALICE_DEV_POLY_DUMP=frame[,frame...]): the polygon list swapped
// in at that frame's VBlank (the next picture), one line per polygon.
static void dump_pieces() {
    is_dumping_pieces = false;
    static std::array<uint64_t, 8> frames{};
    static int count = -1;
    if (count < 0) {
        count = 0;
        const char* text = std::getenv("IVALICE_DEV_POLY_DUMP");
        while (text && *text && count < 8) {
            char* end;
            frames[static_cast<size_t>(count++)] = std::strtoull(text, &end, 10);
            text = *end == ',' ? end + 1 : end;
            if (end == text && *end != ',') {
                break;
            }
        }
    }
    if (!count) {
        return;
    }
    const uint64_t frame = dev_video_frames();
    if (std::find(frames.begin(), frames.begin() + count, frame) == frames.begin() + count) {
        return;
    }
    auto& gpu = device();
    is_dumping_pieces = true;
    std::fprintf(stderr, "DEV_POLY_DUMP frame=%llu polygons=%u\n", static_cast<unsigned long long>(frame),
                 gpu.RenderNumPolygons);
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        const melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        std::fprintf(stderr, "DEV_POLY %u attr=%08x tex=%08x pal=%04x n=%u tr=%d persp=%d wbuf=%d deg=%d", i,
                     piece->Attr, piece->TexParam, piece->TexPalette, piece->NumVertices, piece->Translucent ? 1 : 0,
                     piece->PerspectiveProjection ? 1 : 0, piece->WBuffer ? 1 : 0, piece->Degenerate ? 1 : 0);
        for (unsigned corner = 0; corner < piece->NumVertices && corner < 10; ++corner) {
            std::fprintf(stderr, " (%d,%d z%d w%d)", piece->Vertices[corner]->FinalPosition[0],
                         piece->Vertices[corner]->FinalPosition[1], piece->FinalZ[corner], piece->FinalW[corner]);
        }
        std::fprintf(stderr, "\n");
        // Second line: each vertex's final colour (6-bit r,g,b x 512) and texture coordinates (1/16 texel).
        std::fprintf(stderr, "DEV_POLY_VTX %u", i);
        for (unsigned corner = 0; corner < piece->NumVertices && corner < 10; ++corner) {
            const melonDS::Vertex* vertex = piece->Vertices[corner];
            std::fprintf(stderr, " (c%d/%d/%d t%d/%d)", vertex->FinalColor[0], vertex->FinalColor[1],
                         vertex->FinalColor[2], vertex->TexCoords[0], vertex->TexCoords[1]);
        }
        std::fprintf(stderr, "\n");
    }
}

extern "C" int dev_geometry_shifted_dial(void) {
    return world_dial_state;
}

extern "C" int dev_geometry_area_panel_top(void) {
    return area_panel_top;
}

extern "C" unsigned dev_geometry_stage_cards() {
    auto& gpu = device();
    unsigned count = 0;
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        const melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (piece->Degenerate || !piece->NumVertices) {
            continue;
        }
        int32_t depth = INT32_MAX;
        int x0 = INT32_MAX, x1 = INT32_MIN;
        for (unsigned corner = 0; corner < piece->NumVertices; ++corner) {
            depth = std::min(depth, piece->FinalZ[corner]);
            x0 = std::min(x0, piece->Vertices[corner]->FinalPosition[0]);
            x1 = std::max(x1, piece->Vertices[corner]->FinalPosition[0]);
        }
        count += depth < 3000000 && x1 - x0 >= 64;
    }
    return count;
}

extern "C" unsigned dev_geometry_wide_scene() {
    constexpr int32_t world_depth = 13700000; // battle terrain >= ~13.7M; screen cards and the area map are nearer
    auto& gpu = device();
    unsigned count = 0;
    const int extra = static_cast<int>(gpu.GetRenderWidth() - 256u) / 2;
    dev_ui::WorldMapLayers map;
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        const melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (piece->Degenerate || !piece->NumVertices) {
            continue;
        }
        int32_t depth = INT32_MAX;
        for (unsigned corner = 0; corner < piece->NumVertices; ++corner) {
            depth = std::min(depth, piece->FinalZ[corner]);
        }
        count += depth >= world_depth && depth < backdrop_depth;
        if (!count && extra > 0 && piece->TexParam == 0x2ee00000u && piece->NumVertices == 4 &&
            !piece->PerspectiveProjection) {
            int texture_left = INT32_MAX, texture_right = INT32_MIN;
            for (unsigned corner = 0; corner < 4; ++corner) {
                const int column = piece->Vertices[corner]->TexCoords[0];
                texture_left = std::min(texture_left, column);
                texture_right = std::max(texture_right, column);
            }
            if (map.observe(dev_ui::world_map_layer(card_of(piece, extra), depth, piece->TexParam, texture_left,
                                                    texture_right, extra),
                            depth, piece->TexPalette, texture_left, texture_right, extra)) {
                return 1;
            }
        }
    }
    uint32_t texture = 0, palette = 0;
    if (count) {
        return count;
    }
    return (menu_seen || find_map_frame(gpu, texture, palette) || (extra > 0 && has_menu_backdrop(gpu, extra))) ? 1u
                                                                                                                : 0u;
}

extern "C" int dev_geometry_backdrop_enabled() {
    return is_backdrop_wanted() || spell_wings.enabled();
}

extern "C" int dev_geometry_wide_effect_active() {
    return spell_wings.active();
}

extern "C" int dev_geometry_screen_layer_active() {
    return screen_layer_widened;
}

extern "C" void dev_geometry_backdrop_ids(uint64_t* opaque, uint64_t* translucent, uint32_t* clear_id) {
    *opaque = backdrop_ids[0];
    *translucent = backdrop_ids[1];
    *clear_id = backdrop_clear_id;
    spell_wings.coverage_ids(*opaque, *translucent);
}

extern "C" void dev_geometry_backdrop_report() {
    terrain_preview.report();
    if (spell_wings.enabled()) {
        std::fprintf(stderr, "DEV_WIDE_EFFECTS paired_frames=%llu\n", spell_wings.widened_frames());
    }
    if (backdrop_mode > 0) {
        std::fprintf(stderr, "DEV_WIDE_BACKDROP widened=%llu refused=%llu\n", backdrop_widened, backdrop_refused);
    }
    if (background_strips.sky_pictures || background_strips.cloud_pictures || background_strips.other_pictures) {
        std::fprintf(stderr, "DEV_WIDE_BACKGROUND sky=%llu clouds=%llu other=%llu\n", background_strips.sky_pictures,
                     background_strips.cloud_pictures, background_strips.other_pictures);
    }
    if (parchment_frames) {
        std::fprintf(stderr, "DEV_WIDE_MENU_FILL frames=%u\n", parchment_frames);
    }
    if (overworld_frames) {
        std::fprintf(stderr, "DEV_WIDE_OVERWORLD frames=%u\n", overworld_frames);
    }
    if (world_dial_frames) {
        std::fprintf(stderr, "DEV_WIDE_WORLD_DIAL frames=%u\n", world_dial_frames);
    }
    if (area_panel_frames) {
        std::fprintf(stderr, "DEV_WIDE_AREA_PANEL frames=%u\n", area_panel_frames);
    }
    if (config_frames) {
        std::fprintf(stderr, "DEV_WIDE_CONFIG frames=%u\n", config_frames);
    }
    if (text_relaid_frames) {
        std::fprintf(stderr, "DEV_WIDE_TEXT_RELAID frames=%u\n", text_relaid_frames);
    }
    if (save_header_frames) {
        std::fprintf(stderr, "DEV_WIDE_SAVE_HEADER frames=%u\n", save_header_frames);
    }
}

static const uint8_t* guest_ram; // read-only main RAM: the window list and the big world map's page

// ---- widescreen battle HUD shift (see dev_geometry.h) ----
using geometry_resume::ui_shift;
// The race pages of the intro (dev_race_pages.hpp). Like the cards at the edges they are moved in the list of pieces,
// so only in the 16:9 picture.
static race_pages::Layout<melonDS::Polygon, melonDS::Vertex> race_page_layout;
struct RacePageReport {
    uint64_t pictures = 0;
    uint64_t first_picture = 0;
    uint64_t last_picture = 0;
};
static RacePageReport race_page_report;

static bool lay_out_race_page() {
    auto& gpu = device();
    const int side_width = (static_cast<int>(gpu.GetRenderWidth()) - race_pages::ds_width) / 2;
    const bool is_wide = ui_shift && static_cast<int>(ui_shift) == side_width;
    if (!is_wide || !race_page_layout.apply(gpu.RenderPolygonRAM, gpu.RenderNumPolygons, side_width, is_letter)) {
        return false;
    }
    race_page_report.last_picture = dev_video_frames();
    if (race_page_report.pictures == 0) {
        race_page_report.first_picture = race_page_report.last_picture;
    }
    ++race_page_report.pictures;
    return true;
}

static void print_race_page_report() {
    if (race_page_report.pictures == 0) {
        return;
    }
    std::fprintf(stderr, "DEV_RACE_PAGES pictures=%llu first=%llu last=%llu\n",
                 static_cast<unsigned long long>(race_page_report.pictures),
                 static_cast<unsigned long long>(race_page_report.first_picture),
                 static_cast<unsigned long long>(race_page_report.last_picture));
}

extern "C" void dev_geometry_set_ui_shift(unsigned extra) {
    ui_shift = extra;
}

extern "C" void dev_geometry_set_guest_ram(const uint8_t* main_ram) {
    guest_ram = main_ram;
}

extern "C" void dev_geometry_set_presented_ui(int request) {
    const int mode = scene_room::mode_of(request);
    const bool is_known = (mode >= 1 && mode <= 3) || mode == dev_bare_scene_mode || mode == dev_battle_unit_mode;
    presented_ui_mode = is_known ? mode : 0;
    presented_room = mode == 1 ? scene_room::room_of(request) : scene_room::Room{};
    geometry_resume::page_request = scene_room::pack(presented_ui_mode, presented_room);
}

extern "C" int dev_geometry_presented_mode(void) {
    return scene_room::pack(presented_rows_mode, presented_rows_room);
}

extern "C" void dev_geometry_set_full_pictures(int on) {
    are_full_pictures_wanted = on != 0;
}

const roster_floor::Pieces& dev_geometry_roster_floor() {
    return floor_pieces;
}

extern "C" void dev_geometry_set_page_under_help(int x, int y, int columns, int rows) {
    help_window = {x, y, columns, rows};
}

extern "C" const uint32_t* dev_geometry_page_under_help_line(int y) {
    if (!has_rows_under_help || y < 0 || y >= 192) {
        return nullptr;
    }
    return rows_under_help.data() + static_cast<size_t>(y) * 256u;
}

static void presented_report() {
    print_race_page_report();

    report_page_under_help();
    if (full_pictures_drawn) {
        std::fprintf(stderr, "DEV_FULL_PICTURE frames=%llu\n", static_cast<unsigned long long>(full_pictures_drawn));
    }
    if (presented_frames) {
        std::fprintf(stderr, "DEV_PRESENTED_UI frames=%llu pieces=%llu\n",
                     static_cast<unsigned long long>(presented_frames),
                     static_cast<unsigned long long>(presented_pieces));
    }
}

extern "C" unsigned dev_geometry_ui_groups(const DevUiGroup** groups) {
    if (groups) {
        *groups = moved_groups.data();
    }
    return moved_group_count;
}

// ---- a summon over both DS screens (dev_two_screen_scene.hpp): drawn in the width of the whole scene ----
// Right after the swap: the list just taken over was made for the old width, so its middle moves to the new one. The
// DS's own columns stay exactly what they were. The game has faded both screens when this happens.
static void change_picture_width(melonDS::GPU3D& gpu, unsigned width) {
    static std::vector<melonDS::Polygon*> list;
    const int middle_moves = (static_cast<int>(width) - static_cast<int>(gpu.GetRenderWidth())) / 2;
    if (list_again.is_kept()) {
        list.assign(gpu.RenderPolygonRAM.begin(), gpu.RenderPolygonRAM.begin() + gpu.RenderNumPolygons);
        SceneShift::move(list, middle_moves, 0);
        list_again.moved_as_a_whole(gpu.RenderPolygonRAM.data(), gpu.RenderNumPolygons);
    }
    gpu.SetRenderWidth(width);
    gpu.RenderFrameIdentical = false; // the last picture has the other width
}

// Nothing of the battle's and the menus' 16:9 layout touches a scene: its pieces stay where the game puts them, and
// only the flat layers go on to the new edges.
static void lay_out_scene(melonDS::GPU3D& gpu) {
    dev_wide_clip::surroundings = {};
    full_picture_print = 0;
    backdrop_ids[0] = backdrop_ids[1] = 0;
    screen_layer_widened = false;
    menu_seen = false;
    menu_backdrop_count = 0;
    forget_layout();
    last_picture.count = 0;
    spell_wings.install_scene(gpu);
}

static void lay_out_normal_picture(melonDS::GPU3D& gpu, bool swapped) {
    terrain_preview.install(gpu, swapped, dev_video_frames());
    dump_pieces();
    look_beyond_the_view(gpu);
    find_full_picture(gpu, machine->GPU);
    update_title(gpu);
    widen_backdrop(gpu, spell_wings);
    if (is_backdrop_wanted()) {
        background_strips.install(gpu, guest_ram, swapped, [](const melonDS::Polygon& layer, int side) {
            return spell_wings.enabled() && dev_wide_effect::SpellWings::is_layer(layer, side);
        });
    }
    menu_seen = false;
    menu_backdrop_count = 0;
    // The menu backdrop is stretched every frame (like the battle backdrop) so the
    // width gate sees covered strips; the menu frame only moves with the 16:9 view.
    if (is_backdrop_wanted() && device().GetRenderWidth() > 256u) {
        const int extra = static_cast<int>(device().GetRenderWidth() - 256u) / 2;
        widen_menu_backdrop(gpu, extra);
        uint32_t texture = 0, palette = 0;
        if (find_map_frame(gpu, texture, palette)) {
            menu_seen = true;
            widen_parchment(gpu, extra);
        }
    }
    dev_geometry::hide_ui();
    if (!full_picture_print && !lay_out_race_page()) {
        lay_out_displays(gpu, ui_shift, guest_ram, !spell_wings.active());
    } else { // its pieces lie at the old edges but belong to the picture, or a race page has placed them all
        forget_layout();
        last_picture.count = 0;
    }
    if (spell_wings.enabled()) {
        spell_wings.install(gpu, dev_video_wide_effect_visible() != 0);
    }
}

// The second drawings of a picture that our pages ask for. A scene has no page over it.
static void render_extra_pictures(melonDS::GPU3D& gpu) {
    if (is_scene_drawn()) {
        presented_valid = false;
        presented_rows_mode = 0;
        has_rows_under_help = false;
        field_rows.forget();
        return;
    }
    render_presentation(gpu, machine->GPU, field_rows);
    render_page_under_help(gpu, machine->GPU);
}

// The list for the sharper picture: the same pieces as in the DS-sized one that the window shows.
static void take_fine_picture(melonDS::GPU3D& gpu) {
    const int mode = presented_rows_mode;
    const bool has_other_list = mode == dev_full_picture_mode || mode == dev_bare_scene_mode;
    if (!fine_picture.is_wanted() || is_scene_drawn() || has_other_list || gpu.GetRenderWidth() != normal_width) {
        fine_picture.drop_unfinished();
        return;
    }
    std::optional<dev_geometry::ListWithoutWindows> shown_list;
    if (field_rows.has_picture(normal_width)) {
        shown_list.emplace(gpu);
    }
    fine_picture.take(machine->GPU, normal_width);
}

// Call it right after the picture itself has been started: the texture memory is then the one that belongs to it.
static void start_extra_drawings(const melonDS::GPU3D& gpu) {
    field_rows.start(machine->GPU);
    fine_picture.start(machine->GPU);
    field_check.start(machine->GPU, field_rows.has_picture(gpu.GetRenderWidth()));
    const bool is_ordinary_picture = !is_scene_drawn() && !full_picture_print && presented_rows_mode == 0;
    if (normal_width > 256u && is_ordinary_picture && gpu.RenderingEnabled && !gpu.AbortFrame) {
        top_rows.start(machine->GPU, gpu.GetRenderWidth());
    } else {
        top_rows.forget();
    }
}

extern "C" const uint32_t* dev_geometry_top_rows_in_step(unsigned width, unsigned* rows) {
    return top_rows.finish(width, rows);
}

// Temporary pieces belong to one picture. Restore the game's list before VBlank can reuse it.
static void swap_and_lay_out_picture(melonDS::GPU3D& gpu) {
    if (spell_wings.enabled()) {
        spell_wings.restore(gpu);
    }
    if (added_piece_count) {
        gpu.RenderNumPolygons = first_added_piece;
        added_piece_count = 0;
    }
    band_undo.restore();
    background_strips.restore(gpu);
    terrain_preview.restore(gpu);

    // VBlank consumes the flush request. Keep the swap and display flags from before the call.
    const bool swapped = gpu.FlushRequest != 0;
    const bool is_new_list = swapped && gpu.GeometryEnabled;
    const bool is_shown = gpu.RenderingEnabled;
    gpu.VBlank();
    list_again.swapped(gpu.RenderPolygonRAM.data(), gpu.RenderNumPolygons, is_new_list, is_shown, last_picture);

    const unsigned width = scene_requested ? static_cast<unsigned>(picture_width::widest) : normal_width;
    if (gpu.GetRenderWidth() != width) {
        change_picture_width(gpu, width);
    }
    geometry_resume::shifted =
        !is_scene_drawn() && list_again.is_kept() && ui_shift && ui_shift == (width - 256u) / 2u;
    if (is_scene_drawn()) {
        dump_pieces();
        lay_out_scene(gpu);
    } else {
        lay_out_normal_picture(gpu, swapped);
    }
}

// A state is saved after line 192 has started the next picture. The game's rows of it are in the state, but not the
// second drawing behind our page. So after a load that picture is drawn again at line 215, with its page.
static bool lacks_loaded_page;

static bool must_redraw_loaded_page() {
    const bool must_redraw = lacks_loaded_page && presented_ui_mode;
    lacks_loaded_page = false;
    if (must_redraw) {
        presented_frame_room = presented_room;
    }
    return must_redraw;
}

static void begin_vblank(melonDS::GPU3D& gpu) {
    wait_for_extra_drawings();
    field_check.finish(machine->GPU);
    if (waits_at_vblank()) {
        gpu.VCount144(machine->GPU);
    }
    rows_check();
    fine_picture.finish(dev_geometry_wide_line);
    fine_picture.read_request();
    presented_frame_room = presented_room;
    lacks_loaded_page = false;
    swap_and_lay_out_picture(gpu);
    if (early_3d_start()) {
        render_extra_pictures(gpu);
        take_fine_picture(gpu);
        render_3d_frame(gpu, machine->GPU);
        start_extra_drawings(gpu);
        early_started = true;
        ++early_frames;
    } else {
        presented_valid = false;
        presented_rows_mode = 0;
        field_rows.forget();
    }
}

// A remap can change the generation without changing the texture or palette bytes.
static bool keep_early_picture(melonDS::GPU3D& gpu) {
    early_started = false;
    const bool needs_page = must_redraw_loaded_page();
    const uint64_t generation = nds_vram_texture_generation();
    bool can_keep = machine->GPU.FrozenTextureViews ||
                    (generation == texture_generation && generation == palette_generation);
    if (!can_keep && snapshot_bytes_unchanged()) {
        palette_generation = generation;
        texture_generation = generation;
        can_keep = true;
        ++early_same;
    }
    if (can_keep && !needs_page) {
        ++early_kept;
        constexpr int check_mode = 2; // IVALICE_DEV_3D_START=check in early_3d_start()
        if (early_3d_start() == check_mode) {
            early_check(gpu);
        }
        return true;
    }
    field_rows.forget(); // ends soon: nobody will see these
    fine_picture.drop_unfinished();
    gpu.VCount144(machine->GPU); // let the early frame finish before replacing it
    top_rows.wait();
    ++early_rerendered;
    return false;
}

static void render_at_line_215(melonDS::GPU3D& gpu) {
    if (early_started && keep_early_picture(gpu)) {
        return;
    }
    if (!is_scene_drawn()) {
        if (!machine->GPU.FrozenTextureViews) {
            lay_out_text_again(gpu, overworld, !spell_wings.active());
        }
        if (!full_picture_print) {
            find_full_picture(gpu, machine->GPU);
            update_title(gpu);
        }
    }
    render_extra_pictures(gpu);
    take_fine_picture(gpu);
    render_3d_frame(gpu, machine->GPU);
    start_extra_drawings(gpu);
}

extern "C" void dev_geometry_raster(unsigned y) {
    // dev_video_time calls at the two renderer events and the start of vertical blanking.
    constexpr unsigned wait_line = 144;
    constexpr unsigned vblank_line = 192;
    constexpr unsigned render_line = 215;
    auto& gpu = device();
    if (y == wait_line) {
        if (!waits_at_vblank()) {
            gpu.VCount144(machine->GPU);
        }
    } else if (y == vblank_line) {
        begin_vblank(gpu);
    } else if (y == render_line) {
        render_at_line_215(gpu);
    }
}

// Equipment Help keeps a clean roster while the renderer catches up. Locate its selection
// crystal on the restored list, before the window moves any pieces.
static void restore_help_crystal(const melonDS::GPU3D& gpu, int side_columns) {
    auto& background = job_resume::transition.background;
    if (background.under_help.empty()) {
        return;
    }
    constexpr unsigned lower_screen = 1;
    const auto* lower = dev_video_presented_screen(lower_screen);
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        const auto* piece = gpu.RenderPolygonRAM[i];
        if (piece && !piece->Degenerate && piece->NumVertices &&
            dev_geometry::nearest_depth(*piece) < dev_geometry::ui_layer_depth) {
            background.observe_pointer(card_of(piece, side_columns), piece->TexParam, lower);
        }
    }
}

std::vector<uint32_t> dev_geometry_save_cards() {
    const dev_ui::LastPicture* before = list_again.memory_before();
    if (!before || before->count <= 0) {
        return {};
    }
    constexpr size_t card_words = page_resume::words_in<dev_ui::RememberedCard>;
    std::vector<uint32_t> words(static_cast<size_t>(before->count) * card_words);
    std::memcpy(words.data(), before->cards.data(), words.size() * sizeof(uint32_t));
    return words;
}

static void load_cards(const std::vector<uint32_t>& words) {
    constexpr size_t card_words = page_resume::words_in<dev_ui::RememberedCard>;
    static_assert(card_words * sizeof(uint32_t) == sizeof(dev_ui::RememberedCard));
    static_assert(std::is_trivially_copyable_v<dev_ui::RememberedCard>);
    const size_t count = words.size() / card_words;
    if (words.size() % card_words != 0 || count > last_picture.cards.size()) {
        return;
    }
    if (count) {
        std::memcpy(static_cast<void*>(last_picture.cards.data()), words.data(), words.size() * sizeof(uint32_t));
    }
    last_picture.count = static_cast<int>(count);
}

// A texture change can replace the finished rows at line 215. The saved list has the game's
// coordinates, so remember them before placing it again, just as for a picture without a swap.
static void restore_hud() {
    const uint32_t flags = geometry_resume::pending;
    geometry_resume::pending = 0;
    geometry_resume::shifted = false;
    if (!(flags & geometry_resume::present) || is_scene_drawn() || normal_width <= 256u) {
        return;
    }
    const unsigned extra = (normal_width - 256u) / 2u;
    forget_layout();
    const bool shifted = (flags & geometry_resume::placed) != 0;
    // The saved polygon list has its original edges. The Jobs floor and the scene behind a page need their side tiles
    // again even though this picture has no shifted battle controls.
    lacks_loaded_page = dev_video_restored_request() != 0;
    const bool has_floor = dev_video_restored_floor().any() || job_resume::transition.has_roster_picture();
    if (shifted || lacks_loaded_page || has_floor) {
        auto& gpu = device();
        if (shifted) {
            load_cards(geometry_resume::cards);
        }
        restore_help_crystal(gpu, static_cast<int>(extra));
        list_again.swapped(gpu.RenderPolygonRAM.data(), gpu.RenderNumPolygons, false, gpu.RenderingEnabled,
                           last_picture);
        ui_shift = shifted ? extra : 0u;
        lay_out_normal_picture(gpu, false);
        geometry_resume::shifted = shifted;
    }
    ui_shift = (flags & geometry_resume::requested) ? extra : 0u;
}

extern "C" void dev_geometry_snapshot(DevSnap* snap) {
    wait_for_extra_drawings();
    save_or_load_device(snap);
    if (!dev_snap_saving(snap)) {
        forget_extra_drawings();
        presented_valid = false; // it shows the scene before the load
        presented_rows_mode = 0;
        lacks_loaded_page = false;
        floor_pieces = dev_video_restored_floor(); // stays until a picture is drawn: the game may stand still
        restore_hud();
    }
}

extern "C" void dev_geometry_frame() {
    auto& gpu = device();
    if (gpu.AbortFrame) {
        gpu.RestartFrame(machine->GPU);
        gpu.AbortFrame = false;
    }
}

// Widescreen: the vendored renderer renders RenderWidth pixels (its own
// presentation-side "enhanced full viewport" path); the guest keeps the middle 256.
static unsigned centre_offset() {
    return (device().GetRenderWidth() - 256u) / 2u;
}

extern "C" const uint32_t* dev_geometry_line(int y) {
    if (y < 0 || y >= 192) {
        dev_fail("invalid geometry scanline");
    }
    return device().GetLine(y) + centre_offset();
}

extern "C" const uint32_t* dev_geometry_attributes(int y) {
    const uint32_t* row = device().GetAttrLine(y);
    return row ? row + centre_offset() : nullptr;
}

extern "C" void dev_geometry_set_width(unsigned width) {
    device().SetRenderWidth(width);
    normal_width = device().GetRenderWidth();
}

extern "C" unsigned dev_geometry_width() {
    return machine ? normal_width : 256u;
}

extern "C" void dev_geometry_set_scene(int on) {
    scene_requested = on != 0;
}

extern "C" int dev_geometry_shows_scenes() {
    static const bool is_asked_for = [] { // for runs without a window
        const char* text = std::getenv("IVALICE_DEV_WIDE_SCENES");
        return text && text[0] == '1' && !text[1];
    }();
    return (scenes_wanted || is_asked_for) && normal_width > 256u && spell_wings.enabled();
}

extern "C" void dev_geometry_set_scene_view(int on) {
    scenes_wanted = on != 0;
}

extern "C" const uint32_t* dev_geometry_scene_line(int y) {
    if (y < 0 || y >= 192) {
        dev_fail("invalid geometry scanline");
    }
    return is_scene_drawn() && !device().AbortFrame ? finished_row(soft_renderer(), y) : nullptr;
}

// Where the normal 16:9 picture begins in a row of the picture being drawn.
static unsigned normal_offset() {
    return (device().GetRenderWidth() - normal_width) / 2u;
}

extern "C" const uint32_t* dev_geometry_wide_attributes(int y) {
    const uint32_t* row = device().GetAttrLine(y);
    return row ? row + normal_offset() : nullptr;
}

extern "C" const uint32_t* dev_geometry_wide_line(int y) {
    if (y < 0 || y >= 192) {
        dev_fail("invalid geometry scanline");
    }
    if (field_rows.has_picture(device().GetRenderWidth())) {
        return field_rows.row(y);
    }
    if (presented_valid &&
        presented_rows.size() == static_cast<size_t>(device().GetRenderWidth()) * 192u) { // roster-only presentation
        return presented_rows.data() + static_cast<size_t>(y) * device().GetRenderWidth();
    }
    return device().GetLine(y) + normal_offset();
}

extern "C" int dev_geometry_wide_rows_come_last() {
    return field_rows.has_picture(device().GetRenderWidth());
}

extern "C" void dev_geometry_xpos(uint16_t value) {
    device().SetRenderXPos(value);
}

extern "C" uint16_t dev_geometry_get_xpos() {
    return device().GetRenderXPos();
}

extern "C" unsigned dev_geometry_polygons() {
    return terrain_preview.guest_count(
        background_strips.guest_count(spell_wings.guest_count(device().RenderNumPolygons)));
}

extern "C" int dev_geometry_perspective() {
    return device().RenderFrameHasPerspectiveProjection();
}

extern "C" uint32_t dev_geometry_irq() {
    device().CheckFIFOIRQ();
    return irq_level;
}

extern "C" int dev_geometry_dma_ready() {
    return machine && (power & 8) && device().CmdFIFO.Level() < 128;
}

extern "C" int dev_geometry_stalled() {
    return fifo_stalled;
}

extern "C" int dev_geometry_idle() {
    if (!machine) {
        return 1;
    }
    auto& gpu = device();
    return !fifo_stalled && gpu.CmdFIFO.IsEmpty() && gpu.CmdPIPE.IsEmpty() && !(gpu.GXStat & (1u << 27));
}

extern "C" unsigned dev_geometry_stall_ticks() {
    return static_cast<unsigned>(std::max(1, device().CyclesToRunFor()));
}

// Side-effect-free byte read of the write-only toon table (0x04000380-0x040003BF),
// used only by native-mode shadow checks to compare what guest stores left there.
extern "C" int dev_geometry_peek_toon(uint32_t address, uint8_t* value) {
    if (!machine || address < 0x04000380u || address >= 0x040003c0u) {
        return 0;
    }
    *value = reinterpret_cast<const uint8_t*>(device().ToonTable)[address - 0x04000380u];
    return 1;
}

// Presentation-only internal render scale (dev_render_scale.hpp). Called after the last scanline
// of the picture was composed and before the VBlank swap: the polygon list and the texture
// snapshot are still the ones that picture was drawn from, and every row is finished.
static dev_render_scale::Renderer scaled_3d;
static unsigned long long scaled_refused[dev_render_scale::REFUSE_COUNT], scaled_checked, scaled_check_diffs;
static void read_scaled_settings(dev_render_scale::Renderer& renderer) {
    // IVALICE_DEV_RENDER_SCALE_TILE=WxH (diagnostic): smaller tiles, to test the seams.
    if (const char* text = std::getenv("IVALICE_DEV_RENDER_SCALE_TILE"); text && *text) {
        int width = 0, height = 0;
        if (std::sscanf(text, "%dx%d", &width, &height) != 2 || width < 8 || height < 8) {
            dev_fail("IVALICE_DEV_RENDER_SCALE_TILE must be WxH");
        }
        renderer.set_tile(width, height);
    }
    // IVALICE_DEV_SPRITE_PACK=<file>.ivsp: hand-made high-resolution unit art, drawn only in the scaled picture.
    if (const char* text = std::getenv("IVALICE_DEV_SPRITE_PACK"); text && *text) {
        if (!renderer.load_pack(text)) {
            std::fprintf(stderr, "DEV_SPRITE_PACK error=%s\n", renderer.pack_error().c_str());
            dev_fail("IVALICE_DEV_SPRITE_PACK could not be loaded");
        }
        std::fprintf(stderr, "DEV_SPRITE_PACK entries=%zu\n", renderer.pack_entries());
    }
}

static void scaled_settings() {
    static bool is_done = false;
    if (!is_done) {
        is_done = true;
        fine_picture.drop_unfinished();
        read_scaled_settings(scaled_3d);
        read_scaled_settings(fine_picture.renderer);
    }
}

extern "C" const uint32_t* dev_geometry_scaled_frame(unsigned scale, unsigned* width, unsigned* height,
                                                     unsigned* refused) {
    wait_for_extra_drawings(); // art of a sprite pack is lent to the texture memory while the finer picture is drawn
    if (!machine || scale < 1 || scale > 4) {
        return nullptr;
    }
    std::optional<dev_geometry::ListWithoutWindows> shown_list;
    if (field_rows.has_picture(device().GetRenderWidth())) {
        shown_list.emplace(device());
    }
    scaled_settings();
    unsigned refusal = 0;
    const uint32_t* frame = scaled_3d.render(machine->GPU, device().GetRenderWidth(), scale, &refusal);
    if (refused) {
        *refused = refusal;
    }
    if (!frame) {
        ++scaled_refused[refusal];
        return nullptr;
    }
    if (width) {
        *width = scaled_3d.width();
    }
    if (height) {
        *height = scaled_3d.height();
    }
    return frame;
}

extern "C" const uint32_t* dev_geometry_finished_fine_picture(unsigned scale, const uint32_t** rows) {
    scaled_settings();
    *rows = nullptr;
    if (fine_picture.renderer.pack_entries()) { // FinePicture cannot draw these (diagnostic, one picture early)
        unsigned width = 0, height = 0, refused = 0;
        return dev_geometry_scaled_frame(scale, &width, &height, &refused);
    }
    fine_picture.ask(scale);
    if (!fine_picture.has_finished(normal_width, scale)) {
        return nullptr;
    }
    *rows = fine_picture.finished_rows();
    return fine_picture.finished_pixels();
}

extern "C" unsigned long long dev_geometry_scaled_check() {
    if (!machine || device().AbortFrame) {
        return 0;
    }
    unsigned width = 0, height = 0, refusal = 0;
    const uint32_t* frame = dev_geometry_scaled_frame(1u, &width, &height, &refusal);
    if (!frame) {
        return 0;
    }
    unsigned long long differences = 0;
    int first_x = -1, first_y = -1;
    for (int y = 0; y < 192; ++y) {
        const uint32_t* row = device().GetLine(y);
        for (unsigned x = 0; x < width; ++x) {
            if (row[x] != frame[static_cast<size_t>(y) * width + x]) {
                if (!differences) {
                    first_x = static_cast<int>(x);
                    first_y = y;
                }
                ++differences;
            }
        }
    }
    ++scaled_checked;
    scaled_check_diffs += differences;
    if (differences) {
        std::fprintf(stderr, "DEV_RENDER_SCALE_CHECK frame_diffs=%llu first=%d,%d\n", differences, first_x, first_y);
    }
    return differences;
}

extern "C" void dev_geometry_scaled_report() {
    std::fprintf(
        stderr,
        "DEV_RENDER_SCALE frames=%llu tiles=%llu checked=%llu check_diffs=%llu pack_replaced=%llu pack_no_room=%llu",
        scaled_3d.frames_drawn(), scaled_3d.tiles_drawn(), scaled_checked, scaled_check_diffs,
        scaled_3d.pack_replaced(), scaled_3d.pack_no_room());
    for (unsigned i = 1; i < dev_render_scale::REFUSE_COUNT; ++i) {
        if (scaled_refused[i]) {
            std::fprintf(stderr, " refused_%s=%llu", dev_render_scale::refusal_name(i), scaled_refused[i]);
        }
    }
    std::fprintf(stderr, "\n");
}

extern "C" void dev_geometry_sprite_dump(const char* path) {
    if (!machine) {
        return;
    }
    std::FILE* out = std::fopen(path, "w");
    if (!out) {
        dev_fail("sprite dump open");
    }
    dev_render_scale::Renderer::dump_sprites(machine->GPU, out);
    std::fclose(out);
}
