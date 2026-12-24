#pragma once
// The sky, the fire and the wind of a Scion's summon are flat layers: one rectangle over the whole DS picture with a
// small texture that repeats. Some of them turn during the scene. This file finds such layers in the 3D engine's list
// and builds the pieces that continue one to the edges of a wider picture, with the same texture at the same slope.
// Used by SpellWings (dev_wide_effect.hpp), which puts the pieces into the list. Kept free of the engine's headers, so
// that the test can use small stand-ins for its polygons.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace scene_layers {

constexpr int ds_width = 256;
constexpr int ds_rows = 192;
constexpr unsigned max_corners = 10;     // the engine's limit after cutting a polygon at the edges of the view
constexpr int hires_steps = 16;          // HiresPosition is in sixteenths of a pixel
constexpr int texel_steps = 16;          // texture coordinates are in sixteenths of a texel

// Its polygon points at its own corners: a piece must stay where it was built.
template<class Polygon, class Vertex>
struct Piece {
    Polygon polygon{};
    std::array<Vertex, 4> corners{};
};

struct Point {
    double x, y;
};

// Twice the area of the triangle a-b-c; the sign says on which side of the line a-b the point c lies.
inline double area(Point a, Point b, Point c) {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

template<class Vertex>
Point exact_place(const Vertex& vertex) {
    return {static_cast<double>(vertex.HiresPosition[0]) / hires_steps,
            static_cast<double>(vertex.HiresPosition[1]) / hires_steps};
}

template<class Vertex>
Point pixel_place(const Vertex& vertex) {
    return {static_cast<double>(vertex.FinalPosition[0]), static_cast<double>(vertex.FinalPosition[1])};
}

template<class Polygon>
bool covers(const Polygon& polygon, Point point) {
    bool on_one_side = false, on_other_side = false;
    for (unsigned i = 0; i < polygon.NumVertices; ++i) {
        const auto& from = *polygon.Vertices[i];
        const auto& to = *polygon.Vertices[(i + 1) % polygon.NumVertices];
        const double side = area(pixel_place(from), pixel_place(to), point);
        on_one_side |= side > 0;
        on_other_side |= side < 0;
    }
    return !(on_one_side && on_other_side);
}

template<class Polygon>
bool covers_ds_picture(const Polygon& polygon, int ds_left) {
    const double left = ds_left, right = ds_left + ds_width;
    return covers(polygon, {left, 0}) && covers(polygon, {right, 0}) &&
           covers(polygon, {left, ds_rows}) && covers(polygon, {right, ds_rows});
}

// The same depth and colour everywhere.
template<class Polygon>
bool is_flat(const Polygon& polygon) {
    const auto& first = *polygon.Vertices[0];
    for (unsigned i = 1; i < polygon.NumVertices; ++i) {
        const auto& vertex = *polygon.Vertices[i];
        if (polygon.FinalZ[i] != polygon.FinalZ[0] || polygon.FinalW[i] != polygon.FinalW[0] ||
            !std::equal(vertex.FinalColor, vertex.FinalColor + 3, first.FinalColor)) {
            return false;
        }
    }
    return true;
}

inline bool is_plain_colour(uint32_t texture) {
    return ((texture >> 26) & 7u) == 0;
}

inline bool is_repeating_cloud(uint32_t texture) {
    // A creature, the meteor or a glow can cover the DS picture too, and a second one beside the first would be wrong.
    // Creatures and the meteor are paintings in direct colours; clouds, fire and wind have one of the two formats with
    // soft edges. A glow has such a format as well, but it is one quarter of a circle that is mirrored both ways.
    constexpr unsigned format_a3i5 = 1, format_a5i3 = 6;
    constexpr uint32_t repeats_both_ways = 3u << 16;
    constexpr uint32_t repeat_and_mirror = 15u << 16;
    const unsigned format = (texture >> 26) & 7u;
    return (format == format_a3i5 || format == format_a5i3) && (texture & repeat_and_mirror) == repeats_both_ways;
}

// `ds_left`: the column of the wider picture where the DS's own picture begins.
template<class Polygon>
bool is_layer(const Polygon& polygon, int ds_left) {
    // Plain white over everything is how the scene ends and how it flashes, at the end no longer see-through.
    const bool is_plain = is_plain_colour(polygon.TexParam);
    if (!is_plain && !(polygon.Translucent && is_repeating_cloud(polygon.TexParam))) {
        return false;
    }
    if (polygon.Type || polygon.Degenerate || polygon.PerspectiveProjection || polygon.IsShadow ||
        polygon.IsShadowMask || polygon.NumVertices < 4 || polygon.NumVertices > max_corners) {
        return false;
    }
    return is_flat(polygon) && covers_ds_picture(polygon, ds_left);
}

// How the texture coordinates change from one column to the next, in texel steps.
struct TextureSlope {
    double s = 0, t = 0;
};

template<class Polygon>
TextureSlope texture_slope(const Polygon& polygon) {
    const auto& origin = *polygon.Vertices[0];
    unsigned best_a = 1, best_b = 2; // the corners with the largest triangle give the most exact slope
    double best_area = 0;
    for (unsigned a = 1; a < polygon.NumVertices; ++a) {
        for (unsigned b = a + 1; b < polygon.NumVertices; ++b) {
            const double size = area(exact_place(origin), exact_place(*polygon.Vertices[a]),
                                     exact_place(*polygon.Vertices[b]));
            if (std::abs(size) > std::abs(best_area)) {
                best_area = size;
                best_a = a;
                best_b = b;
            }
        }
    }
    if (best_area == 0) {
        return {};
    }
    const auto& corner_a = *polygon.Vertices[best_a];
    const auto& corner_b = *polygon.Vertices[best_b];
    const double a_down = exact_place(corner_a).y - exact_place(origin).y;
    const double b_down = exact_place(corner_b).y - exact_place(origin).y;
    const auto per_column = [&](int axis) {
        const double a_change = corner_a.TexCoords[axis] - origin.TexCoords[axis];
        const double b_change = corner_b.TexCoords[axis] - origin.TexCoords[axis];
        return (a_change * b_down - b_change * a_down) / best_area;
    };
    return {per_column(0), per_column(1)};
}

// Texture coordinates have 16 bits. A piece far outside may pass them; a whole number of repeats less looks the same.
template<class Vertex>
bool store_texture_places(std::array<Vertex, 4>& corners, const std::array<std::array<double, 2>, 4>& places,
                          uint32_t texture) {
    for (size_t axis = 0; axis < 2; ++axis) {
        const int texels = 8 << ((texture >> (axis ? 23 : 20)) & 7u); // the texture's width or height
        const int period = texels * texel_steps;
        double lowest = places[0][axis], highest = lowest;
        for (const auto& place : places) {
            lowest = std::min(lowest, place[axis]);
            highest = std::max(highest, place[axis]);
        }
        double repeats = 0;
        if (lowest < INT16_MIN || highest > INT16_MAX) {
            repeats = std::round((lowest + highest) / 2 / period);
        }
        if (lowest - repeats * period < INT16_MIN || highest - repeats * period > INT16_MAX) {
            return false;
        }
        for (size_t i = 0; i < corners.size(); ++i) {
            corners[i].TexCoords[axis] = static_cast<int16_t>(std::lround(places[i][axis] - repeats * period));
        }
    }
    return true;
}

// The engine wants to know the highest and the lowest corner; of two equally low ones the right one.
template<class Polygon, class Vertex>
void set_ends(Piece<Polygon, Vertex>& piece) {
    unsigned top = 0, bottom = 0;
    for (unsigned i = 0; i < piece.corners.size(); ++i) {
        const auto& place = piece.corners[i].FinalPosition;
        const auto& lowest = piece.corners[bottom].FinalPosition;
        if (place[1] < piece.corners[top].FinalPosition[1]) {
            top = i;
        }
        if (place[1] > lowest[1] || (place[1] == lowest[1] && place[0] > lowest[0])) {
            bottom = i;
        }
        piece.polygon.Vertices[i] = &piece.corners[i];
    }
    piece.polygon.VTop = top;
    piece.polygon.VBottom = bottom;
    piece.polygon.XTop = piece.corners[top].FinalPosition[0];
    piece.polygon.YTop = piece.corners[top].FinalPosition[1];
    piece.polygon.XBottom = piece.corners[bottom].FinalPosition[0];
    piece.polygon.YBottom = piece.corners[bottom].FinalPosition[1];
}

// The piece between one edge of the layer (from `upper` to `lower`) and the picture's edge at column `outer`.
template<class Polygon, class Vertex>
bool make_piece(Piece<Polygon, Vertex>& piece, const Polygon& layer, const Vertex& upper, const Vertex& lower,
                TextureSlope slope, bool is_left, int outer) {
    struct Corner {
        const Vertex* from;
        bool is_outer;
    };
    // Top left, bottom left, bottom right, top right; the other way round for a layer seen from behind.
    std::array<Corner, 4> order{{{&upper, is_left}, {&lower, is_left}, {&lower, !is_left}, {&upper, !is_left}}};
    if (!layer.FacingView) {
        std::reverse(order.begin(), order.end());
    }
    piece.polygon = layer;
    piece.polygon.NumVertices = 4;
    std::array<std::array<double, 2>, 4> texture_places{};
    for (size_t i = 0; i < order.size(); ++i) {
        const Vertex& from = *order[i].from;
        Vertex& corner = piece.corners[i];
        corner = from;
        double columns = 0;
        if (order[i].is_outer) {
            columns = outer - exact_place(from).x;
            corner.FinalPosition[0] = outer;
            corner.HiresPosition[0] = outer * hires_steps;
        }
        texture_places[i] = {from.TexCoords[0] + slope.s * columns, from.TexCoords[1] + slope.t * columns};
    }
    set_ends(piece);
    return store_texture_places(piece.corners, texture_places, layer.TexParam);
}

// Builds the pieces that continue `layer` to both edges of the picture and returns how many. A turned layer has a
// corner in its side, so one side can need more than one piece. `pieces` has room for one per corner (max_corners).
template<class Polygon, class Vertex>
unsigned continue_layer(const Polygon& layer, int picture_width, Piece<Polygon, Vertex>* pieces) {
    const TextureSlope slope = texture_slope(layer);
    Point middle{0, 0};
    for (unsigned i = 0; i < layer.NumVertices; ++i) {
        const Point corner = pixel_place(*layer.Vertices[i]);
        middle.x += corner.x / layer.NumVertices;
        middle.y += corner.y / layer.NumVertices;
    }
    unsigned count = 0;
    for (unsigned i = 0; i < layer.NumVertices; ++i) {
        const Vertex* upper = layer.Vertices[i];
        const Vertex* lower = layer.Vertices[(i + 1) % layer.NumVertices];
        if (upper->FinalPosition[1] == lower->FinalPosition[1]) {
            continue; // along the top or the bottom of the picture
        }
        if (upper->FinalPosition[1] > lower->FinalPosition[1]) {
            std::swap(upper, lower);
        }
        const bool is_left = area(pixel_place(*upper), pixel_place(*lower), middle) < 0;
        const int outer = is_left ? 0 : picture_width;
        if (upper->FinalPosition[0] == outer && lower->FinalPosition[0] == outer) {
            continue; // the layer reaches the picture's edge by itself here
        }
        if (make_piece(pieces[count], layer, *upper, *lower, slope, is_left, outer)) {
            ++count;
        }
    }
    return count;
}

} // namespace scene_layers
