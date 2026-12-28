// SPDX-License-Identifier: GPL-3.0-or-later
// Original Project Ivalice device adapter, moved here from dev_geometry.cpp. The polygon list and its types derive from
// melonDS, copyright 2016-2024 melonDS team. See docs/THIRD_PARTY_NOTICES.md and GPL copy.
//
// The far background of a battle or a town in 16:9: its pieces that end at an edge of the DS picture are drawn on to
// the edge of the wide one. Called for every picture, before anything else moves.
#pragma once

#include "GPU3D.h"
#include "dev_ui_layer_beyond.hpp"
#include "dev_wide_clip.hpp"
#include "dev_wide_effect.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace dev_geometry {

// On with IVALICE_DEV_WIDE_BACKDROP=1, see dev_geometry.h. The battle background is screen-space 3D: opaque untextured
// bands with a vertical colour gradient, plus (some maps) a translucent tiled texture, emitted exactly over the DS
// 256-pixel view at the far depth. Pieces that touch an old edge are stretched to the widened edge: band colours are
// kept (only when equal on both sides of a row, i.e. a pure vertical gradient), textured pieces keep 1 texel per pixel
// by extending their texture coordinate and repeating the texture horizontally. Presentation only.

// Backdrops lie at about 16,770,000, the farthest that there is. Drifting clouds (16,600,000) and distant tiles of the
// ground (16,100,000 to 16,350,000) stay as drawn, and of the layers just before the backdrop only those over the whole
// screen widen.
constexpr int32_t screen_layer_depth = 16600000;
constexpr int32_t backdrop_depth = 16760000;
inline int backdrop_mode = -1;
inline uint64_t backdrop_ids[2];
inline uint32_t backdrop_clear_id;
inline int is_backdrop_wanted() {
    if (backdrop_mode < 0) {
        const char* text = std::getenv("IVALICE_DEV_WIDE_BACKDROP");
        backdrop_mode = text && text[0] == '1' && !text[1];
        if (backdrop_mode) {
            std::fprintf(stderr, "DEV_WIDE_BACKDROP on\n");
        }
    }
    return backdrop_mode;
}

inline unsigned long long backdrop_widened, backdrop_refused;
inline bool screen_layer_widened; // a whole-screen layer nearer than the far plane was widened (the intro shaft)

namespace backdrop {

using MovedVertices = std::array<melonDS::Vertex*, 512>;

// The renderer's linear (equal-w) span interpolation and texel index.
inline int64_t texel(int y0, int y1, int x, int xdiff) {
    const int64_t corner = y0 == y1  ? y0
                           : y0 < y1 ? y0 + int64_t(y1 - y0) * x / xdiff
                                     : y1 + int64_t(y0 - y1) * (xdiff - x) / xdiff;
    return corner >> 4;
}

// One polygon at a time: neighbours may share vertices that the previous band has already moved.
struct Band {
    melonDS::Polygon* piece;
    int32_t depth = INT32_MAX;
    int x0 = INT32_MAX;
    int x1 = INT32_MIN;
    int y0 = INT32_MAX;
    int y1 = INT32_MIN;
    bool left = false;
    bool right = false;
    // Axis-aligned rectangle: corner [row][column].
    melonDS::Vertex* corners[2][2]{};

    bool textured = false;
    int old_columns = 0;
    int new_columns = 0;
    int new_x0 = 0;
    int new_x1 = 0;
    int old_left = 0;
    int old_right = 0;
    int texture_left = 0;
    int texture_right = 0;

    bool is_candidate(melonDS::GPU3D& gpu, unsigned i, int width, int extra, bool spell_pair) {
        if (piece->Degenerate || piece->NumVertices != 4 || piece->PerspectiveProjection || piece->Type) {
            return false;
        }
        for (unsigned corner = 0; corner < 4; ++corner) {
            depth = std::min(depth, piece->FinalZ[corner]);
        }
        if (depth < screen_layer_depth) {
            return false;
        }
        if (spell_pair && dev_wide_effect::SpellWings::is_layer(*piece, extra)) {
            return false; // the spell pair (Gravity Flux etc.): its strips extend it
        }
        for (unsigned corner = 0; corner < 4; ++corner) {
            const melonDS::Vertex* vertex = piece->Vertices[corner];
            x0 = std::min(x0, vertex->FinalPosition[0]);
            x1 = std::max(x1, vertex->FinalPosition[0]);
            y0 = std::min(y0, vertex->FinalPosition[1]);
            y1 = std::max(y1, vertex->FinalPosition[1]);
        }
        const bool is_full_width = x0 <= 0 && x1 >= width;
        if (is_full_width) {
            return false;
        }
        const bool is_sky = depth >= backdrop_depth && dev_wide_clip::covers_ds_picture(x0, x1, extra);
        left = is_sky || dev_wide_clip::ds_left_edge(x0, extra);
        right = is_sky || dev_wide_clip::ds_right_edge(x1, extra);
        if (!left && !right) {
            return false;
        }
        // Nearer than the far plane only a whole-screen layer (both old edges,
        // full height) widens, such as the shaft that the intro falls through.
        // Drifting clouds and distant tiles at that depth stay as drawn.
        if (depth < backdrop_depth && !(left && right && y0 <= 0 && y1 >= 191)) {
            return false;
        }
        if (left != right && dev_ui::layer_goes_on_beyond(gpu.RenderPolygonRAM, gpu.RenderNumPolygons, i, left)) {
            return false; // not a background: a bench's shadow
        }
        return true;
    }

    bool read_corners() {
        bool ok = x1 > x0 && y1 > y0;
        for (unsigned corner = 0; corner < 4 && ok; ++corner) {
            melonDS::Vertex* vertex = piece->Vertices[corner];
            const int column = vertex->FinalPosition[0] == x0   ? 0
                               : vertex->FinalPosition[0] == x1 ? 1
                                                                : -1;
            const int row = vertex->FinalPosition[1] == y0   ? 0
                            : vertex->FinalPosition[1] == y1 ? 1
                                                             : -1;
            if (column < 0 || row < 0 || corners[row][column]) {
                ok = false;
            } else {
                corners[row][column] = vertex;
            }
        }
        // Same colour across each row (vertical gradient only).
        for (unsigned side_row = 0; side_row < 2 && ok; ++side_row) {
            for (unsigned channel = 0; channel < 3; ++channel) {
                ok &= corners[side_row][0]->FinalColor[channel] == corners[side_row][1]->FinalColor[channel];
            }
        }
        return ok;
    }

    bool has_same_texels(int try_left, int try_right) const {
        for (int column = 0; column < old_columns; ++column) {
            if (texel(old_left, old_right, column, old_columns) !=
                texel(try_left, try_right, column + (x0 - new_x0), new_columns)) {
                return false;
            }
        }
        return true;
    }

    // Extend the fractional slope on both sides. Search in the original order and keep
    // the first pair that samples the same texels in all the original columns.
    bool extend_both_sides() {
        const double slope = double(old_right - old_left) / old_columns;
        bool found = false;
        const int left_guess = static_cast<int>(std::lround(old_left - slope * (x0 - new_x0)));
        const int right_guess = static_cast<int>(std::lround(old_right + slope * (new_x1 - x1)));
        for (int left_step = -16; left_step <= 16 && !found; ++left_step) {
            for (int right_step = -16; right_step <= 16 && !found; ++right_step) {
                if (has_same_texels(left_guess + left_step, right_guess + right_step)) {
                    found = true;
                    texture_left = left_guess + left_step;
                    texture_right = right_guess + right_step;
                }
            }
        }
        return found;
    }

    // One side moves: keep the game's own slope (a fraction of a texel per pixel)
    // and pick the nearest end value whose texels match on every original pixel.
    bool extend_one_side() {
        const double slope = double(old_right - old_left) / old_columns;
        bool found = false;
        const int guess =
            left ? int(old_left - slope * (x0 - new_x0) + (old_left - slope * (x0 - new_x0) < 0 ? -0.5 : 0.5))
                 : int(old_right + slope * (new_x1 - x1) + 0.5);
        for (int step = 0; step <= 32 && !found; ++step) {
            for (int sign = 1; sign >= -1 && !found; sign -= 2) {
                const int corner = guess + sign * step;
                if (left ? has_same_texels(corner, old_right) : has_same_texels(old_left, corner)) {
                    found = true;
                    texture_left = left ? corner : old_left;
                    texture_right = left ? old_right : corner;
                }
                if (!step) {
                    break;
                }
            }
        }
        return found;
    }

    bool prepare(int width) {
        bool ok = read_corners();
        textured = ((piece->TexParam >> 26) & 7u) != 0;
        old_columns = x1 - x0;
        new_x0 = left ? 0 : x0;
        new_x1 = right ? width : x1;
        new_columns = new_x1 - new_x0;
        if (!ok || !textured) {
            return ok;
        }
        // s constant down each column, t constant along each row.
        ok = corners[0][0]->TexCoords[1] == corners[0][1]->TexCoords[1] &&
             corners[1][0]->TexCoords[1] == corners[1][1]->TexCoords[1] &&
             corners[0][0]->TexCoords[0] == corners[1][0]->TexCoords[0] &&
             corners[0][1]->TexCoords[0] == corners[1][1]->TexCoords[0];
        old_left = corners[0][0]->TexCoords[0];
        old_right = corners[0][1]->TexCoords[0];
        if (ok && left && right && (old_right - old_left) % old_columns == 0) {
            const int texels_per_column = (old_right - old_left) / old_columns;
            texture_left = old_left - texels_per_column * (x0 - new_x0);
            texture_right = old_right + texels_per_column * (new_x1 - x1);
        } else if (ok && left && right) {
            ok = extend_both_sides();
        } else if (ok) {
            ok = extend_one_side();
        }
        return ok && texture_left >= INT16_MIN && texture_left <= INT16_MAX &&
               texture_right >= INT16_MIN && texture_right <= INT16_MAX;
    }

    void apply(int width, MovedVertices& moved, unsigned& moved_count) const {
        auto move = [&](melonDS::Vertex* vertex, int new_x, int texture_s) {
            if (std::find(moved.begin(), moved.begin() + moved_count, vertex) != moved.begin() + moved_count) {
                return;
            }
            if (moved_count < moved.size()) {
                moved[moved_count++] = vertex;
            }
            const int step = new_x - vertex->FinalPosition[0];
            vertex->FinalPosition[0] = new_x;
            vertex->HiresPosition[0] += step * 16;
            if (textured) {
                vertex->TexCoords[0] = static_cast<int16_t>(texture_s);
            }
        };
        if (left) {
            move(corners[0][0], 0, texture_left);
            move(corners[1][0], 0, texture_left);
        }
        if (right) {
            move(corners[0][1], width, texture_right);
            move(corners[1][1], width, texture_right);
        }
        if (piece->XTop == x0 && left) {
            piece->XTop = 0;
        } else if (piece->XTop == x1 && right) {
            piece->XTop = width;
        }
        if (piece->XBottom == x0 && left) {
            piece->XBottom = 0;
        } else if (piece->XBottom == x1 && right) {
            piece->XBottom = width;
        }
        if (textured) {
            piece->TexParam |= 1u << 16; // repeat in s (the game tiles these textures side by side)
        }
        backdrop_ids[piece->Translucent ? 1 : 0] |= 1ull << ((piece->Attr >> 24) & 63u);
        if (depth < backdrop_depth) {
            screen_layer_widened = true;
        }
        ++backdrop_widened;
    }
};

} // namespace backdrop

inline void widen_backdrop(melonDS::GPU3D& gpu, const dev_wide_effect::SpellWings& spell_wings) {
    backdrop_ids[0] = backdrop_ids[1] = 0;
    screen_layer_widened = false;
    if (!is_backdrop_wanted() && !spell_wings.enabled()) {
        return;
    }
    const int width = static_cast<int>(gpu.GetRenderWidth());
    const int extra = (width - 256) / 2;
    if (extra <= 0) {
        return;
    }
    backdrop_clear_id = (gpu.RenderClearAttr1 >> 24) & 63u;
    if (!is_backdrop_wanted()) {
        return;
    }
    static backdrop::MovedVertices moved;
    unsigned moved_count = 0;
    const bool spell_pair = spell_wings.enabled() && dev_wide_effect::SpellWings::pair_present(gpu, extra);
    for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
        backdrop::Band band{gpu.RenderPolygonRAM[i]};
        if (!band.is_candidate(gpu, i, width, extra, spell_pair)) {
            continue;
        }
        if (!band.prepare(width)) {
            ++backdrop_refused;
            continue;
        }
        band.apply(width, moved, moved_count);
    }
}

} // namespace dev_geometry
