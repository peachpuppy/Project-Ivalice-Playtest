// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, moved here from dev_geometry.cpp. The polygon list and its types derive from
// melonDS, copyright 2016-2024 melonDS team. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
//
// Drawing a picture once more for the window, right before the game's own drawing of it: the rows of the 16:9 picture
// that differ from the game's. The scenes that need it are in dev_geometry_full_pictures.hpp and
// dev_geometry_roster_scenes.hpp.
#pragma once

#include "GPU3D.h"
#include "NDS.h"
#include "dev_frame_profile.h"
#include "dev_perf.h"
#include "dev_scene_room.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace dev_geometry {

inline void render_3d_frame(melonDS::GPU3D& gpu, melonDS::GPU& views) {
    uint64_t begin = dev_perf_clock();
    const DevFprofMark mark = dev_fprof_enter();
    gpu.VCount215(views);
    dev_fprof_leave(DEV_FPROF_RENDER3D, mark);
    dev_perf_add(DEV_PERF_3D, begin);
}

inline std::vector<uint32_t> presented_rows;
inline bool presented_valid;
// The presentation the current 16:9 rows were rendered for (0 the game's own). A request reaches the rows two pictures
// later, so the window compares this with what it wants to show (dev_unit_info_view.hpp).
inline int presented_rows_mode;
inline scene_room::Room presented_rows_room; // mode 1: the room for a taller panel they were drawn with

inline void copy_presented_rows(melonDS::GPU3D& gpu) {
    const unsigned width = gpu.GetRenderWidth();
    presented_rows.resize(static_cast<size_t>(width) * 192u);
    for (int y = 0; y < 192; ++y) {
        std::copy_n(gpu.GetLine(y), width, presented_rows.data() + static_cast<size_t>(y) * width);
    }
}

} // namespace dev_geometry
