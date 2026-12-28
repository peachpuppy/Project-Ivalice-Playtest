// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, moved here from dev_geometry.cpp. The polygon list and its types derive from
// melonDS, copyright 2016-2024 melonDS team. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
//
// The big world map in 16:9: the map moves as far as its own edge allows, with all that stands on it, and the parts
// beside the DS picture that the game leaves out are drawn too. The rules are in dev_world_map_scene.hpp,
// dev_world_map_page.hpp and dev_world_map_zoom.hpp.
#pragma once

#include "GPU3D.h"
#include "dev_geometry_added_pieces.hpp"
#include "dev_geometry_pieces.hpp"
#include "dev_ui_card.hpp"
#include "dev_wide_clip.hpp"
#include "dev_world_map_page.hpp"
#include "dev_world_map_scene.hpp"
#include "dev_world_map_zoom.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

namespace dev_geometry {

inline unsigned overworld_frames; // pictures whose overworld map was moved to fill the 16:9 view

struct OverworldScene {
    int shift = 0, ui_bottom = 192;
    dev_ui::WorldMapZoom zoom;
    dev_ui::WorldMapLayers layers;
    dev_world_map::Page page;
    melonDS::Polygon* map = nullptr;
    melonDS::Polygon* backing = nullptr;
    std::array<melonDS::Polygon*, 256> pieces{};
    unsigned piece_count = 0; // scene polygons (non-card and card)
};

inline bool is_flat_colour(const melonDS::Polygon* piece) { // one colour spread wide (a few texels over > 200 px)
    int texture_left = INT32_MAX, texture_right = INT32_MIN, x0 = INT32_MAX, x1 = INT32_MIN;
    for (unsigned corner = 0; corner < piece->NumVertices; ++corner) {
        texture_left = std::min<int>(texture_left, piece->Vertices[corner]->TexCoords[0]);
        texture_right = std::max<int>(texture_right, piece->Vertices[corner]->TexCoords[0]);
        x0 = std::min(x0, piece->Vertices[corner]->FinalPosition[0]);
        x1 = std::max(x1, piece->Vertices[corner]->FinalPosition[0]);
    }
    return x1 - x0 > 200 && (texture_right - texture_left) * 4 < (x1 - x0) * 16;
}

// The big map's texture on a wide piece at the map's depth, whatever its size. The game also keeps it behind an area
// map.
inline bool is_big_map_piece(const melonDS::Polygon& polygon, int extra) {
    constexpr unsigned sixteen_colours = 3;
    constexpr unsigned texels_512 = 6;
    const unsigned format = (polygon.TexParam >> 26) & 7u;
    const unsigned width = (polygon.TexParam >> 20) & 7u;
    if (polygon.Degenerate || polygon.NumVertices != 4 || format != sixteen_colours || width != texels_512) {
        return false;
    }
    const int32_t depth = nearest_depth(polygon);
    const dev_ui::Card card = card_of(&polygon, extra);
    const bool is_wide = card.x1 - card.x0 + 1 >= 250 && card.y1 - card.y0 + 1 >= 100;
    return is_wide && depth >= 8300000 && depth < 8400000;
}

// The overworld's map: a 16-colour quad from a 512-texel-wide texture, at least 250x100, just in front of the
// backdrop. `zoom`: how large it is drawn (dev_world_map_zoom.hpp). True at
// its own size, 1 texel per pixel, and on the way from and to an area map, not behind an area map at rest.
inline bool measure_overworld_map(melonDS::Polygon* piece, int extra, int& map_left, dev_ui::WorldMapZoom& zoom,
                                  melonDS::Polygon*& backing, dev_ui::WorldMapLayers& layers) {
    if (!is_big_map_piece(*piece, extra)) {
        return false;
    }
    const int32_t depth = nearest_depth(*piece);
    const dev_ui::Card card = card_of(piece, extra);
    int texture_left = INT32_MAX, texture_right = INT32_MIN, left = INT32_MAX, right = INT32_MIN, texture_at_left = 0;
    for (unsigned corner = 0; corner < 4; ++corner) {
        const melonDS::Vertex* vertex = piece->Vertices[corner];
        texture_left = std::min<int>(texture_left, vertex->TexCoords[0]);
        texture_right = std::max<int>(texture_right, vertex->TexCoords[0]);
        if (vertex->FinalPosition[0] < left) {
            left = vertex->FinalPosition[0];
            texture_at_left = vertex->TexCoords[0];
        }
        right = std::max(right, vertex->FinalPosition[0]);
    }
    if (!piece->PerspectiveProjection &&
        dev_ui::is_world_map_fill(card, depth, piece->TexParam, texture_left, texture_right, extra)) {
        backing = piece;
    }
    // The dial also belongs at the edge when clipping rounds a texture span
    // just outside the camera's 1:1 tolerance. Leave the camera test intact.
    if (!piece->PerspectiveProjection && piece->TexParam == 0x2ee00000u) {
        layers.observe(card, depth, piece->TexPalette, texture_left, texture_right, extra);
    }
    const dev_ui::WorldMapZoom drawn_zoom{(right - left) * 16, texture_right - texture_left};
    if (!drawn_zoom.is_own_size() && !drawn_zoom.is_on_the_way()) {
        return false;
    }
    zoom = drawn_zoom;
    map_left = left - extra - drawn_zoom.pixels_for(texture_at_left / 16); // texture column 0, middle-256 x
    return true;
}

// The description box (a wide card in the lower half) stays; the scene ends above it.
inline void find_overworld_bottom(melonDS::GPU3D& gpu, OverworldScene& scene, int extra) {
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        const melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (piece->Degenerate || !piece->NumVertices) {
            continue;
        }
        int32_t depth = INT32_MAX;
        for (unsigned corner = 0; corner < piece->NumVertices; ++corner) {
            depth = std::min(depth, piece->FinalZ[corner]);
        }
        const dev_ui::Card card = card_of(piece, extra);
        if (depth < 3000000 && card.x1 - card.x0 + 1 >= 200 && card.y0 >= 100) {
            scene.ui_bottom = std::min(scene.ui_bottom, card.y0);
        }
    }
}

inline void collect_overworld_pieces(melonDS::GPU3D& gpu, OverworldScene& scene, int extra,
                                     uint32_t frame_texture, uint32_t frame_palette) {
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        melonDS::Polygon* piece = gpu.RenderPolygonRAM[i];
        if (piece->Degenerate || !piece->NumVertices) {
            continue;
        }
        if (frame_texture && piece->TexParam == frame_texture && piece->TexPalette == frame_palette) {
            continue;
        }
        int32_t depth = INT32_MAX;
        for (unsigned corner = 0; corner < piece->NumVertices; ++corner) {
            depth = std::min(depth, piece->FinalZ[corner]);
        }
        const dev_ui::Card card = card_of(piece, extra);
        const bool is_scene =
            (depth >= 7000000 && depth < 8400000 && !is_flat_colour(piece)) || // map, ribbon, highlights, player
            dev_ui::area_map_drawing(card, depth, is_letter_strip(piece)); // the area map that fades over it
        // markers, cursor, map labels
        const bool is_scene_card = dev_ui::is_overworld_card(card, depth, scene.ui_bottom);
        if ((is_scene || is_scene_card) && scene.piece_count < scene.pieces.size()) {
            scene.pieces[scene.piece_count++] = piece;
        }
    }
}

// `frame_texture`, `frame_palette`: the area map's frame, 0 without one. It stands at the picture's edges and does not
// move. `guest_ram`: the main memory, with the page of the big map.
inline void find_overworld(melonDS::GPU3D& gpu, OverworldScene& scene, int extra, uint32_t frame_texture,
                           uint32_t frame_palette, const uint8_t* guest_ram) {
    scene = OverworldScene{};
    int map_left = 0;
    for (unsigned i = 0; i < gpu.RenderNumPolygons && !(scene.map && scene.backing); ++i) {
        int left = 0;
        dev_ui::WorldMapZoom zoom;
        if (measure_overworld_map(gpu.RenderPolygonRAM[i], extra, left, zoom, scene.backing, scene.layers) &&
            !scene.map) {
            scene.map = gpu.RenderPolygonRAM[i];
            map_left = left;
            scene.zoom = zoom;
        }
    }
    if (!scene.map) {
        return;
    }
    scene.page = dev_world_map::find_page(guest_ram);
    const int map_right = map_left + scene.zoom.pixels_for(dev_ui::world_map_columns);
    scene.shift = scene.zoom.part_of(dev_ui::overworld_shift(map_left, map_right, extra));
    find_overworld_bottom(gpu, scene, extra);
    collect_overworld_pieces(gpu, scene, extra, frame_texture, frame_palette);
}

inline bool stands_on_overworld(const OverworldScene& scene, const melonDS::Polygon* piece) {
    return scene.map && std::find(scene.pieces.begin(), scene.pieces.begin() + scene.piece_count, piece) !=
                            scene.pieces.begin() + scene.piece_count;
}

// Where the big map's page stands in the picture. Its origin is in sixteenths of a column and a row.
struct WorldMapPlace {
    dev_ui::WorldMapZoom zoom;
    int left, top;
    explicit WorldMapPlace(const OverworldScene& scene) : zoom(scene.zoom) {
        const FlatPiece map(*scene.map);
        const dev_world_map::Part& part = scene.page.parts[static_cast<size_t>(scene.page.map)];
        left = map.x0 * 16 - zoom.pixels_for(map.u0 + 16 * (part.place.x - part.cell.x));
        top = map.y0 * 16 - zoom.pixels_for(map.v0 + 16 * (part.place.y - part.cell.y));
    }
    int column(int x) const { return (left + zoom.pixels_for(16 * x) + 8) >> 4; }
    int row(int y) const { return (top + zoom.pixels_for(16 * y) + 8) >> 4; }
};

// Is this piece the game's own drawing of that part, whole or cut at an edge?
inline bool draws_map_part(const melonDS::Polygon& piece, const dev_world_map::Part& part, const WorldMapPlace& place) {
    constexpr int rounding = 8; // of the texture's sixteenths, where an edge has cut the piece
    constexpr int near_enough = 3; // columns: the game rounds an enlarged map differently
    if (piece.NumVertices != 4) {
        return false;
    }
    const FlatPiece drawn(piece);
    const int u0 = 16 * part.cell.x, u1 = u0 + 16 * part.cell.width, v0 = 16 * part.cell.y,
              v1 = v0 + 16 * part.cell.height;
    const bool is_its_picture = drawn.u0 >= u0 - rounding && drawn.u1 <= u1 + rounding && drawn.v0 >= v0 - rounding &&
                                drawn.v1 <= v1 + rounding;
    const int x = drawn.x0 - place.zoom.pixels_for(drawn.u0 - u0) / 16,
              y = drawn.y0 - place.zoom.pixels_for(drawn.v0 - v0) / 16;
    const bool is_at_its_place =
        std::abs(x - place.column(part.place.x)) <= near_enough && std::abs(y - place.row(part.place.y)) <= near_enough;
    return is_its_picture && is_at_its_place;
}

using DrawnMapParts = std::array<const melonDS::Polygon*, dev_world_map::part_capacity>;

inline DrawnMapParts find_drawn_map_parts(const OverworldScene& scene, const WorldMapPlace& place) {
    DrawnMapParts drawn{};
    const uint32_t map_picture = scene.page.parts[static_cast<size_t>(scene.page.map)].picture;
    for (size_t i = 0; i < static_cast<size_t>(scene.page.count); ++i) {
        const dev_world_map::Part& part = scene.page.parts[i];
        for (unsigned candidate = 0; candidate < scene.piece_count && !drawn[i]; ++candidate) {
            const melonDS::Polygon& piece = *scene.pieces[candidate];
            const bool has_map_texture = piece.TexParam == scene.map->TexParam;
            if (has_map_texture == (part.picture == map_picture) && draws_map_part(piece, part, place)) {
                drawn[i] = &piece;
            }
        }
    }
    return drawn;
}

// Another part of the same picture that the game has drawn, to copy the missing one from. The land under the pointer
// has its own colours, so the sample has the colours that most parts have.
inline int find_map_sample(const dev_world_map::Page& page, const DrawnMapParts& drawn, uint32_t picture) {
    int best = -1, best_count = 0;
    for (int i = 0; i < page.count; ++i) {
        const melonDS::Polygon* piece = drawn[static_cast<size_t>(i)];
        if (!piece || page.parts[static_cast<size_t>(i)].picture != picture) {
            continue;
        }
        const auto has_same_colours = [&](const melonDS::Polygon* other) {
            return other && other->TexParam == piece->TexParam && other->TexPalette == piece->TexPalette;
        };
        const int same = static_cast<int>(std::count_if(drawn.begin(), drawn.end(), has_same_colours));
        if (same > best_count) {
            best = i;
            best_count = same;
        }
    }
    return best;
}

// Draws a part of the map from its own cell of the sample's texture. The rows are cut at the picture's edges, as the
// game's own pieces are; the columns may reach beyond them.
inline void add_map_part(melonDS::GPU3D& gpu, const melonDS::Polygon& sample, const dev_world_map::Part& part,
                         const WorldMapPlace& place, int32_t depth) {
    constexpr int picture_rows = 192;
    const int x0 = place.column(part.place.x), x1 = place.column(part.place.x + part.place.width);
    const int whole_y0 = place.row(part.place.y), whole_y1 = place.row(part.place.y + part.place.height);
    const int y0 = std::max(whole_y0, 0), y1 = std::min(whole_y1, picture_rows);
    const bool has_room =
        added_piece_count < added_pieces.size() && gpu.RenderNumPolygons < gpu.RenderPolygonRAM.size();
    if (!has_room || x1 <= x0 || y1 <= y0) {
        return;
    }
    const int u0 = 16 * part.cell.x, u1 = u0 + 16 * part.cell.width;
    const int v0 = 16 * part.cell.y + place.zoom.texels_for(16 * (y0 - whole_y0));
    const int v1 = 16 * (part.cell.y + part.cell.height) - place.zoom.texels_for(16 * (whole_y1 - y1));
    const FlatPiece from(sample);
    const unsigned slot = added_piece_count;
    melonDS::Polygon& piece = added_pieces[slot];
    piece = sample;
    for (unsigned i = 0; i < 4; ++i) {
        melonDS::Vertex& corner = added_corners[slot * 4 + i];
        corner = *sample.Vertices[i];
        const bool is_right = corner.FinalPosition[0] == from.x1, is_low = corner.FinalPosition[1] == from.y1;
        corner.FinalPosition[0] = is_right ? x1 : x0;
        corner.FinalPosition[1] = is_low ? y1 : y0;
        corner.HiresPosition[0] = 16 * corner.FinalPosition[0];
        corner.HiresPosition[1] = 16 * corner.FinalPosition[1];
        corner.TexCoords[0] = static_cast<int16_t>(is_right ? u1 : u0);
        corner.TexCoords[1] = static_cast<int16_t>(is_low ? v1 : v0);
        piece.Vertices[i] = &corner;
        piece.FinalZ[i] = depth;
    }
    piece.XTop = piece.Vertices[piece.VTop]->FinalPosition[0];
    piece.XBottom = piece.Vertices[piece.VBottom]->FinalPosition[0];
    piece.YTop = y0;
    piece.YBottom = y1;
    if (!added_piece_count) {
        first_added_piece = gpu.RenderNumPolygons;
    }
    gpu.RenderPolygonRAM[gpu.RenderNumPolygons++] = &piece;
    ++added_piece_count;
}

// The depth of a part that the game has not drawn: between the parts before and after it on the page. The game's own
// lie at least 2048 apart.
inline int32_t map_part_depth(const DrawnMapParts& drawn, int missing) {
    constexpr int step = 64;
    for (int distance = 1; distance < dev_world_map::part_capacity; ++distance) {
        for (const int other : {missing - distance, missing + distance}) {
            const bool is_drawn =
                other >= 0 && other < dev_world_map::part_capacity && drawn[static_cast<size_t>(other)];
            if (is_drawn) {
                return nearest_depth(*drawn[static_cast<size_t>(other)]) + (other - missing) * step;
            }
        }
    }
    return 0;
}

// The game leaves out what lies wholly beside the DS picture. Those parts of the map that the wider one shows are
// added.
inline void complete_world_map(melonDS::GPU3D& gpu, const OverworldScene& scene, int extra, bool may_add_pieces) {
    constexpr int ds_columns = 256;
    if (scene.page.map < 0 || !may_add_pieces) {
        return;
    }
    const int ds_left = extra + scene.shift, width = static_cast<int>(gpu.GetRenderWidth());
    const WorldMapPlace place(scene);
    const DrawnMapParts drawn = find_drawn_map_parts(scene, place);
    for (int i = 0; i < scene.page.count; ++i) {
        const dev_world_map::Part& part = scene.page.parts[static_cast<size_t>(i)];
        const int left = place.column(part.place.x), right = place.column(part.place.x + part.place.width);
        const bool is_in_view = right > 0 && left < width;
        // the game rounds them outward
        const bool is_beside_ds = right <= ds_left + 1 || left >= ds_left + ds_columns - 1;
        if (drawn[static_cast<size_t>(i)] || !part.is_shown || !is_in_view || !is_beside_ds) {
            continue;
        }
        const int sample = find_map_sample(scene.page, drawn, part.picture);
        if (sample >= 0) {
            add_map_part(gpu, *drawn[static_cast<size_t>(sample)], part, place, map_part_depth(drawn, i));
        }
    }
}

// Moves the map with all that stands on it. Its pieces reach far enough beyond the view for that
// (look_beyond_the_view). `may_add_pieces`: no summon with side pictures is on, which adds pieces of its own.
inline void limit_overworld_camera(melonDS::GPU3D& gpu, const OverworldScene& scene, int extra, bool may_add_pieces) {
    if (!scene.map) {
        return;
    }
    if (scene.shift) {
        move_pieces(scene.pieces.data(), scene.piece_count, scene.shift, 0);
    }
    complete_world_map(gpu, scene, extra, may_add_pieces);
}

// While the big map is on screen, the pieces of the next picture keep what lies up to one side's width beyond the view.
// Judged by the picture before: the game puts the map in place behind a black screen or an area map.
inline void look_beyond_the_view(melonDS::GPU3D& gpu) {
    const int extra = (static_cast<int>(gpu.GetRenderWidth()) - 256) / 2;
    const auto is_map = [&](const melonDS::Polygon* polygon) {
        return is_big_map_piece(*polygon, extra);
    };
    const auto end = gpu.RenderPolygonRAM.begin() + gpu.RenderNumPolygons;
    const bool has_map = extra > 0 && std::any_of(gpu.RenderPolygonRAM.begin(), end, is_map);
    const unsigned columns = has_map ? static_cast<unsigned>(extra) : 0u;
    dev_wide_clip::surroundings = {columns, dev_ui::marker_depth_min};
}

} // namespace dev_geometry
