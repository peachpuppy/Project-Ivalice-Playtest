// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, moved here from dev_geometry.cpp. The polygon list and its types derive from
// melonDS, copyright 2016-2024 melonDS team. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
//
// The scenes behind our pages with units (Unit Info, the roster, the Dispatch board): the game's list drawn once more
// for the window, without the game's own windows and with the scene where our panel leaves room. Also the floor of
// these scenes, which the window goes on with beside the picture (dev_roster_floor.hpp).
#pragma once

#include "GPU3D.h"
#include "NDS.h"
#include "dev_geometry.h"
#include "dev_geometry_full_pictures.hpp"
#include "dev_geometry_pieces.hpp"
#include "dev_field_rows.hpp"
#include "dev_geometry_second_drawing.hpp"
#include "dev_roster_floor.hpp"
#include "dev_scene_room.hpp"
#include "dev_ui_card.hpp"
#include "dev_ui_roster_pieces.hpp"
#include "dev_wide_background.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace dev_geometry {

// Our Unit Info card replaces the game's own windows. The cards read those windows from the DS lower screen (the JOBS
// list, dialog text, descriptions), which is the middle of the same 3D render as the 16:9 picture, so the windows
// cannot simply be left out. Instead, right before the game's own render of a frame, the same polygon list is rendered
// once more with the replaced UI pieces left out; its rows are kept for the 16:9 picture of that frame
// (dev_geometry_wide_line), and the game's render (full) runs as before for the guest. Kept in the presentation: world
// geometry (units, plinths, floor), portrait art (256-colour tiles) and the game's HP card (DS bottom-left,
// dev_ui::presented_hud_keep). Cost: one extra 3D render per frame on those screens.
inline int presented_ui_mode; // 0 off, 1 Unit Info, 2 plain roster, 3 Dispatch board, and those of dev_geometry.h
inline scene_room::Room presented_room; // mode 1: room for a taller panel (dev_scene_room.hpp), as asked for
// The room every render of a frame uses, taken at line 192. A frame whose textures change is drawn a second time at
// line 215, after the window's next request: with that one, the units would run a picture ahead and then stand still.
inline scene_room::Room presented_frame_room;
inline uint64_t presented_frames, presented_pieces;

// The benches, units, shadows and the selection crystal, and the floor's pattern, moved for the presented picture only.
struct SceneShift {
    std::vector<melonDS::Polygon*> scene, floor;
    std::vector<uint32_t> floor_repeat;
    std::vector<std::pair<melonDS::Vertex*, std::array<int16_t, 2>>> pattern;
    scene_room::Shift by;
    void begin(int top) {
        by = scene_room::shift(presented_frame_room, top);
        if (!by.x && !by.y) {
            scene.clear();
            floor.clear();
            return;
        }
        move(scene, by.x, by.y);
        floor_repeat.clear();
        pattern.clear();
        for (melonDS::Polygon* piece : floor) {
            floor_repeat.push_back(piece->TexParam);
            piece->TexParam |= 3u << 16; // repeat both ways
            for (unsigned corner = 0; corner < piece->NumVertices; ++corner) {
                melonDS::Vertex* vertex = piece->Vertices[corner];
                if (std::any_of(pattern.begin(), pattern.end(),
                                [&](const auto& entry) { return entry.first == vertex; })) {
                    continue;
                }
                pattern.push_back({vertex, {vertex->TexCoords[0], vertex->TexCoords[1]}});
                vertex->TexCoords[0] = static_cast<int16_t>(scene_room::pattern_s(vertex->TexCoords[0], by.x));
                vertex->TexCoords[1] = static_cast<int16_t>(scene_room::pattern_t(vertex->TexCoords[1], by.y));
            }
        }
    }
    void end() {
        if (!by.x && !by.y) {
            return;
        }
        move(scene, -by.x, -by.y);
        for (size_t i = 0; i < floor.size(); ++i) {
            floor[i]->TexParam = floor_repeat[i];
        }
        for (const auto& [vertex, was] : pattern) {
            vertex->TexCoords[0] = was[0];
            vertex->TexCoords[1] = was[1];
        }
    }
    static void move(const std::vector<melonDS::Polygon*>& list, int dx, int dy) {
        static std::vector<melonDS::Vertex*> seen;
        seen.clear(); // pieces drawn as strips share vertices
        for (melonDS::Polygon* piece : list) {
            for (unsigned corner = 0; corner < piece->NumVertices; ++corner) {
                seen.push_back(piece->Vertices[corner]);
            }
        }
        std::sort(seen.begin(), seen.end());
        seen.erase(std::unique(seen.begin(), seen.end()), seen.end());
        for (melonDS::Vertex* vertex : seen) {
            vertex->FinalPosition[0] += dx;
            vertex->HiresPosition[0] += dx * 16;
            vertex->FinalPosition[1] += dy;
            vertex->HiresPosition[1] += dy * 16;
        }
        for (melonDS::Polygon* piece : list) {
            piece->XTop += dx;
            piece->XBottom += dx;
            piece->YTop += dy;
            piece->YBottom += dy;
        }
    }
};

// The floor's own pieces of this picture (dev_roster_floor.hpp): the far, screen-wide pieces of the list about to be
// drawn.
inline roster_floor::Pieces floor_pieces;

struct FloorRectangle {
    int x0 = INT32_MAX, x1 = INT32_MIN, y0 = INT32_MAX, y1 = INT32_MIN;
    const melonDS::Vertex* corners[2][2]{};

    roster_floor::Color colour(int row) const {
        const auto& channels = corners[row][0]->FinalColor;
        return {channels[0], channels[1], channels[2]};
    }

    // Each row of the floor has a single shade, so both ends must agree.
    bool read(const melonDS::Polygon& piece) {
        if (piece.NumVertices != 4 || piece.PerspectiveProjection) {
            return false;
        }
        for (unsigned corner = 0; corner < piece.NumVertices; ++corner) {
            const melonDS::Vertex* vertex = piece.Vertices[corner];
            x0 = std::min(x0, vertex->FinalPosition[0]);
            x1 = std::max(x1, vertex->FinalPosition[0]);
            y0 = std::min(y0, vertex->FinalPosition[1]);
            y1 = std::max(y1, vertex->FinalPosition[1]);
        }
        if (x1 <= x0 || y1 <= y0) {
            return false;
        }
        for (unsigned corner = 0; corner < piece.NumVertices; ++corner) {
            const melonDS::Vertex* vertex = piece.Vertices[corner];
            const int x = vertex->FinalPosition[0];
            const int y = vertex->FinalPosition[1];
            const int column = x == x0 ? 0 : x == x1 ? 1 : -1;
            const int row = y == y0 ? 0 : y == y1 ? 1 : -1;
            if (column < 0 || row < 0 || corners[row][column]) {
                return false;
            }
            corners[row][column] = vertex;
        }
        for (const auto& row : corners) {
            for (unsigned channel = 0; channel < 3; ++channel) {
                if (row[0]->FinalColor[channel] != row[1]->FinalColor[channel]) {
                    return false;
                }
            }
        }
        return true;
    }
};

// All tiles share one A5I3 texture, palette and opacity. The DS stores each size as log2(pixels / 8).
inline bool add_floor_tile(const melonDS::Polygon& piece, const FloorRectangle& rectangle,
                           const melonDS::Polygon* pattern, unsigned format) {
    constexpr unsigned a5i3 = 6;
    constexpr unsigned size_128_by_128 = 4u | (4u << 3);
    const auto& corners = rectangle.corners;
    const int texture_left = corners[0][0]->TexCoords[0];
    const int texture_right = corners[0][1]->TexCoords[0];
    const int texture_top = corners[0][0]->TexCoords[1];
    const int texture_bottom = corners[1][0]->TexCoords[1];
    const int alpha = static_cast<int>((piece.Attr >> 16) & 31u);
    if (format != a5i3 || ((piece.TexParam >> 20) & 63u) != size_128_by_128 || ((piece.Attr >> 4) & 3u)) {
        return false;
    }
    if (corners[1][0]->TexCoords[0] != texture_left || corners[1][1]->TexCoords[0] != texture_right ||
        corners[0][1]->TexCoords[1] != texture_top || corners[1][1]->TexCoords[1] != texture_bottom) {
        return false;
    }
    if (pattern && (((pattern->TexParam ^ piece.TexParam) & 0xffffu) ||
                    pattern->TexPalette != piece.TexPalette || floor_pieces.alpha != alpha)) {
        return false;
    }
    floor_pieces.alpha = alpha;
    floor_pieces.add(roster_floor::Tile{rectangle.x0, rectangle.x1, rectangle.y0, rectangle.y1,
                                        texture_left, texture_right, texture_top, texture_bottom,
                                        rectangle.colour(0), rectangle.colour(1)});
    return true;
}

inline void read_roster_floor(const melonDS::GPU3D& gpu, const melonDS::GPU& views) {
    floor_pieces.clear();
    const int width = static_cast<int>(gpu.GetRenderWidth());
    if (width <= 256 || width > roster_floor::width || gpu.AbortFrame) {
        return;
    }
    const melonDS::Polygon* pattern = nullptr;
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        const melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (piece->Degenerate || !piece->NumVertices || nearest_depth(*piece) < scene_room::backdrop_depth) {
            continue;
        }
        FloorRectangle rectangle;
        if (!rectangle.read(*piece)) {
            ++floor_pieces.strange;
            continue;
        }
        const unsigned format = (piece->TexParam >> 26) & 7u;
        if (!format) {
            if (rectangle.x0 == 0 && rectangle.x1 == width) {
                floor_pieces.add(roster_floor::Band{rectangle.y0, rectangle.y1,
                                                    rectangle.colour(0), rectangle.colour(1)});
            } else {
                ++floor_pieces.strange;
            }
        } else if (add_floor_tile(*piece, rectangle, pattern, format)) {
            pattern = piece;
        } else {
            ++floor_pieces.strange;
        }
    }
    if (!floor_pieces.any()) {
        return;
    }
    floor_pieces.frame = width;
    if (!pattern) {
        return;
    }
    const uint32_t address = (pattern->TexParam & 0xffffu) * 8u;
    for (uint32_t i = 0; i < floor_pieces.texel.size(); ++i) {
        floor_pieces.texel[i] = views.VRAMFlat_Texture[(address + i) & 0x7ffffu];
    }
    for (uint32_t i = 0; i < 8; ++i) {
        const uint32_t colour_address = ((pattern->TexPalette << 4) + i * 2u) & 0x1ffffu;
        floor_pieces.colour[i] = static_cast<uint16_t>(views.VRAMFlat_TexPal[colour_address] |
                                                       views.VRAMFlat_TexPal[colour_address + 1u] << 8);
    }
}

// Find the whole HP card first. Its smaller pieces may come before the plate in the list.
inline dev_ui::HudPlate find_hud_plate(const melonDS::GPU3D& gpu, int side_columns) {
    dev_ui::HudPlate plate;
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        const melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (!piece->Degenerate && piece->NumVertices && nearest_depth(*piece) < ui_layer_depth) {
            plate.add(card_of(piece, side_columns));
        }
    }
    return plate;
}

// Two cases with one number are a compile error, so no two presentations can share theirs.
constexpr bool is_presentation(int mode) {
    switch (mode) {
    case dev_unit_info_mode:
    case dev_plain_roster_mode:
    case dev_dispatch_mode:
    case dev_full_picture_mode:
    case dev_bare_scene_mode:
    case dev_battle_unit_mode:
        return true;
    default:
        return false;
    }
}
static_assert(is_presentation(dev_battle_unit_mode) && !is_presentation(0));

// Temporary edits for the window. The game's own drawing still needs the complete list at its original places.
struct RosterPresentation {
    static constexpr int unit_info_mode = dev_unit_info_mode; // dev_geometry_set_presented_ui
    static constexpr int dispatch_mode = dev_dispatch_mode;
    static constexpr int ds_height = 192;

    std::vector<melonDS::Polygon*> left_out;
    std::vector<melonDS::Polygon*> hud_pieces;
    SceneShift shifted_scene;
    int scene_top = ds_height;

    void add_world_piece(melonDS::Polygon* piece, int32_t depth) {
        constexpr uint32_t texture_format_mask = 7u << 26; // DS texture format zero means no texture
        if (depth < scene_room::backdrop_depth) {
            shifted_scene.scene.push_back(piece);
            for (unsigned corner = 0; corner < piece->NumVertices; ++corner) {
                scene_top = std::min(scene_top, static_cast<int>(piece->Vertices[corner]->FinalPosition[1]));
            }
        } else if (piece->TexParam & texture_format_mask) {
            shifted_scene.floor.push_back(piece);
        }
    }

    void leave_out(melonDS::Polygon* piece) {
        piece->Degenerate = true;
        left_out.push_back(piece);
    }

    void add_ui_piece(melonDS::Polygon* piece, const dev_ui::HudPlate& plate, int side_columns, bool has_room) {
        // Dispatch instructions and recall text share the 3D plane with the tiles.
        if (presented_rows_mode == dispatch_mode || presented_rows_mode == dev_bare_scene_mode) {
            leave_out(piece);
            return;
        }
        const dev_ui::Card card = card_of(piece, side_columns);
        const bool is_battle = presented_rows_mode == dev_battle_unit_mode;
        if (is_battle && wide_background::is_cloud(*piece)) {
            return; // mist or rain in front of the map: nearer than the map, but no window
        }
        const bool leaves_windows_out = is_battle || presented_rows_mode == unit_info_mode;
        if (dev_ui::is_presented_hud(card, piece->TexParam, plate) || (is_battle && plate.has_word_on_edge(card))) {
            hud_pieces.push_back(piece);
        } else if (leaves_windows_out && dev_ui::is_left_out(card, piece->TexParam, plate)) {
            leave_out(piece);
        } else if (has_room && dev_ui::is_pointer_piece(card, piece->TexParam)) {
            shifted_scene.scene.push_back(piece); // the crystal goes with its unit
        }
    }

    void prepare(const melonDS::GPU3D& gpu, int side_columns, bool has_room) {
        left_out.clear();
        hud_pieces.clear();
        shifted_scene.scene.clear();
        shifted_scene.floor.clear();
        shifted_scene.by = {};
        scene_top = ds_height;

        const dev_ui::HudPlate plate = find_hud_plate(gpu, side_columns);
        for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
            melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
            if (piece->Degenerate || !piece->NumVertices) {
                continue;
            }
            const int32_t depth = nearest_depth(*piece);
            if (depth < ui_layer_depth) {
                add_ui_piece(piece, plate, side_columns, has_room);
            } else if (has_room) {
                add_world_piece(piece, depth);
            }
        }
        if (has_room) {
            shifted_scene.begin(scene_top);
        }
    }

    bool has_shifted_scene() const {
        return shifted_scene.by.x || shifted_scene.by.y;
    }

    void move_hud(int columns) {
        if (!hud_pieces.empty()) {
            move_pieces(hud_pieces.data(), static_cast<unsigned>(hud_pieces.size()), columns, 0);
        }
    }

    void restore(int side_columns) {
        for (melonDS::Polygon* piece : left_out) {
            piece->Degenerate = false;
        }
        move_hud(side_columns);
        shifted_scene.end();
    }
};

inline int side_columns_of(const melonDS::GPU3D& gpu) {
    constexpr unsigned ds_width = 256;
    return static_cast<int>(gpu.GetRenderWidth() - ds_width) / 2;
}

// While this lives, the list has the field and the unit's portrait card, at the left edge, but no window of the game.
class ListWithoutWindows {
public:
    explicit ListWithoutWindows(melonDS::GPU3D& gpu) : side_columns(side_columns_of(gpu)) {
        presentation.prepare(gpu, side_columns, false);
        presentation.move_hud(-side_columns);
    }
    ~ListWithoutWindows() { presentation.restore(side_columns); }
    ListWithoutWindows(const ListWithoutWindows&) = delete;
    ListWithoutWindows& operator=(const ListWithoutWindows&) = delete;

    size_t left_out() const { return presentation.left_out.size(); }

private:
    RosterPresentation presentation;
    int side_columns;
};

// The picture under a battle's Unit Info, drawn beside the game's own. False: it has to be drawn before that one.
inline bool take_field(melonDS::GPU3D& gpu, melonDS::GPU& views, FieldRows& field) {
    if (!gpu.RenderingEnabled) {
        return false;
    }
    const ListWithoutWindows list(gpu);
    if (!field.take(views, gpu.GetRenderWidth())) {
        return false;
    }
    ++presented_frames;
    presented_pieces += list.left_out();
    return true;
}

inline void render_presentation(melonDS::GPU3D& gpu, melonDS::GPU& views, FieldRows& field) {
    constexpr unsigned ds_width = 256;
    field.forget();
    presented_valid = false;
    presented_rows_mode = 0;
    presented_rows_room = {};
    read_roster_floor(gpu, views);
    if (full_picture_print) {
        render_full_picture(gpu, views);
        return;
    }
    if (!presented_ui_mode || gpu.GetRenderWidth() <= ds_width || gpu.AbortFrame) {
        return;
    }
    // Even when the game's own render will do, the window needs to know which request these rows answer.
    const bool is_unit_info = presented_ui_mode == RosterPresentation::unit_info_mode;
    presented_rows_mode = presented_ui_mode;
    presented_rows_room = is_unit_info ? presented_frame_room : scene_room::Room{};
    if (presented_ui_mode == dev_battle_unit_mode && take_field(gpu, views, field)) {
        return;
    }
    const int side_columns = side_columns_of(gpu);
    static RosterPresentation presentation;
    presentation.prepare(gpu, side_columns, presented_rows_room.any());
    if (presentation.has_shifted_scene()) {
        read_roster_floor(gpu, views); // the pattern beyond the picture follows the floor
    } else if (presentation.left_out.empty() && presentation.hud_pieces.empty()) {
        return;
    }

    presentation.move_hud(-side_columns);
    gpu.RenderFrameIdentical = false; // never reuse a buffer: the next render must be the full one
    render_3d_frame(gpu, views);
    gpu.VCount144(views);
    copy_presented_rows(gpu);
    presentation.restore(side_columns);
    gpu.RenderFrameIdentical = false;
    presented_valid = true;
    ++presented_frames;
    presented_pieces += presentation.left_out.size();
}

} // namespace dev_geometry
