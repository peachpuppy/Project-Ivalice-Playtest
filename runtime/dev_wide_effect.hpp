// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "GPU3D.h"
#include "dev_scene_layers.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>

namespace dev_wide_effect {

// The spell uses two orthographic, scrolling, repeat-textured quads. Its centre
// interpolates 1792 or 1433 texture units across 256 pixels (Gravity Flux). v0.4 next: other
// spells draw the same pair with other spans (Veis record 26550, a red field: 1536 x 1153 far,
// 1485 x 1115 near), so any positive axis-aligned span is accepted; the strips continue each
// quad at its own slope. v0.4.1: the lightning in "Making Music" (Field of the Fallen, run-222
// 12565-12680) draws its bright layer as one far-depth quad with another texture (0x1a43, 2048
// units over 256 px) and no near partner; the backdrop widening could not match its texels and left
// it at the DS place (hard seams at the old 4:3 edges). So any whole-screen translucent textured
// layer at the spell depths is taken (up to max_layers), each continued by its own strips. Expanding the
// original rectangle would change its texel rounding. Render detached strips
// beside each original in the same draw order, with the original alpha/depth.
class SpellWings {
    using Strip = scene_layers::Piece<melonDS::Polygon, melonDS::Vertex>;
    static constexpr unsigned max_layers = 4;
    static constexpr unsigned max_strips = 64; // a summon over both screens has up to twelve layers, some of them turned
    std::array<Strip, max_strips> strips{};
    std::array<unsigned, max_strips> strip_owner{}; // the place of the layer it continues in the game's list
    unsigned strip_count = 0;
    std::array<int, max_layers> layer_index{};
    std::array<int, max_layers> layer_kind{};
    unsigned layer_count = 0;
    decltype(melonDS::GPU3D::RenderPolygonRAM) originals{};
    unsigned original_count = 0;
    unsigned long long frames = 0;

    static int layer(const melonDS::Polygon& p, int left) {
        if (p.NumVertices != 4 || p.VTop >= 4 || p.VBottom >= 4 || p.Type || p.Degenerate || p.PerspectiveProjection ||
            p.WBuffer || !p.Translucent || p.IsShadowMask || p.IsShadow ||
            ((p.TexParam >> 26) & 7u) == 0 || (p.Attr & 0xffffu) != 0xc0u) return -1;
        const int z = p.FinalZ[0];
        const int kind = z == 16645632 ? 0 : z == 1310208 ? 1 : -1;
        if (kind < 0) return -1;

        // Recorded order: top-left, bottom-left, bottom-right, top-right.
        for (unsigned i = 0; i < 4; ++i) {
            const auto& v = *p.Vertices[i];
            if (p.FinalZ[i] != z || p.FinalW[i] != 4096 ||
                v.FinalPosition[0] != left + (i >= 2 ? 256 : 0) ||
                v.FinalPosition[1] != (i == 1 || i == 2 ? 192 : 0) ||
                !std::equal(v.FinalColor, v.FinalColor + 3, p.Vertices[0]->FinalColor)) return -1;
        }
        const auto uv = [&](unsigned i, unsigned axis) { return p.Vertices[i]->TexCoords[axis]; };
        const int height = uv(1,1) - uv(0,1);
        if (uv(0,0) != uv(1,0) || uv(2,0) != uv(3,0) ||
            uv(0,1) != uv(3,1) || uv(1,1) != uv(2,1) ||
            uv(3,0) - uv(0,0) <= 0 || height <= 0) return -1;
        return kind;
    }

    static bool make_strip(Strip& strip, const melonDS::Polygon& source, int left,
                           int x0, int x1) {
        strip.polygon = source;
        const int first = source.Vertices[0]->TexCoords[0];
        const int span = source.Vertices[3]->TexCoords[0] - first;
        for (unsigned i = 0; i < 4; ++i) {
            auto& v = strip.corners[i];
            v = *source.Vertices[i];
            const int x = i >= 2 ? x1 : x0;
            const int d = x - left;
            // Round to the nearest 1/16 texel. T, colours, depth and W retain
            // the source layer's values, including its vertical scrolling.
            const int s = first + (span*d + (d >= 0 ? 128 : -128)) / 256;
            if (s < INT16_MIN || s > INT16_MAX) return false;
            v.HiresPosition[0] += (x - v.FinalPosition[0])*16;
            v.FinalPosition[0] = x;
            v.TexCoords[0] = static_cast<int16_t>(s);
            strip.polygon.Vertices[i] = &v;
        }
        strip.polygon.XTop = strip.corners[source.VTop].FinalPosition[0];
        strip.polygon.XBottom = strip.corners[source.VBottom].FinalPosition[0];
        return true;
    }

public:
    static bool enabled() {
        static const bool on = [] { const char* p = std::getenv("IVALICE_DEV_WIDE_EFFECTS");
                                   return p && p[0] == '1' && p[1] == 0; }();
        return on;
    }
    // One of the spell's two layers (still at its DS place). The battle backdrop's
    // whole-screen widening leaves these to the strips: stretching the far layer there
    // changed it, so neither layer was matched and the near one stopped at the old
    // edges (dust darker past them, v0.4.0 rc check gravity-12350).
    static bool is_layer(const melonDS::Polygon& p, int left) { return layer(p, left) >= 0; }
    // The spell layers install() continues (1..max_layers of them); only then does the backdrop
    // widening leave them alone. (Name kept from the far/near pair it started with.)
    static bool pair_present(const melonDS::GPU3D& gpu, int left) {
        unsigned n = 0;
        for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i)
            if (layer(*gpu.RenderPolygonRAM[i], left) >= 0 && ++n > max_layers) return false;
        return n > 0;
    }
    unsigned guest_count(unsigned underlying) const { return original_count ? original_count : underlying; }
    unsigned long long widened_frames() const { return frames; }
    bool active() const { return original_count != 0; }
    // Read the game list without consuming the live frame's VBlank restore.
    void snapshot_originals(melonDS::GPU3D& gpu) const {
        if (!original_count) return;
        std::copy_n(originals.begin(), original_count, gpu.RenderPolygonRAM.begin());
        gpu.RenderNumPolygons = original_count;
    }
    void coverage_ids(uint64_t& opaque, uint64_t& trans) const {
        if (!active()) return;
        // A far quad can contain opaque texels behind the terrain. Neither kind
        // of layer by itself supplies terrain coverage for the presentation gate.
        for (unsigned k = 0; k < layer_count; ++k) {
            const uint64_t id = uint64_t{1} << ((strips[2*k].polygon.Attr >> 24) & 63u);
            if (layer_kind[k] == 0) opaque |= id;
            trans |= id;
        }
    }
    void reset() { original_count = 0; strip_count = 0; frames = 0; }

    // Called at VBlank, after the scanline renderer's preceding frame fence,
    // before the device latches (or reuses) its next game-supplied list.
    void restore(melonDS::GPU3D& gpu) {
        if (!original_count) return;
        std::copy_n(originals.begin(), original_count + strip_count, gpu.RenderPolygonRAM.begin());
        gpu.RenderNumPolygons = original_count;
        original_count = 0;layer_count = 0;strip_count = 0;
    }

    void install(melonDS::GPU3D& gpu, bool wide_open) {
        const int width = static_cast<int>(gpu.GetRenderWidth());
        if (!wide_open || width <= 256 || gpu.RenderNumPolygons + 2*max_layers > gpu.RenderPolygonRAM.size()) return;
        const int left = (width - 256) / 2;
        unsigned n = 0;
        for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
            const int kind = layer(*gpu.RenderPolygonRAM[i], left);
            if (kind < 0) continue;
            if (n == max_layers) return; // more than expected: leave the frame as the game drew it
            layer_index[n] = static_cast<int>(i);layer_kind[n] = kind;++n;
        }
        if (!n) return;
        for (unsigned k = 0; k < n; ++k) {
            const auto& source = *gpu.RenderPolygonRAM[layer_index[k]];
            if (!make_strip(strips[2*k], source, left, 0, left) ||
                !make_strip(strips[2*k+1], source, left, left+256, width)) return;
            strip_owner[2*k] = strip_owner[2*k+1] = static_cast<unsigned>(layer_index[k]);
        }
        layer_count = n;
        insert_strips(gpu, 2*n);
    }

    // A summon over both DS screens (dev_two_screen_scene.hpp), drawn in the width of that whole scene: every flat
    // layer that repeats is continued, whatever its depth, also a turned one.
    void install_scene(melonDS::GPU3D& gpu) {
        const int width = static_cast<int>(gpu.GetRenderWidth());
        const int left = (width - scene_layers::ds_width) / 2;
        if (gpu.RenderNumPolygons + strips.size() > gpu.RenderPolygonRAM.size()) {
            return;
        }
        unsigned count = 0;
        for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
            const melonDS::Polygon& layer = *gpu.RenderPolygonRAM[i];
            const bool has_room = count + scene_layers::max_corners <= strips.size();
            if (!has_room || !scene_layers::is_layer(layer, left)) {
                continue;
            }
            const unsigned added = scene_layers::continue_layer(layer, width, &strips[count]);
            std::fill_n(strip_owner.begin() + count, added, i);
            count += added;
        }
        if (count) {
            insert_strips(gpu, count);
        }
    }

private:
    // Each strip goes right after its layer, so that everything is drawn in the game's order.
    void insert_strips(melonDS::GPU3D& gpu, unsigned count) {
        strip_count = count;
        original_count = gpu.RenderNumPolygons;
        std::copy_n(gpu.RenderPolygonRAM.begin(), original_count + strip_count, originals.begin());
        unsigned place = 0, strip = 0;
        for (unsigned i = 0; i < original_count; ++i) {
            gpu.RenderPolygonRAM[place++] = originals[i];
            while (strip < strip_count && strip_owner[strip] == i) {
                gpu.RenderPolygonRAM[place++] = &strips[strip++].polygon;
            }
        }
        gpu.RenderNumPolygons = place;
        ++frames;
    }
};

} // namespace dev_wide_effect
