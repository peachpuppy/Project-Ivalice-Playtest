// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The background of a battle beside the DS picture, in 16:9. Some of it ends there although the game has more:
//
// - The sky. Where the map covers a part of it on the DS screen, the game sends no piece, and widen_backdrop()
//   (dev_geometry_backdrop.hpp) has nothing to draw out. Beside that screen the map is often not in front, and the
//   picture was black. The game's own list of the sky's colours (dev_battle_sky.hpp) says what belongs there.
// - A pattern of tiles just before the sky, with the same holes (dev_wide_tiles.hpp).
// - The clouds, some behind the map and some in front of it. Each layer is a see-through square that turns, with a
//   texture that repeats, just large enough for the DS picture. It goes on with the same texture at the same slope
//   (dev_scene_layers.hpp). While a box is open, the game cuts the clouds in front of the map into upright pieces
//   around that box; then the outermost pieces go on, and what was left out is filled (dev_wide_cut_layer.hpp).
// - Other weather that is made the same way, such as rain. It ends exactly at the edges of the DS picture.
//
// All new pieces but the fillings lie in the columns beside the DS picture. They are put into the list of one picture,
// each at its place in the game's order, and taken out before the engine uses its list again. dev_geometry.cpp calls
// this.
#include "GPU3D.h"
#include "dev_battle_sky.hpp"
#include "dev_scene_layers.hpp"
#include "dev_ui_card.hpp"
#include "dev_wide_cut_layer.hpp"
#include "dev_wide_tiles.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>

namespace wide_background {

constexpr int32_t mist_depth = 1310208; // the game's own depth of the clouds in front of the map

// How far a piece of the sky is from what the memory describes, in the engine's colour steps (0 to 511).
inline int colour_distance(const melonDS::Polygon& piece, const battle_sky::Sky& sky) {
    if (!sky.is_drawn()) {
        return INT32_MAX;
    }
    int distance = 0;
    for (unsigned i = 0; i < piece.NumVertices; ++i) {
        const melonDS::Vertex& corner = *piece.Vertices[i];
        const battle_sky::Colour expected = sky.colour_at(corner.FinalPosition[1]);
        for (size_t channel = 0; channel < expected.size(); ++channel) {
            distance = std::max(distance, std::abs(corner.FinalColor[channel] - expected[channel]));
        }
    }
    return distance;
}

inline bool is_sky_piece(const melonDS::Polygon& piece) {
    return !piece.Degenerate && !piece.Translucent && !piece.PerspectiveProjection && piece.NumVertices == 4 &&
           scene_layers::is_plain_colour(piece.TexParam) && piece.FinalZ[0] == sky_depth;
}

// Clouds, mist and rain. Everything nearer is a display of the game.
inline bool is_cloud(const melonDS::Polygon& piece) {
    const int32_t depth = piece.FinalZ[0];
    return piece.Translucent && scene_layers::is_repeating_cloud(piece.TexParam) && depth >= dev_ui::display_depth &&
           depth < sky_depth;
}

// Two pieces of one layer look the same but for the number that each piece has.
inline bool have_one_look(const melonDS::Polygon& a, const melonDS::Polygon& b) {
    constexpr uint32_t polygon_number = 63u << 24;
    return ((a.Attr ^ b.Attr) & ~polygon_number) == 0 && a.TexParam == b.TexParam && a.TexPalette == b.TexPalette &&
           a.FinalZ[0] == b.FinalZ[0] &&
           std::equal(a.Vertices[0]->FinalColor, a.Vertices[0]->FinalColor + 3, b.Vertices[0]->FinalColor);
}

class Strips {
    using Piece = scene_layers::Piece<melonDS::Polygon, melonDS::Vertex>;
    static constexpr unsigned max_pieces = 64;

    std::array<Piece, max_pieces> pieces{};
    std::array<unsigned, max_pieces> places{}; // the piece goes before this one of the game's list
    unsigned count = 0;
    decltype(melonDS::GPU3D::RenderPolygonRAM) originals{};
    unsigned original_count = 0; // 0: nothing is added
    // As the memory described them when the game sent the list that is shown, and the sky one list earlier: the game
    // sets the colours of the next picture first, so in a flash the earlier ones belong to this list.
    bool is_map_shown = false;
    battle_sky::Sky sky, earlier_sky;

public:
    unsigned long long sky_pictures = 0, cloud_pictures = 0, other_pictures = 0;

    unsigned guest_count(unsigned count_now) const { return original_count ? original_count : count_now; }

    // The game's own list, for a snapshot. The picture's own restore() still follows.
    void snapshot_originals(melonDS::GPU3D& gpu) const {
        if (original_count) {
            std::copy_n(originals.begin(), original_count, gpu.RenderPolygonRAM.begin());
            gpu.RenderNumPolygons = original_count;
        }
    }

    void restore(melonDS::GPU3D& gpu) {
        snapshot_originals(gpu);
        original_count = 0;
    }

    void reset() {
        original_count = 0;
        is_map_shown = false;
        sky = earlier_sky = {};
    }

    // After widen_backdrop(). `is_new_list`: the game has just sent this list. Otherwise the last one is shown again,
    // and the memory may have gone on already. `is_taken` names layers that somebody else continues.
    template<class IsTaken>
    void install(melonDS::GPU3D& gpu, const uint8_t* main_memory, bool is_new_list, IsTaken is_taken) {
        if (is_new_list) {
            const battle_sky::Memory memory(main_memory);
            is_map_shown = battle_sky::is_map_shown(memory);
            earlier_sky = sky;
            sky = battle_sky::read(memory);
        }
        const int width = static_cast<int>(gpu.GetRenderWidth());
        const int side = (width - scene_layers::ds_width) / 2;
        count = 0;
        if (!is_map_shown || side <= 0 || original_count || !gpu.RenderNumPolygons ||
            gpu.RenderNumPolygons + max_pieces > gpu.RenderPolygonRAM.size()) {
            return; // titles and story pictures have see-through layers of their own
        }
        BothStrips strips{{{0, side, {}}, {width - side, width, {}}}};
        if (const battle_sky::Sky* shown = find_shown_sky(gpu, strips)) {
            add_sky(gpu, *shown, strips);
            add_tiles(gpu, strips);
        }
        add_clouds(gpu, side, width, is_taken);
        if (count) {
            insert(gpu);
        }
    }

private:
    // The game's own pieces of the sky say which of the two descriptions belongs to this list, and which rows of the
    // strips are filled. Returns nothing when neither fits: this is another background.
    const battle_sky::Sky* find_shown_sky(const melonDS::GPU3D& gpu, BothStrips& strips) {
        constexpr int tolerance = 32; // two of the colours' five-bit steps, because the game rounds cuts down
        int distance = 0, earlier_distance = 0;
        bool has_pieces = false;
        for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
            const melonDS::Polygon& piece = *gpu.RenderPolygonRAM[i];
            if (!is_sky_piece(piece)) {
                continue;
            }
            has_pieces = true;
            distance = std::max(distance, colour_distance(piece, sky));
            earlier_distance = std::max(earlier_distance, colour_distance(piece, earlier_sky));
            for (Strip& strip : strips) {
                strip.add(box_of(piece));
            }
        }
        if (!has_pieces) { // a summon can begin with the map alone; only behind the map the sky is still there
            return sky.is_all_behind_map ? &sky : nullptr;
        }
        if (earlier_sky.is_drawn() && earlier_distance <= std::min(distance, tolerance)) {
            return &earlier_sky;
        }
        if (!sky.is_drawn()) {
            return nullptr;
        }
        other_pictures += distance > tolerance;
        return distance > tolerance ? nullptr : &sky;
    }

    void add_sky(const melonDS::GPU3D& gpu, const battle_sky::Sky& shown, const BothStrips& strips) {
        const unsigned before = count;
        unsigned first_see_through = 0;
        while (first_see_through < gpu.RenderNumPolygons &&
               !gpu.RenderPolygonRAM[first_see_through]->Translucent) {
            ++first_see_through;
        }
        // Behind the game's own pieces of the sky: of two equally far ones the first stays. So the new ones show only
        // where the game has sent none. A strip without a gap gets none at all: the clan's room is such a map, and
        // dev_roster_floor.hpp must find the game's own pieces only.
        int top = 0;
        for (unsigned i = 0; i <= shown.count && top < battle_sky::ds_rows; ++i) {
            const int end = i < shown.count ? std::min(shown.rows[i].y, battle_sky::ds_rows) : battle_sky::ds_rows;
            if (end <= top) {
                continue;
            }
            for (const Strip& strip : strips) {
                if (strip.has_gap(top, end)) {
                    add_sky_piece(first_see_through, shown, strip, top, end);
                }
            }
            top = end;
        }
        sky_pictures += count > before;
    }

    void add_tiles(const melonDS::GPU3D& gpu, const BothStrips& sky_strips) {
        for (unsigned i = 0; i < gpu.RenderNumPolygons;) {
            if (!TileLayer::is_tile(*gpu.RenderPolygonRAM[i])) {
                ++i;
                continue;
            }
            TileLayer layer;
            const unsigned end = layer.read(gpu, i);
            BothStrips own{};
            if (layer.fills_as(sky_strips, own) && layer.is_one_pattern()) {
                for (const Strip& strip : own) {
                    fill_gaps(layer, strip, end);
                }
            }
            i = end;
        }
    }

    void fill_gaps(const TileLayer& layer, const Strip& strip, unsigned place) {
        int top = 0;
        while (top < battle_sky::ds_rows && count < max_pieces) {
            if (!strip.has_gap(top, top + 1)) {
                ++top;
                continue;
            }
            int bottom = top + 1;
            while (bottom < battle_sky::ds_rows && strip.has_gap(bottom, bottom + 1)) {
                ++bottom;
            }
            if (layer.make_tile(pieces[count], strip, top, bottom)) {
                places[count++] = place;
            }
            top = bottom;
        }
    }

    void add_sky_piece(unsigned place, const battle_sky::Sky& shown, const Strip& strip, int top, int bottom) {
        constexpr uint32_t opaque = 31u << 16;
        constexpr uint32_t both_sides = 3u << 6;
        Piece& piece = pieces[count];
        piece.polygon = {};
        piece.polygon.NumVertices = 4;
        piece.polygon.Attr = opaque | both_sides;
        piece.polygon.FacingView = true;
        for (unsigned i = 0; i < 4; ++i) { // top left, bottom left, bottom right, top right
            const int x = i >= 2 ? strip.right : strip.left;
            const int y = i == 1 || i == 2 ? bottom : top;
            melonDS::Vertex& corner = piece.corners[i];
            corner = {};
            corner.FinalPosition[0] = x;
            corner.FinalPosition[1] = y;
            corner.HiresPosition[0] = x * scene_layers::hires_steps;
            corner.HiresPosition[1] = y * scene_layers::hires_steps;
            const battle_sky::Colour colour = shown.colour_at(y);
            std::copy(colour.begin(), colour.end(), corner.FinalColor);
            piece.polygon.FinalZ[i] = sky_depth;
            piece.polygon.FinalW[i] = 4096;
        }
        scene_layers::set_ends(piece);
        places[count++] = place;
    }

    template<class IsTaken>
    void add_clouds(const melonDS::GPU3D& gpu, int side, int width, IsTaken is_taken) {
        const unsigned before = count;
        for (unsigned i = 0; i < gpu.RenderNumPolygons;) {
            const melonDS::Polygon& layer = *gpu.RenderPolygonRAM[i];
            if (!is_cloud(layer) || is_taken(layer, side)) {
                ++i;
            } else if (scene_layers::is_layer(layer, side)) {
                add_whole_layer(layer, ++i, width);
            } else {
                i = add_cut_layer(gpu, i, side, width);
            }
        }
        cloud_pictures += count > before;
    }

    void add_whole_layer(const melonDS::Polygon& layer, unsigned place, int width) {
        if (count + scene_layers::max_corners > max_pieces) {
            return;
        }
        const unsigned added = scene_layers::continue_layer(layer, width, &pieces[count]);
        std::fill_n(places.begin() + count, added, place);
        count += added;
    }

    // The pieces of a layer follow each other and lie side by side; the first one that lies over another belongs to
    // the next layer. Returns the place after the last one.
    unsigned add_cut_layer(const melonDS::GPU3D& gpu, unsigned first, int side, int width) {
        const melonDS::Polygon& first_piece = *gpu.RenderPolygonRAM[first];
        std::array<Box, max_cut_pieces> boxes{};
        Box whole;
        unsigned end = first;
        for (; end < gpu.RenderNumPolygons && end - first < max_cut_pieces; ++end) {
            const melonDS::Polygon& piece = *gpu.RenderPolygonRAM[end];
            const UprightPiece cut(piece);
            const auto known_end = boxes.begin() + (end - first);
            if (!is_cloud(piece) || !cut.is_upright() || !have_one_look(piece, first_piece) ||
                std::any_of(boxes.begin(), known_end, [&](const Box& box) { return box.overlaps(cut.box); })) {
                break;
            }
            *known_end = cut.box;
            whole.add(cut.box);
        }
        const bool covers_ds_picture = whole.left <= side && whole.right >= width - side && whole.top <= 0 &&
                                       whole.bottom >= battle_sky::ds_rows;
        if (covers_ds_picture) {
            for (unsigned i = first; i < end; ++i) {
                add_outer_sides(*gpu.RenderPolygonRAM[i], i + 1, whole, width);
            }
            fill_holes(gpu, first, end, boxes.data(), whole, width);
        }
        return std::max(end, first + 1);
    }

    // Fills what the game has left out behind a box, up to the picture's edge where the box stood at the layer's edge.
    void fill_holes(const melonDS::GPU3D& gpu, unsigned first, unsigned end, const Box* boxes, const Box& whole,
                    int width) {
        const auto size_of = [](const Box& box) { return (box.right - box.left) * (box.bottom - box.top); };
        const Box* largest = std::max_element(
            boxes, boxes + (end - first), [&](const Box& a, const Box& b) { return size_of(a) < size_of(b); });
        const melonDS::Polygon& pattern = *gpu.RenderPolygonRAM[first + static_cast<unsigned>(largest - boxes)];
        const Holes holes = find_holes(whole, boxes, end - first);
        for (unsigned i = 0; i < holes.count && count < max_pieces; ++i) {
            Box place = holes.boxes[i];
            place.left = place.left == whole.left ? 0 : place.left;
            place.right = place.right == whole.right ? width : place.right;
            if (make_filling(pieces[count], pattern, place)) {
                places[count++] = end;
            }
        }
    }

    void add_outer_sides(const melonDS::Polygon& piece, unsigned place, const Box& whole, int width) {
        const UprightPiece cut(piece);
        const scene_layers::TextureSlope slope = scene_layers::texture_slope(piece);
        for (const bool is_left : {true, false}) {
            const int own_edge = is_left ? cut.box.left : cut.box.right;
            const int layer_edge = is_left ? whole.left : whole.right;
            const int outer = is_left ? 0 : width;
            if (own_edge != layer_edge || own_edge == outer || count == max_pieces) {
                continue;
            }
            const auto& [upper, lower] = cut.corners[is_left ? 0 : 1];
            if (scene_layers::make_piece(pieces[count], piece, *upper, *lower, slope, is_left, outer)) {
                places[count++] = place;
            }
        }
    }

    void insert(melonDS::GPU3D& gpu) {
        original_count = gpu.RenderNumPolygons;
        std::copy_n(gpu.RenderPolygonRAM.begin(), original_count, originals.begin());
        unsigned next = 0;
        for (unsigned i = 0; i <= original_count; ++i) {
            for (unsigned piece = 0; piece < count; ++piece) {
                if (places[piece] == i) {
                    gpu.RenderPolygonRAM[next++] = &pieces[piece].polygon;
                }
            }
            if (i < original_count) {
                gpu.RenderPolygonRAM[next++] = originals[i];
            }
        }
        gpu.RenderNumPolygons = next;
    }
};

} // namespace wide_background
