// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, moved here from dev_geometry.cpp. The polygon list and its types derive from
// melonDS, copyright 2016-2024 melonDS team. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
//
// The 3D part of a developer snapshot: writes the whole state of the engine and of its adapter, or reads it back.
#pragma once

#include "GPU3D.h"
#include "GPU3D_Soft.h"
#include "NDS.h"
#include "dev_geometry_added_pieces.hpp"
#include "dev_geometry_bands.hpp"
#include "dev_geometry_device.hpp"
#include "dev_geometry_displays.hpp"
#include "dev_geometry_renderer.hpp"
#include "dev_picture_width.hpp"
#include "dev_snapshot.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

namespace dev_geometry {

// Developer snapshots (dev_snapshot.h). The 3D worker is first allowed to finish the frame it
// may be drawing; whether VCount144 still has a finished frame to collect (the RenderDone
// token) is part of the state. melonDS's own serializer stores the geometry engine (it turns
// the polygon/vertex pointers into indexes); the members it leaves out (pipeline timing,
// clip matrix cache, RenderFrameIdentical) are stored beside it, with the finished frame's
// colour/depth/attribute buffers (an identical next frame is not redrawn), the texture views
// the frame was drawn from and this adapter's own fields. Widescreen presentation helpers
// like spell wings rebuild on the next frame. The video section can also restore the current
// and requested card placement before the first redraw. See restore_hud in dev_geometry.cpp.
// SoftRenderer BufferSize*2 (checked by the instantiation below)
constexpr int DevSnapSoftBuffer = picture_width::scanline * 194 * 2;
struct DevSnapColor {
    using type = melonDS::u32 (melonDS::SoftRenderer::*)[DevSnapSoftBuffer];
    friend type dev_rows_member(DevSnapColor);
};
struct DevSnapDepth {
    using type = melonDS::u32 (melonDS::SoftRenderer::*)[DevSnapSoftBuffer];
    friend type dev_rows_member(DevSnapDepth);
};
struct DevSnapAttr {
    using type = melonDS::u32 (melonDS::SoftRenderer::*)[DevSnapSoftBuffer];
    friend type dev_rows_member(DevSnapAttr);
};
struct DevSnapShadow {
    using type = bool melonDS::SoftRenderer::*;
    friend type dev_rows_member(DevSnapShadow);
};
struct DevSnapIdentical {
    using type = bool melonDS::SoftRenderer::*;
    friend type dev_rows_member(DevSnapIdentical);
};
struct DevSnapRendering {
    using type = std::atomic_bool melonDS::SoftRenderer::*;
    friend type dev_rows_member(DevSnapRendering);
};
template struct DevRowsAccess<DevSnapColor, &melonDS::SoftRenderer::ColorBuffer>;
template struct DevRowsAccess<DevSnapDepth, &melonDS::SoftRenderer::DepthBuffer>;
template struct DevRowsAccess<DevSnapAttr, &melonDS::SoftRenderer::AttrBuffer>;
template struct DevRowsAccess<DevSnapShadow, &melonDS::SoftRenderer::PrevIsShadowMask>;
template struct DevRowsAccess<DevSnapIdentical, &melonDS::SoftRenderer::FrameIdentical>;
template struct DevRowsAccess<DevSnapRendering, &melonDS::SoftRenderer::RenderThreadRendering>;

// Waits until no 3D frame is being drawn; returns the RenderDone tokens left for VCount144.
inline unsigned snapshot_quiesce(melonDS::SoftRenderer& soft) {
    (void)finished_row(soft, 191); // every row of the current frame is finished
    const std::atomic_bool& rendering = soft.*dev_rows_member(DevSnapRendering{});
    while (rendering.load(std::memory_order_acquire)) {
        std::this_thread::yield(); // RenderDone is posted before this clears
    }
    melonDS::Platform::Semaphore* const done = soft.*dev_rows_member(DevRowsRenderDone{});
    std::lock_guard lock(done->mutex);
    return done->count;
}

// DEV_SNAP uses the expression as the section name. Keep those names and their order stable across edits.
inline void save_or_load_adapter(DevSnap* snap, melonDS::GPU3D& gpu, unsigned& done_tokens) {
    DEV_SNAP(snap, done_tokens);
    DEV_SNAP(snap, irq_level);
    DEV_SNAP(snap, fifo_stalled);
    DEV_SNAP(snap, power);
    DEV_SNAP(snap, texture_generation);
    DEV_SNAP(snap, palette_generation);
    DEV_SNAP(snap, early_started);
    DEV_SNAP(snap, early_frames);
    DEV_SNAP(snap, early_kept);
    DEV_SNAP(snap, early_same);
    DEV_SNAP(snap, early_rerendered);
    DEV_SNAP(snap, machine->ARM9Timestamp);
    // "width" tells whose state this is, so it must not change with a summon over both screens.
    unsigned width = normal_width;
    DEV_SNAP(snap, width);
    if (width != normal_width) {
        dev_snap_fail(snap, "snapshot: 3D render width differs (use the same IVALICE_DEV_WIDE setting)");
    }
    bool is_in_scene = is_scene_drawn();
    DEV_SNAP(snap, is_in_scene);
    if (!dev_snap_saving(snap)) {
        gpu.SetRenderWidth(is_in_scene ? static_cast<unsigned>(picture_width::widest) : normal_width);
        scene_requested = is_in_scene;
    }
}

inline void save_engine_with_original_polygons(DevSnap* snap, melonDS::GPU3D& gpu, melonDS::SoftRenderer& soft,
                                               melonDS::Savestate& state) {
    // The serializer indexes every slot relative to PolygonRAM. Temporary
    // menu/area copies and spell strips live outside it, even in stale slots.
    const auto live_list = gpu.RenderPolygonRAM;
    const auto live_count = gpu.RenderNumPolygons;
    const auto live_identical = gpu.RenderFrameIdentical;
    spell_wings.snapshot_originals(gpu);
    if (added_piece_count) {
        gpu.RenderNumPolygons = first_added_piece;
    }
    background_strips.snapshot_originals(gpu);
    terrain_preview.snapshot(gpu);
    if (gpu.RenderNumPolygons > gpu.RenderPolygonRAM.size()) {
        dev_snap_fail(snap, "snapshot: invalid polygon count");
    }
    std::fill(gpu.RenderPolygonRAM.begin() + gpu.RenderNumPolygons, gpu.RenderPolygonRAM.end(), nullptr);
    list_again.with_given(gpu.RenderPolygonRAM.data(), gpu.RenderNumPolygons, [&] {
        gpu.DoSavestate(&state);
        if (!state.Error) {
            (void)snapshot_quiesce(soft);
        }
    });
    gpu.RenderPolygonRAM = live_list;
    gpu.RenderNumPolygons = live_count;
    gpu.RenderFrameIdentical = live_identical;
}

inline void save_or_load_engine(DevSnap* snap, melonDS::GPU3D& gpu, melonDS::SoftRenderer& soft) {
    // DoSavestate wakes the renderer even on a write. The snapshot already
    // includes the finished rows. Let the worker acknowledge without redrawing
    // them, and fence it before touching the live list or the saved buffers.
    bool& identical = soft.*dev_rows_member(DevSnapIdentical{});
    const bool was_identical = identical;
    identical = true;
    const void* loaded = nullptr;
    if (dev_snap_saving(snap)) {
        melonDS::Savestate state;
        if (state.Error) {
            dev_snap_fail(snap, "snapshot: 3D state buffer");
        }
        save_engine_with_original_polygons(snap, gpu, soft, state);
        identical = was_identical;
        state.Finish();
        if (state.Error || !state.Length()) {
            dev_snap_fail(snap, "snapshot: 3D serialize failed");
        }
        dev_snap_vblob(snap, "gpu3d.melonds", state.Buffer(), state.Length(), &loaded);
    } else {
        const size_t size = dev_snap_vblob(snap, "gpu3d.melonds", nullptr, 0, &loaded);
        std::vector<uint8_t> bytes(static_cast<const uint8_t*>(loaded), static_cast<const uint8_t*>(loaded) + size);
        melonDS::Savestate state(bytes.data(), static_cast<melonDS::u32>(bytes.size()), false);
        if (state.Error) {
            dev_snap_fail(snap, "snapshot: 3D stream invalid");
        }
        gpu.DoSavestate(&state);
        if (state.Error) {
            dev_snap_fail(snap, "snapshot: 3D section corrupt");
        }
        (void)snapshot_quiesce(soft);
        // The previous scene must not put its temporary list back at VBlank.
        spell_wings.reset();
        background_strips.reset();
        terrain_preview.reset();
        added_piece_count = first_added_piece = 0;
        band_undo.piece = nullptr;
        list_again.loaded();
        last_picture.count = 0;
    }
}

inline void save_or_load_pipeline(DevSnap* snap, melonDS::GPU3D& gpu) {
    DEV_SNAP(snap, gpu.CycleCount);
    DEV_SNAP(snap, gpu.VertexPipeline);
    DEV_SNAP(snap, gpu.NormalPipeline);
    DEV_SNAP(snap, gpu.PolygonPipeline);
    DEV_SNAP(snap, gpu.VertexSlotCounter);
    DEV_SNAP(snap, gpu.VertexSlotsFree);
    DEV_SNAP(snap, gpu.ClipMatrix);
    DEV_SNAP(snap, gpu.ClipMatrixDirty);
    DEV_SNAP(snap, gpu.SpecRecip);
    DEV_SNAP(snap, gpu.ProjMatrixStackPointer);
    DEV_SNAP(snap, gpu.PosMatrixStackPointer);
    DEV_SNAP(snap, gpu.TexMatrixStackPointer);
    DEV_SNAP(snap, gpu.RenderFrameIdentical);
    DEV_SNAP(snap, gpu.AbortFrame);
    DEV_SNAP(snap, gpu.Timestamp);
}

inline void save_or_load_picture(DevSnap* snap, melonDS::SoftRenderer& soft) {
    auto& flat = machine->GPU;
    DEV_SNAP(snap, flat.VRAMFlat_Texture);
    DEV_SNAP(snap, flat.VRAMFlat_TexPal);
    DEV_SNAP(snap, flat.TextureViewVersion);
    DEV_SNAP(snap, flat.TexPalViewVersion);
    DEV_SNAP(snap, flat.FrozenTextureViews);
    dev_snap_blob(snap, "soft.color", soft.*dev_rows_member(DevSnapColor{}), sizeof(melonDS::u32) * DevSnapSoftBuffer);
    dev_snap_blob(snap, "soft.depth", soft.*dev_rows_member(DevSnapDepth{}), sizeof(melonDS::u32) * DevSnapSoftBuffer);
    dev_snap_blob(snap, "soft.attr", soft.*dev_rows_member(DevSnapAttr{}), sizeof(melonDS::u32) * DevSnapSoftBuffer);
    dev_snap_blob(snap, "soft.prev_shadow", &(soft.*dev_rows_member(DevSnapShadow{})), sizeof(bool));
    dev_snap_blob(snap, "soft.frame_identical", &(soft.*dev_rows_member(DevSnapIdentical{})), sizeof(bool));
}

inline void restore_finished_frame(melonDS::SoftRenderer& soft, unsigned done_tokens) {
    // DoSavestate reset the worker's semaphores: give back the finished frame VCount144 collects.
    std::atomic_int& rows = soft.*dev_rows_member(DevRowsProgress{});
    rows.store(192, std::memory_order_release);
    melonDS::Platform::Semaphore* const done = soft.*dev_rows_member(DevRowsRenderDone{});
    melonDS::Platform::Semaphore_Reset(done);
    if (done_tokens) {
        melonDS::Platform::Semaphore_Post(done, static_cast<int>(done_tokens));
    }
}

inline void save_or_load_device(DevSnap* snap) {
    auto& gpu = device();
    auto& soft = soft_renderer();
    unsigned done_tokens = snapshot_quiesce(soft);
    save_or_load_adapter(snap, gpu, done_tokens);
    save_or_load_engine(snap, gpu, soft);
    save_or_load_pipeline(snap, gpu);
    save_or_load_picture(snap, soft);
    restore_finished_frame(soft, done_tokens);
}

} // namespace dev_geometry
