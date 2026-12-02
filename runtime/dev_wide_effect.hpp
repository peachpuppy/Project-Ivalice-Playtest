// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "GPU3D.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>

namespace dev_wide_effect {

// The spell uses two orthographic, scrolling, repeat-textured quads. Its centre
// interpolates 1792 or 1433 texture units across 255 pixels (Gravity Flux). v0.4 next: other
// spells draw the same pair with other spans (Veis record 26550, a red field: 1536 x 1153 far,
// 1485 x 1115 near), so any positive axis-aligned span is accepted; the strips continue each
// quad at its own slope. Expanding the
// original rectangle would change its texel rounding. Render detached strips
// beside each original in the same draw order, with the original alpha/depth.
class SpellWings {
    struct Strip {
        melonDS::Polygon polygon{};
        std::array<melonDS::Vertex, 4> vertices{};
    };
    std::array<Strip, 4> strips{};
    decltype(melonDS::GPU3D::RenderPolygonRAM) originals{};
    unsigned original_count = 0;
    unsigned long long frames = 0;

    static int layer(const melonDS::Polygon& p, int left) {
        if (p.NumVertices != 4 || p.VTop >= 4 || p.VBottom >= 4 || p.Type || p.Degenerate || p.PerspectiveProjection ||
            p.WBuffer || !p.Translucent || p.IsShadowMask || p.IsShadow ||
            (p.TexParam >> 16) != 0x19b3u || (p.Attr & 0xffffu) != 0xc0u) return -1;
        const int z = p.FinalZ[0];
        const int kind = z == 16645632 ? 0 : z == 1310208 ? 1 : -1;
        if (kind < 0) return -1;

        // Recorded order: top-left, bottom-left, bottom-right, top-right.
        for (unsigned i = 0; i < 4; ++i) {
            const auto& v = *p.Vertices[i];
            if (p.FinalZ[i] != z || p.FinalW[i] != 4096 ||
                v.FinalPosition[0] != left + (i >= 2 ? 255 : 0) ||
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
            auto& v = strip.vertices[i];
            v = *source.Vertices[i];
            const int x = i >= 2 ? x1 : x0;
            const int d = x - left;
            // Round to the nearest 1/16 texel. T, colours, depth and W retain
            // the source layer's values, including its vertical scrolling.
            const int s = first + (span*d + (d >= 0 ? 127 : -127)) / 255;
            if (s < INT16_MIN || s > INT16_MAX) return false;
            v.HiresPosition[0] += (x - v.FinalPosition[0])*16;
            v.FinalPosition[0] = x;
            v.TexCoords[0] = static_cast<int16_t>(s);
            strip.polygon.Vertices[i] = &v;
        }
        strip.polygon.XTop = strip.vertices[source.VTop].FinalPosition[0];
        strip.polygon.XBottom = strip.vertices[source.VBottom].FinalPosition[0];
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
    // Both layers present once each, far before near, same texture (what install() strips); only
    // then does the backdrop widening leave them alone.
    static bool pair_present(const melonDS::GPU3D& gpu, int left) {
        int index[2] = {-1, -1};
        for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
            const int kind = layer(*gpu.RenderPolygonRAM[i], left);
            if (kind < 0) continue;
            if (index[kind] >= 0) return false;
            index[kind] = static_cast<int>(i);
        }
        if (index[0] < 0 || index[1] <= index[0]) return false;
        const auto* a = gpu.RenderPolygonRAM[index[0]];
        const auto* b = gpu.RenderPolygonRAM[index[1]];
        return a->TexParam == b->TexParam && a->TexPalette == b->TexPalette;
    }
    unsigned guest_count(unsigned underlying) const { return original_count ? original_count : underlying; }
    unsigned long long widened_frames() const { return frames; }
    bool active() const { return original_count != 0; }
    void coverage_ids(uint64_t& opaque, uint64_t& trans) const {
        if (!active()) return;
        const uint64_t far = uint64_t{1} << ((strips[0].polygon.Attr >> 24) & 63u);
        const uint64_t near_id = uint64_t{1} << ((strips[2].polygon.Attr >> 24) & 63u);
        // The far quad can contain opaque texels behind the terrain. Neither
        // layer by itself supplies terrain coverage for the presentation gate.
        opaque |= far;
        trans |= far | near_id;
    }
    void reset() { original_count = 0; frames = 0; }

    // Called at VBlank, after the scanline renderer's preceding frame fence,
    // before the device latches (or reuses) its next game-supplied list.
    void restore(melonDS::GPU3D& gpu) {
        if (!original_count) return;
        std::copy_n(originals.begin(), original_count + strips.size(), gpu.RenderPolygonRAM.begin());
        gpu.RenderNumPolygons = original_count;
        original_count = 0;
    }

    void install(melonDS::GPU3D& gpu, bool wide_open) {
        const int width = static_cast<int>(gpu.GetRenderWidth());
        if (!wide_open || width <= 256 || gpu.RenderNumPolygons + strips.size() > gpu.RenderPolygonRAM.size()) return;
        const int left = (width - 256) / 2;
        std::array<int, 2> index{-1, -1};
        for (unsigned i = 0; i < gpu.RenderNumPolygons; ++i) {
            const int kind = layer(*gpu.RenderPolygonRAM[i], left);
            if (kind < 0) continue;
            if (index[kind] >= 0) return;
            index[kind] = static_cast<int>(i);
        }
        if (index[0] < 0 || index[1] <= index[0]) return;
        const auto* far = gpu.RenderPolygonRAM[index[0]];
        const auto* near = gpu.RenderPolygonRAM[index[1]];
        if (far->TexParam != near->TexParam || far->TexPalette != near->TexPalette) return;
        for (int k = 0; k < 2; ++k) {
            const auto& source = *gpu.RenderPolygonRAM[index[k]];
            if (!make_strip(strips[2*k], source, left, 0, left) ||
                // Right strip from DS column 255: the game's quad ends at 255, so the DS
                // leaves its last column uncovered. At the 4:3 edge that is invisible; in
                // 16:9 it was a dark line at the old edge at peak brightness (961-73,
                // frames 12350-12380). Same one-column fill as the widened backdrop.
                !make_strip(strips[2*k+1], source, left, left+255, width)) return;
        }
        original_count = gpu.RenderNumPolygons;
        std::copy_n(gpu.RenderPolygonRAM.begin(), original_count + strips.size(), originals.begin());
        unsigned dst = 0;
        for (unsigned i = 0; i < original_count; ++i) {
            gpu.RenderPolygonRAM[dst++] = originals[i];
            if (static_cast<int>(i) == index[0] || static_cast<int>(i) == index[1]) {
                const int k = static_cast<int>(i) == index[0] ? 0 : 2;
                gpu.RenderPolygonRAM[dst++] = &strips[k].polygon;
                gpu.RenderPolygonRAM[dst++] = &strips[k+1].polygon;
            }
        }
        gpu.RenderNumPolygons = dst;
        ++frames;
    }
};

} // namespace dev_wide_effect
