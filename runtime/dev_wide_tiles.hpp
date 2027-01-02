// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// A pattern of tiles just before a battle's sky, such as the wall of a cave. The game leaves out the same rectangles
// of it as of the sky, where the map covers them on the DS screen. In 16:9 the strips beside that picture show the
// hole. The layer goes on there: its tiles are one pattern that repeats, so any of them tells how the rest looks.
// Used by dev_wide_background.hpp, after widen_backdrop() has drawn the tiles at the DS edges on.
#include "GPU3D.h"
#include "dev_scene_layers.hpp"

#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace wide_background {

constexpr int32_t sky_depth = 16776704;  // the game's own depth of the sky, behind everything else
constexpr int32_t tile_depth = 16760000; // layers that belong to the sky are at least this far away

struct Box {
    int left = INT32_MAX, top = INT32_MAX, right = INT32_MIN, bottom = INT32_MIN;

    void add(const Box& other) {
        left = std::min(left, other.left);
        top = std::min(top, other.top);
        right = std::max(right, other.right);
        bottom = std::max(bottom, other.bottom);
    }
    bool overlaps(const Box& other) const {
        return left < other.right && other.left < right && top < other.bottom && other.top < bottom;
    }
};

inline Box box_of(const melonDS::Polygon& piece) {
    Box box;
    for (unsigned i = 0; i < piece.NumVertices; ++i) {
        const auto& place = piece.Vertices[i]->FinalPosition;
        box.add({place[0], place[1], place[0], place[1]});
    }
    return box;
}

// An upright rectangle: its place and its corners [right][bottom]. Without a corner it is something else.
struct UprightPiece {
    Box box;
    const melonDS::Vertex* corners[2][2]{};

    UprightPiece() = default;
    explicit UprightPiece(const melonDS::Polygon& piece) {
        if (piece.Type || piece.Degenerate || piece.PerspectiveProjection || piece.NumVertices != 4 ||
            !scene_layers::is_flat(piece)) {
            return;
        }
        box = box_of(piece);
        for (unsigned i = 0; i < 4; ++i) {
            const auto& place = piece.Vertices[i]->FinalPosition;
            if ((place[0] == box.left || place[0] == box.right) && (place[1] == box.top || place[1] == box.bottom)) {
                corners[place[0] == box.right][place[1] == box.bottom] = piece.Vertices[i];
            }
        }
    }
    bool is_upright() const { return corners[0][0] && corners[0][1] && corners[1][0] && corners[1][1]; }

    // The texture's place at a column or a row, also outside the piece.
    double column_texel(double x) const {
        const double first = corners[0][0]->TexCoords[0], last = corners[1][0]->TexCoords[0];
        return first + (last - first) * (x - box.left) / (box.right - box.left);
    }
    double row_texel(double y) const {
        const double first = corners[0][0]->TexCoords[1], last = corners[0][1]->TexCoords[1];
        return first + (last - first) * (y - box.top) / (box.bottom - box.top);
    }
};

// The rows of one strip that pieces fill from its outer edge to the DS picture.
struct Strip {
    int left, right;
    std::bitset<scene_layers::ds_rows> filled;

    void add(const Box& box) {
        if (box.left > left || box.right < right) {
            return;
        }
        for (int y = std::max(box.top, 0); y < std::min(box.bottom, scene_layers::ds_rows); ++y) {
            filled.set(static_cast<size_t>(y));
        }
    }
    bool has_gap(int top, int bottom) const {
        for (int y = top; y < bottom; ++y) {
            if (!filled.test(static_cast<size_t>(y))) {
                return true;
            }
        }
        return false;
    }
};
using BothStrips = std::array<Strip, 2>;

constexpr uint32_t repeats_both_ways = 3u << 16;

// Two pieces of one layer look the same. widen_backdrop() lets the texture of the ones at the edges repeat.
inline bool is_same_pattern(const melonDS::Polygon& a, const melonDS::Polygon& b) {
    return a.Attr == b.Attr && ((a.TexParam ^ b.TexParam) & ~repeats_both_ways) == 0 && a.TexPalette == b.TexPalette &&
           a.FinalZ[0] == b.FinalZ[0] &&
           std::equal(a.Vertices[0]->FinalColor, a.Vertices[0]->FinalColor + 3, b.Vertices[0]->FinalColor);
}

class TileLayer {
    static constexpr unsigned max_tiles = 64;

    std::array<const melonDS::Polygon*, max_tiles> polygons{};
    std::array<UprightPiece, max_tiles> tiles{};
    unsigned count = 0;

public:
    static bool is_tile(const melonDS::Polygon& piece) {
        const int32_t depth = piece.FinalZ[0];
        return piece.Translucent && !scene_layers::is_plain_colour(piece.TexParam) && depth >= tile_depth &&
               depth < sky_depth && UprightPiece(piece).is_upright();
    }

    // Reads the layer that begins at `first` and returns the place after its last piece.
    unsigned read(const melonDS::GPU3D& gpu, unsigned first) {
        count = 0;
        unsigned i = first;
        for (; i < gpu.RenderNumPolygons && count < max_tiles; ++i) {
            const melonDS::Polygon& piece = *gpu.RenderPolygonRAM[i];
            if (!is_tile(piece) || !is_same_pattern(piece, *gpu.RenderPolygonRAM[first])) {
                break;
            }
            polygons[count] = &piece;
            tiles[count++] = UprightPiece(piece);
        }
        return i;
    }

    // Each tile shows the texture where a repeating one would. A single picture at this depth is no pattern: it does
    // not pass fills_as() below.
    bool is_one_pattern() const {
        const uint32_t texture = polygons[0]->TexParam;
        const int columns = (8 << ((texture >> 20) & 7u)) * scene_layers::texel_steps;
        const int rows = (8 << ((texture >> 23) & 7u)) * scene_layers::texel_steps;
        const auto is_near = [](double a, double b, int period) { // up to one texel: the game rounds
            return std::abs(std::remainder(a - b, period)) <= scene_layers::texel_steps;
        };
        return std::all_of(tiles.begin(), tiles.begin() + count, [&](const UprightPiece& tile) {
            const Box& box = tile.box;
            return is_near(tiles[0].column_texel(box.left), tile.column_texel(box.left), columns) &&
                   is_near(tiles[0].row_texel(box.top), tile.row_texel(box.top), rows);
        });
    }

    // Whether the layer fills the strips in all rows where the sky does. `own` becomes the rows that it fills.
    bool fills_as(const BothStrips& sky, BothStrips& own) const {
        bool has_rows = false;
        for (size_t side = 0; side < own.size(); ++side) {
            own[side] = {sky[side].left, sky[side].right, {}};
            for (unsigned i = 0; i < count; ++i) {
                own[side].add(tiles[i].box);
            }
            if ((sky[side].filled & ~own[side].filled).any()) {
                return false;
            }
            has_rows |= sky[side].filled.any();
        }
        return has_rows;
    }

    // The missing rows from `top` to `bottom`. The nearest tile gives the texture, so that no seam shows.
    template<class Piece>
    bool make_tile(Piece& piece, const Strip& strip, int top, int bottom) const {
        const auto distance = [&](const UprightPiece& tile) {
            const int rows = std::max({0, top - tile.box.bottom, tile.box.top - bottom});
            const bool is_at_strip = tile.box.left <= strip.left && tile.box.right >= strip.right;
            return 2 * rows + !is_at_strip;
        };
        const auto nearest = std::min_element(tiles.begin(), tiles.begin() + count,
                                              [&](const auto& a, const auto& b) { return distance(a) < distance(b); });
        const melonDS::Polygon& model = *polygons[static_cast<size_t>(nearest - tiles.begin())];
        piece.polygon = model;
        piece.polygon.TexParam |= repeats_both_ways;
        std::array<std::array<double, 2>, 4> texture_places{};
        for (unsigned i = 0; i < 4; ++i) {
            melonDS::Vertex& corner = piece.corners[i];
            corner = *model.Vertices[i];
            const int x = corner.FinalPosition[0] == nearest->box.right ? strip.right : strip.left;
            const int y = corner.FinalPosition[1] == nearest->box.bottom ? bottom : top;
            corner.FinalPosition[0] = x;
            corner.FinalPosition[1] = y;
            corner.HiresPosition[0] = x * scene_layers::hires_steps;
            corner.HiresPosition[1] = y * scene_layers::hires_steps;
            texture_places[i] = {nearest->column_texel(x), nearest->row_texel(y)};
        }
        scene_layers::set_ends(piece);
        return scene_layers::store_texture_places(piece.corners, texture_places, model.TexParam);
    }
};

} // namespace wide_background
