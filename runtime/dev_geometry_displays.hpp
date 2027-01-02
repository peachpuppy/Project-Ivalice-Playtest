// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, moved here from dev_geometry.cpp. The polygon list and its types derive from
// melonDS, copyright 2016-2024 melonDS team. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
//
// The game's displays (HUD, windows, messages) in 16:9: groups at an edge of the DS picture move to the edge of the
// wide one, bars reach both, and the maps and menu pages get their own layout. What moves where is decided in
// dev_ui_shift.hpp.
#pragma once

#include "GPU3D.h"
#include "dev_geometry.h"
#include "dev_geometry_area_map.hpp"
#include "dev_geometry_bands.hpp"
#include "dev_geometry_display_cards.hpp"
#include "dev_geometry_jumps.hpp"
#include "dev_geometry_late_text.hpp"
#include "dev_geometry_map_dial.hpp"
#include "dev_geometry_pieces.hpp"
#include "dev_geometry_system_pages.hpp"
#include "dev_geometry_world_map.hpp"
#include "dev_ui_bar_ends.hpp"
#include "dev_ui_card.hpp"
#include "dev_ui_glide.hpp"
#include "dev_ui_height_readout.hpp"
#include "dev_ui_list_over_portrait.hpp"
#include "dev_ui_panel_pair.hpp"
#include "dev_ui_shift.hpp"
#include "dev_ui_whole_frame.hpp"
#include "dev_ui_wide_window.hpp"
#include "dev_ui_windows.hpp"
#include "dev_world_map_zoom.hpp"
#include "vram.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace dev_geometry {

inline dev_ui::LastPicture last_picture; // the cards of the picture before, and how far each was moved
inline std::array<DevUiGroup, 32> moved_groups{}; // for taps: the window finds the DS place of what it shows
inline unsigned moved_group_count;
inline OverworldScene overworld; // this picture's

// What a picture without any of this layout leaves behind.
inline void forget_layout() {
    world_dial_state = 0;
    area_panel_top = -1;
    text_layout.done = false;
    moved_group_count = 0;
}

// Nothing moves in the classic view, but the window wants to know whether the big map's dial is there.
inline void find_dial_in_classic_view(melonDS::GPU3D& gpu) {
    if (menu_seen || gpu.GetRenderWidth() <= 256u) {
        return;
    }
    const int extra = static_cast<int>(gpu.GetRenderWidth() - 256u) / 2;
    int map_left = 0;
    melonDS::Polygon* backing = nullptr;
    dev_ui::WorldMapLayers layers;
    dev_ui::WorldMapZoom zoom;
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        const bool is_map = measure_overworld_map(gpu.RenderPolygonRAM[i], extra, map_left, zoom, backing, layers) &&
                            zoom.is_own_size();
        if (is_map || backing || layers.paired()) {
            move_world_dial(gpu, extra, false);
            return;
        }
    }
}

// The big map with all that stands on it moves as one. Its markers, cursor and labels are no displays at an edge, even
// where they touch one.
inline void find_overworld_scene(melonDS::GPU3D& gpu, int extra, const MapFrame& frame, bool has_map_frame,
                                 const uint8_t* guest_ram, DisplayCards& displays) {
    find_overworld(gpu, overworld, extra, frame.texture, frame.palette, guest_ram);
    if (has_map_frame && !overworld.zoom.is_on_the_way()) {
        overworld = OverworldScene{}; // an area map at rest
    }
    if (has_map_frame) {
        overworld.backing = nullptr; // widened with the frame already
    }
    if (overworld.map) {
        displays.take_out([&](int i) { return stands_on_overworld(overworld, &displays.piece_of(gpu, i)); });
    }
}

// Decides how far each display moves. Returns the strips that the DS screen cuts.
inline dev_ui::PageStrips plan_displays(const DisplayCards& displays, int extra, const uint8_t* guest_ram,
                                        bool is_frame_widened, dev_ui::Result& plan) {
    const dev_ui::Card* cards = displays.cards.data();
    const int count = displays.count;
    std::array<dev_ui::Window, dev_ui::max_windows> open_windows;
    const int window_count = dev_ui::read_windows(guest_ram, open_windows.data());
    const auto readout = dev_ui::find_covered_readout(cards, count, open_windows.data(), window_count);
    auto own_group = dev_ui::find_wide_window_pieces(cards, count, open_windows.data(), window_count);
    dev_ui::mark_list_over_portrait(cards, count, own_group);
    dev_ui::plan(cards, count, extra, plan, last_picture.cards.data(), last_picture.count, &readout, &own_group);
    dev_ui::place_windows(cards, count, extra, plan, open_windows.data(), window_count);
    dev_ui::keep_wide_windows_centred(own_group, window_count, plan);
    if (menu_backdrop_count) {
        dev_ui::keep_centred_cards(cards, count, plan);
    }
    dev_ui::keep_panel_pairs_together(cards, count, plan);
    dev_ui::keep_frames_whole(cards, count, plan);
    const dev_ui::PageStrips strips = dev_ui::find_strips_past_page(cards, count, plan);
    dev_ui::glide(cards, count, plan, last_picture);
    if (!is_frame_widened) {
        dev_ui::widen_name_band(cards, count, extra, plan); // after the glide, which it takes no part in
    }
    return strips;
}

inline void note_moved_group(const DevUiGroup& group) {
    if (moved_group_count < moved_groups.size()) {
        moved_groups[moved_group_count++] = group;
    }
}

inline void note_moved_groups(const DisplayCards& displays, const dev_ui::Result& plan) {
    for (int i = 0; i < displays.count; ++i) {
        const size_t at = dev_ui::slot(i);
        const bool is_first_of_group = plan.group[at] == i;
        if (plan.bar[at] || !plan.dx[at] || !is_first_of_group) {
            continue;
        }
        const dev_ui::Card box = dev_ui::group_box(displays.cards.data(), displays.count, plan, i);
        note_moved_group({box.x0, box.y0, box.x1, box.y1, plan.dx[at]});
    }
}

// How many columns the left and the right end of a card move.
struct EndColumns {
    int left, right;
};

// The end of a bar goes along with the group it touches, meets the area map's frame, or reaches the picture's edge.
inline EndColumns find_bar_ends(const dev_ui::Card& card, unsigned follow, int extra, bool is_frame_widened) {
    int new_left = card.band ? dev_ui::band_left(card, extra) : dev_ui::bar_left(card, extra);
    int new_right = card.band ? dev_ui::band_right(card, extra) : dev_ui::bar_right(card, extra);
    if (is_frame_widened && card.x0 <= 3 && card.x0 > -extra) {
        new_left = -extra;
    }
    if (is_frame_widened && card.x1 >= 253 && card.x1 < 255 + extra) {
        new_right = 255 + extra;
    }
    EndColumns ends{new_left - card.x0, new_right - card.x1};
    if (follow & dev_ui::follows_left) {
        ends.left = -extra;
    }
    if (follow & dev_ui::follows_right) {
        ends.right = extra;
    }
    return ends;
}

inline void draw_out_display(melonDS::Polygon& piece, const dev_ui::Card& card, int extra, const EndColumns& ends) {
    if ((ends.left || ends.right) && !is_word_picture(piece)) {
        draw_out_ends(piece, card, extra, ends.left, ends.right);
    }
}

inline void draw_out_bars(melonDS::GPU3D& gpu, const DisplayCards& displays, const dev_ui::Result& plan, int extra,
                          bool is_frame_widened, bool may_add_pieces) {
    for (int i = 0; i < displays.count; ++i) {
        const size_t at = dev_ui::slot(i);
        const dev_ui::Card& card = displays.cards[at];
        if (!plan.bar[at] || !dev_ui::is_bar_middle(card)) {
            continue;
        }
        melonDS::Polygon& piece = displays.piece_of(gpu, i);
        if (!is_frame_widened && widen_complete_band(gpu, &piece, card, extra, may_add_pieces)) {
            continue;
        }
        draw_out_display(piece, card, extra, find_bar_ends(card, plan.follow[at], extra, is_frame_widened));
    }
}

// A wide slice that slides into its place reaches the edge like the end of a bar. Otherwise the scenery would show
// there on the way.
inline void draw_out_sliding_cards(const melonDS::GPU3D& gpu, const DisplayCards& displays, const dev_ui::Result& plan,
                                   int extra) {
    for (int i = 0; i < displays.count; ++i) {
        const size_t at = dev_ui::slot(i);
        const dev_ui::Card& card = displays.cards[at];
        if (plan.bar[at] || card.pointer || !dev_ui::is_bar_middle(card)) {
            continue;
        }
        const EndColumns ends{dev_ui::card_end_left(card, plan.dx[at], extra),
                              dev_ui::card_end_right(card, plan.dx[at], extra)};
        draw_out_display(displays.piece_of(gpu, i), card, extra, ends);
    }
}

inline void cut_strips_at_page(const melonDS::GPU3D& gpu, const DisplayCards& displays, const dev_ui::Result& plan,
                               const dev_ui::PageStrips& strips, int extra) {
    const dev_ui::Card* cards = displays.cards.data();
    for (int i = 0; i < displays.count; ++i) {
        const int left = dev_ui::columns_past_page(cards, displays.count, plan, strips, i, false);
        const int right = dev_ui::columns_past_page(cards, displays.count, plan, strips, i, true);
        if (left || right) {
            cut_ends(displays.piece_of(gpu, i), cards[i], extra, left, right);
        }
    }
}

inline void move_displays(const melonDS::GPU3D& gpu, const DisplayCards& displays, const dev_ui::Result& plan) {
    MovedCorners<2048> moved;
    for (int i = 0; i < displays.count; ++i) {
        const int columns = plan.dx[dev_ui::slot(i)];
        if (!columns) {
            continue;
        }
        melonDS::Polygon& piece = displays.piece_of(gpu, i);
        for (unsigned corner = 0; corner < piece.NumVertices; ++corner) {
            melonDS::Vertex& vertex = *piece.Vertices[corner];
            if (moved.is_first_time(&vertex)) {
                set_corner_column(vertex, vertex.FinalPosition[0] + columns);
            }
        }
        piece.XTop += columns;
        piece.XBottom += columns;
    }
}

// For IVALICE_DEV_POLY_DUMP.
inline void print_displays(const DisplayCards& displays, const dev_ui::Result& plan) {
    for (int i = 0; i < displays.count; ++i) {
        const size_t at = dev_ui::slot(i);
        const dev_ui::Card& card = displays.cards[at];
        std::fprintf(stderr, "DEV_UI_CARD %u box=%d,%d..%d,%d root=%d dx=%d bar=%d\n", displays.piece_numbers[at],
                     card.x0, card.y0, card.x1, card.y1, plan.group[at], plan.dx[at], plan.bar[at] ? 1 : 0);
    }
}

// The area map's text, the Config page and the header bar of the Save page. The first two are drawn in the map's frame.
inline void lay_out_pages(melonDS::GPU3D& gpu, int extra, const MapFrame& frame, bool is_frame_widened,
                          bool may_add_pieces) {
    if (is_frame_widened) {
        text_layout = {extra, frame.texture, frame.palette, nds_vram_texture_generation(), true};
        text_undo.save(gpu.RenderPolygonRAM.data(), gpu.RenderNumPolygons);
        lay_out_text(gpu, text_layout, may_add_pieces);
    } else if (menu_backdrop_count) {
        lay_out_save_header(gpu, extra);
    }
}

inline void lay_out_overworld(melonDS::GPU3D& gpu, int extra, bool has_map_frame, bool may_add_pieces) {
    if (overworld.backing) {
        widen_parchment(gpu, extra, overworld.backing); // the frame is gone, but the backing can still stop short
    }
    limit_overworld_camera(gpu, overworld, extra, may_add_pieces);
    if (overworld.shift) { // taps on the moved map reach the game where it drew them
        const int tagged_shift = overworld.shift + dev_ui::scene_group_tag;
        note_moved_group({-extra, 0, 255 + extra, overworld.ui_bottom - 1, tagged_shift});
        ++overworld_frames;
    }
    if (!has_map_frame && (overworld.map || overworld.backing || overworld.layers.paired())) {
        move_world_dial(gpu, extra);
    }
}

// `ui_shift`: the columns beside the DS picture, 0 in the classic view. `may_add_pieces`: no summon with side pictures
// is on, which adds pieces of its own.
inline void lay_out_displays(melonDS::GPU3D& gpu, unsigned ui_shift, const uint8_t* guest_ram, bool may_add_pieces) {
    forget_layout();
    if (is_dumping_pieces) {
        std::fprintf(stderr, "DEV_UI_SHIFT active=%u width=%u\n", ui_shift, gpu.GetRenderWidth());
    }
    const int extra = static_cast<int>(ui_shift);
    const int side_columns = static_cast<int>(gpu.GetRenderWidth() - 256u) / 2;
    if (!ui_shift || side_columns != extra) {
        last_picture.count = 0;
        if (!ui_shift) {
            find_dial_in_classic_view(gpu);
        }
        return;
    }
    static DisplayCards displays;
    read_displays(gpu, extra, displays);
    take_out_haze(gpu, extra, displays);

    MapFrame frame{0, 0}; // looked for before it moves: later its borders are no longer at the DS's edges
    const bool has_map_frame = find_map_frame(gpu, frame.texture, frame.palette);
    const MapPieces map_pieces = find_map_pieces(gpu, extra, frame.texture, frame.palette);
    const dev_ui_jump::Landmarks map_on_ds = measure_map_pieces(map_pieces, extra);
    find_overworld_scene(gpu, extra, frame, has_map_frame, guest_ram, displays);
    const bool is_frame_widened = widen_map_frame(gpu, extra);

    static dev_ui::Result plan;
    const dev_ui::PageStrips strips = plan_displays(displays, extra, guest_ram, is_frame_widened, plan);
    note_moved_groups(displays, plan);
    draw_out_bars(gpu, displays, plan, extra, is_frame_widened, may_add_pieces);
    if (is_dumping_pieces) {
        print_displays(displays, plan);
    }
    draw_out_sliding_cards(gpu, displays, plan, extra);
    cut_strips_at_page(gpu, displays, plan, strips, extra);
    move_displays(gpu, displays, plan);
    watch_for_jumps(gpu, displays.cards.data(), displays.piece_numbers.data(), displays.count, plan, extra);

    lay_out_pages(gpu, extra, frame, is_frame_widened, may_add_pieces);
    lay_out_overworld(gpu, extra, has_map_frame, may_add_pieces);
    watch_world_map(map_pieces, map_on_ds, extra);
}

} // namespace dev_geometry
