#pragma once
// The intro that plays when the title is left alone shows one page for each of the seven races: a large figure, its
// shadows, the race's name, a text and some plain bars. This file lays such a page out for the 16:9 picture.
// dev_geometry.cpp calls Layout::apply() once for each picture, before the 3D pieces are drawn. Classic is not touched.
//
// Why the page cannot simply stand in the middle: the edge of the DS screen hides the straight cut in which each
// figure's drawing ends on the left, and the ends of the plain strips. In the wider picture all of that would be seen.
// So the figure and its shadows go with the left edge of the picture, the name, the text and the bars go with the right
// edge, and the plain strips reach from edge to edge. A piece goes the same way in every picture of a page, so each
// slide stays the game's own movement.
#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace race_pages {

// The pieces lie flat over the battle, at six depths with even steps between them, read from recorded pictures. The
// battle behind the page is never nearer than 13 million. The game hands the depths out in the order it draws, and that
// order is different from page to page and from language to language. So a depth says that a piece belongs to a page, but
// never which piece it is.
constexpr int32_t nearest_piece_depth = 1703424;
constexpr int32_t piece_depth_step = 655360;
constexpr int32_t furthest_piece_depth = nearest_piece_depth + 5 * piece_depth_step;
// Each line of the text has its own depth between these two.
constexpr int32_t nearest_text_depth = 550000;
constexpr int32_t furthest_text_depth = 580000;
// Everything nearer than this belongs to a page, a card or a window, never to a scene.
constexpr int32_t furthest_ui_depth = 3000000;

constexpr int ds_width = 256;
// Text that stands this far outside the DS screen is still on its way in.
constexpr int arriving_distance = 16;
// The renderer also keeps every corner in sixteenths of a pixel, and texture columns are always in sixteenths.
constexpr int fine_steps = 16;

enum class Kind { other, text, figure, part, strip };

// The texture word of the DS holds the format in bits 26 to 28 and the size in bits 20 to 25 (8 shifted left by each).
constexpr bool has_page_texture(uint32_t texture, unsigned width_shift, unsigned height_shift) {
    constexpr unsigned translucent_format = 1; // 3 bits of transparency, 5 bits of colour
    return ((texture >> 26) & 7) == translucent_format
        && ((texture >> 20) & 7) == width_shift
        && ((texture >> 23) & 7) == height_shift;
}

constexpr bool is_piece_depth(int32_t depth) {
    return depth >= nearest_piece_depth && depth <= furthest_piece_depth
        && (depth - nearest_piece_depth) % piece_depth_step == 0;
}

// Every page has two textures. The larger one, 128 x 256, holds the figure and its shadows. The other, 128 x 128, holds
// the name, the names of the bars and the bars. The plain strips take their colour from a single column of it.
constexpr Kind kind_of(int32_t depth, uint32_t texture, int texture_width, bool is_letter) {
    if (depth >= nearest_text_depth && depth <= furthest_text_depth) {
        return is_letter ? Kind::text : Kind::other;
    }
    if (!is_piece_depth(depth)) {
        return Kind::other;
    }
    if (has_page_texture(texture, 4, 5)) {
        return Kind::figure;
    }
    if (!has_page_texture(texture, 4, 4)) {
        return Kind::other;
    }
    const bool is_plain = texture_width <= fine_steps;
    return is_plain ? Kind::strip : Kind::part;
}

// Where a corner goes. Both columns count from the left edge of the DS screen. `side_width` is what the 16:9 picture
// adds on each side.
constexpr int wide_column(Kind kind, int ds_column, int side_width) {
    if (kind == Kind::figure) {
        return ds_column - side_width;
    }
    const bool is_left_end = ds_column <= 0;
    if (kind == Kind::strip && is_left_end) {
        return std::min(ds_column, -side_width);
    }
    return ds_column + side_width;
}

struct LeftEnd {
    int column = 0;
    int texture_column = 0;
};

// The name comes in many times its size, cut off by the left edge of the picture. Moved to the right, that cut would
// come into view. So its left end goes back out as far as the drawing reaches, at the scale it is drawn in.
constexpr LeftEnd left_end_of_name(int left, int right, int texture_left, int texture_right, int side_width) {
    const int width = right - left;
    const int texture_width = texture_right - texture_left;
    const bool is_cut_off = left == -side_width;
    if (!is_cut_off || width <= 0 || texture_width <= 0) {
        return {left + side_width, texture_left};
    }
    const int hidden_columns = std::max(0, texture_left * width / texture_width);
    const int added_columns = std::min(side_width, hidden_columns);
    return {left + side_width - added_columns, texture_left - added_columns * texture_width / width};
}

template <class Polygon, class Vertex>
class Layout {
public:
    // Lays the page out. Without a page it changes nothing and answers false. The pieces have to stand where the game
    // put them, also when a picture is shown again; dev_list_again.hpp sees to that.
    template <class PolygonList, class IsLetter>
    bool apply(const PolygonList& polygons, unsigned count, int side_width, IsLetter is_letter) {
        if (!plan(polygons, count, side_width, is_letter)) {
            return false;
        }
        keep_one_move_for_each_corner();
        for (Polygon* piece : pieces) {
            piece->XTop = new_column(piece->Vertices[piece->VTop]);
            piece->XBottom = new_column(piece->Vertices[piece->VBottom]);
        }
        for (const Move& move : moves) {
            move.corner->FinalPosition[0] = move.column;
            move.corner->HiresPosition[0] = move.fine_column;
            move.corner->TexCoords[0] = move.texture_column;
        }
        return true;
    }

private:
    struct Move {
        Vertex* corner;
        int32_t column;
        int32_t fine_column;
        int16_t texture_column;
    };
    struct Extent {
        int left = INT_MAX;
        int right = INT_MIN;
        int texture_left = 0;
        int texture_right = 0;
    };

    std::vector<Move> moves;
    std::vector<Polygon*> pieces;

    // Collects where everything goes. False: this is not a race page.
    template <class PolygonList, class IsLetter>
    bool plan(const PolygonList& polygons, unsigned count, int side_width, IsLetter is_letter) {
        moves.clear();
        pieces.clear();
        bool has_page_piece = false;
        bool has_other_ui = false;
        bool has_arriving_text = false;
        for (unsigned i = 0; i < count; ++i) {
            Polygon* polygon = polygons[i];
            if (polygon->Degenerate || !polygon->NumVertices || polygon->FinalZ[0] > furthest_piece_depth) {
                continue;
            }
            const Extent extent = extent_of(*polygon, side_width);
            const int texture_width = std::abs(extent.texture_right - extent.texture_left);
            const Kind kind = is_flat(*polygon)
                ? kind_of(polygon->FinalZ[0], polygon->TexParam, texture_width, is_letter(polygon)) : Kind::other;
            if (kind == Kind::other) {
                has_other_ui |= polygon->FinalZ[0] < furthest_ui_depth;
                continue;
            }
            has_page_piece |= kind == Kind::figure || kind == Kind::strip;
            has_arriving_text |= kind == Kind::text && extent.left >= ds_width + arriving_distance;
            plan_piece(*polygon, kind, extent, side_width);
        }
        // The text sets out a few pictures before the rest of its page: letters alone, coming in from the right.
        const bool is_text_ahead_of_page = has_arriving_text && !has_other_ui;
        return has_page_piece || is_text_ahead_of_page;
    }

    void plan_piece(Polygon& polygon, Kind kind, const Extent& extent, int side_width) {
        LeftEnd left_end{wide_column(kind, extent.left, side_width), extent.texture_left};
        if (kind == Kind::part) {
            left_end = left_end_of_name(extent.left, extent.right,
                                        extent.texture_left, extent.texture_right, side_width);
        }
        for (unsigned i = 0; i < polygon.NumVertices; ++i) {
            Vertex& corner = *polygon.Vertices[i];
            const int ds_column = corner.FinalPosition[0] - side_width;
            const bool is_at_left_end = ds_column == extent.left;
            const int target = is_at_left_end ? left_end.column : wide_column(kind, ds_column, side_width);
            const int texture_column = is_at_left_end ? left_end.texture_column : corner.TexCoords[0];
            moves.push_back({&corner, target + side_width,
                             corner.HiresPosition[0] + (target - ds_column) * fine_steps,
                             static_cast<int16_t>(texture_column)});
        }
        pieces.push_back(&polygon);
    }

    static bool is_flat(const Polygon& polygon) {
        const auto first = &polygon.FinalZ[0];
        return std::all_of(first, first + polygon.NumVertices, [first](auto depth) { return depth == *first; });
    }

    static Extent extent_of(const Polygon& polygon, int side_width) {
        Extent extent;
        for (unsigned i = 0; i < polygon.NumVertices; ++i) {
            const Vertex& corner = *polygon.Vertices[i];
            const int ds_column = corner.FinalPosition[0] - side_width;
            if (ds_column < extent.left) {
                extent.left = ds_column;
                extent.texture_left = corner.TexCoords[0];
            }
            if (ds_column > extent.right) {
                extent.right = ds_column;
                extent.texture_right = corner.TexCoords[0];
            }
        }
        return extent;
    }

    // Two pieces can share a corner; it must not be moved twice. Sorted by corner, so that new_column() finds it.
    void keep_one_move_for_each_corner() {
        const auto comes_before = [](const Move& a, const Move& b) { return a.corner < b.corner; };
        const auto is_same_corner = [](const Move& a, const Move& b) { return a.corner == b.corner; };
        std::sort(moves.begin(), moves.end(), comes_before);
        moves.erase(std::unique(moves.begin(), moves.end(), is_same_corner), moves.end());
    }

    int32_t new_column(const Vertex* corner) const {
        const auto comes_before = [](const Move& move, const Vertex* wanted) { return move.corner < wanted; };
        return std::lower_bound(moves.begin(), moves.end(), corner, comes_before)->column;
    }
};

} // namespace race_pages
