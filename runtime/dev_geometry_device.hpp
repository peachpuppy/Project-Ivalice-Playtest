// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, moved here from dev_geometry.cpp. The polygon list and its types derive from
// melonDS, copyright 2016-2024 melonDS team. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
//
// The one 3D engine of this program and what is remembered beside it from picture to picture. Only dev_geometry.cpp and
// the developer snapshot (dev_geometry_snapshot.hpp) use it; the layouts of the screens get the engine handed in.
#pragma once

#include "GPU3D.h"
#include "GPU3D_Soft.h"
#include "NDS.h"
#include "dev_geometry.h"
#include "dev_list_again.hpp"
#include "dev_terrain_preview.hpp"
#include "dev_ui_card.hpp"
#include "dev_video.h"
#include "dev_wide_background.hpp"
#include "dev_wide_effect.hpp"

#include <cstdint>
#include <memory>

namespace dev_geometry {

inline std::unique_ptr<melonDS::NDS> machine;
inline dev_wide_effect::SpellWings spell_wings;
inline wide_background::Strips background_strips;
inline terrain_projection::Preview<melonDS::GPU3D> terrain_preview{dev_terrain_memory};
inline uint32_t irq_level;
inline bool fifo_stalled;
inline uint16_t power;
inline uint64_t texture_generation, palette_generation;
// the width of every picture that is no summon over both screens (dev_geometry_set_width)
inline unsigned normal_width = 256;
inline bool scene_requested; // the next picture belongs to such a summon, says the 2D side (dev_geometry_set_scene)
inline dev_list_again::Keeper<melonDS::Polygon, melonDS::Vertex, dev_ui::LastPicture>
    list_again; // the list as the game gave it

// The next picture was begun at line 192 instead of 215 (IVALICE_DEV_3D_START), and how often that was kept.
inline bool early_started;
inline unsigned long long early_frames, early_kept, early_same, early_rerendered;

inline melonDS::GPU3D& device() {
    if (!machine) {
        dev_fail("geometry device not initialized");
    }
    return machine->GPU.GPU3D;
}

inline melonDS::SoftRenderer& soft_renderer() {
    return static_cast<melonDS::SoftRenderer&>(device().GetCurrentRenderer());
}

// Is this a summon over both DS screens (dev_two_screen_scene.hpp)? It is drawn in the width of the whole scene.
inline bool is_scene_drawn() {
    return device().GetRenderWidth() != normal_width;
}

} // namespace dev_geometry
