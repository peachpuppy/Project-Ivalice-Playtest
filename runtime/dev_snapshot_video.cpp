// SPDX-License-Identifier: GPL-3.0-or-later
// Developer snapshots (dev_snapshot.h, docs/DEV_SNAPSHOTS.md): VRAM, palette, OAM and both 2D
// engines, through the pinned ndsrecomp renderer's own savestate export/import (runner/src
// vram.cpp, gpu2d.cpp; MIT). The export first finishes every queued scanline and display
// capture, so no 2D worker job or pointer crosses the snapshot. The import rebuilds the bank
// mappings and renderer views from the restored registers. Only the game executable compiles
// this file: some unit tests link dev_video.cpp against a stubbed 2D engine.
#include "dev_snapshot.h"
#include "dev_video_resume.hpp"
#include "savestate.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
template<typename T> static void snap_vector(DevSnap* snap,const char* name,std::vector<T>& v){
    const void* loaded=nullptr;
    const size_t expected=v.size()*sizeof(T); // the live export gives the expected size
    const size_t bytes=dev_snap_vblob(snap,name,v.data(),expected,&loaded);
    if(dev_snap_saving(snap))return;
    if(bytes!=expected)dev_snap_fail(snap,"snapshot: video section size differs (different build?)");
    std::memcpy(v.data(),loaded,bytes);
}
extern "C" void dev_video_backend_snapshot(DevSnap* snap){
    NdsVramSaveState vram{};NdsGpu2dSaveState gpu{};
    // Exported in both directions: when loading, the live export gives the expected sizes.
    if(!vram_savestate_export(&vram) || !gpu2d_savestate_export(&gpu))dev_snap_fail(snap,"snapshot: video export failed");
    snap_vector(snap,"vram.vram",vram.vram);
    snap_vector(snap,"vram.written",vram.written);
    snap_vector(snap,"vram.exec_generation",vram.exec_generation);
    snap_vector(snap,"vram.palette",vram.palette);
    snap_vector(snap,"vram.oam",vram.oam);
    DEV_SNAP(snap,vram.vramcnt);DEV_SNAP(snap,vram.texture_generation);
    DEV_SNAP(snap,gpu.unit);
    snap_vector(snap,"gpu2d.framebuffers",gpu.framebuffers);
    DEV_SNAP(snap,gpu.front);DEV_SNAP(snap,gpu.frame_capture_active);DEV_SNAP(snap,gpu.present_capture_active);
    if(dev_snap_saving(snap))return;
    std::string error;
    video_resume::turn_strip.read_screens(gpu.front, gpu.framebuffers.data(),
                                          gpu.framebuffers.size() * sizeof(gpu.framebuffers[0]));
    if(!vram_savestate_import(vram,&error) || !gpu2d_savestate_import(gpu,&error)){
        std::fprintf(stderr,"DEV_SNAPSHOT_VIDEO_ERROR %s\n",error.c_str());dev_snap_fail(snap,"snapshot: video import failed");
    }
}
