// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "dev_terrain_map.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <type_traits>
#include <vector>

namespace terrain_projection {
// Private opt-in (IVALICE_DEV_TERRAIN_PREVIEW=1): draws the battle map out to
// the 16:9 edges without giving the simulated game any extra work.
// Only host draw-list pointers change. Never push commands through the FIFO.
//
// The game's own map tiles in the finished draw list are the proof: every tile
// of the original view must be found there, in the game's order, at the place
// this code computes for it. Only then are the side tiles added.
template<class GPU>
class Preview {
    using Poly = std::remove_pointer_t<typename decltype(GPU::RenderPolygonRAM)::value_type>;
    using Vertex = std::remove_pointer_t<std::decay_t<decltype(Poly::Vertices[0])>>;
    struct Copy {
        Poly poly{};
        std::array<Vertex, 4> vertex{};
        Material material{};
        Projected place{};
        unsigned before = 0; // drawn just before this one of the map's own polygons
    };
    struct Entry { std::uint32_t key; unsigned rank; Poly* poly; };
    // A finished draw list: polygons in drawing order.
    struct List {
        Poly* const* item = nullptr;
        unsigned total = 0;
        bool sorted = true; // else see-through polygons keep the game's order
        int width = 0;
    };
    static List list_of(const GPU& gpu) {
        return {gpu.RenderPolygonRAM.data(), gpu.RenderNumPolygons, !(gpu.FlushAttributes & 1),
                int(gpu.GetRenderWidth())};
    }
    static constexpr unsigned capacity = 512;

    Memory memory;
    std::vector<Copy> pieces;
    std::vector<Entry> entries;
    decltype(GPU::RenderPolygonRAM) saved{}, widened{};
    unsigned original = 0, count = 0, planned = 0;
    unsigned installed = 0, refused = 0, tiles = 0;
    bool on = false, log = false;

    // Diagnostic (IVALICE_DEV_TERRAIN_COVER=1): one line per run of pictures
    // with the same outcome, so coverage can be counted.
    struct Range {
        Cover cover = Cover::no_map;
        unsigned lower = 0, upper = 0, zoom = 0, turn = 0;
        unsigned long long from = 0, to = 0;
        unsigned swaps = 0, worst = 0;
        bool same(const Range& r) const {
            return cover == r.cover && lower == r.lower && upper == r.upper && zoom == r.zoom && turn == r.turn;
        }
    } range;
    std::array<unsigned long long, static_cast<unsigned>(Cover::count)> totals{};
    unsigned missing = 0; // side tiles counted for this picture
    unsigned details = 0;

    // The same diagnostic together with IVALICE_DEV_WIDE_TERRAIN=1 draws nothing.
    // The game sends the side tiles itself there, so they are taken out of a copy
    // of the list, rebuilt the preview's way and compared with the game's own.
    bool check = false, wide = false; // wide: the walk also expects the side tiles
    std::vector<unsigned> sides;      // which of the game's polygons they are
    std::vector<Poly> reduced;
    std::vector<Poly*> reducedList, back;
    unsigned long long equal = 0, equalTiles = 0, different = 0;

    // Everything the map's tiles share (colour, W, flags) comes from a tile the
    // game drew in the same picture.
    static void make(Copy& c, const Poly& source) {
        const Material& m = c.material;
        const Projected& q = c.place;
        auto& p = c.poly;
        p = source;
        p.Attr = m.attr;
        p.TexParam = m.texture;
        p.TexPalette = m.palette;
        p.Translucent = m.translucent;
        for (unsigned j = 0; j < 4; ++j) {
            auto& v = c.vertex[j];
            v = *source.Vertices[0];
            const bool right = j >= 2, bottom = j == 1 || j == 2;
            v.FinalPosition[0] = right ? q.x.last : q.x.first;
            v.FinalPosition[1] = bottom ? q.y.last : q.y.first;
            v.HiresPosition[0] = right ? q.x.subLast : q.x.subFirst;
            v.HiresPosition[1] = bottom ? q.y.subLast : q.y.subFirst;
            v.TexCoords[0] = std::int16_t(right ? q.x.texLast : q.x.texFirst);
            v.TexCoords[1] = std::int16_t(bottom ? q.y.texLast : q.y.texFirst);
            p.FinalZ[j] = q.depth;
            p.Vertices[j] = &v;
        }
        p.VTop = 0; p.VBottom = 2;
        p.XTop = q.x.first; p.YTop = q.y.first;
        p.XBottom = q.x.last; p.YBottom = q.y.last;
        p.SortKey = unsigned((p.YBottom << 8) | p.YTop) | (m.translucent ? 0x10000u : 0u);
    }

    // The walk over the game's polygons, in the order the game sent them.
    struct Walk {
        const Poly* first = nullptr; // polygons are one array; the list only points into it
        unsigned total = 0, start = 0, found = 0;
        bool started = false;
        const Poly* next() const { return start + found < total ? first + start + found : nullptr; }
    };
    static bool begin(const List& list, Walk& walk) {
        walk.total = list.total;
        const auto ends = std::minmax_element(list.item, list.item + walk.total);
        walk.first = *ends.first;
        return *ends.second - *ends.first == std::ptrdiff_t(walk.total) - 1;
    }
    // The side tiles take their colour from the first tile, so all must share it.
    static bool same_light(const Poly& p, const Poly& first) {
        for (unsigned j = 0; j < 4; ++j)
            for (unsigned k = 0; k < 3; ++k)
                if (p.Vertices[j]->FinalColor[k] != first.Vertices[0]->FinalColor[k]) return false;
        return true;
    }
    // `nearer` moves a layer toward the viewer, in the hardware's depth units.
    Cover tile(Walk& walk, const Tile& t, int nearer, const Material& m, int width) {
        const int pad = (width - 256) / 2;
        const bool side = wide && in_strip(t, pad);
        if (in_view(t) || side) {
            Projected q{};
            if (!project(t, width, q)) return Cover::shape;
            q.depth -= nearer;
            if (!walk.started) { // the map's first tile can follow other pictures
                while (walk.start < walk.total &&
                       !(m.of(walk.first[walk.start]) && drawn_as(walk.first[walk.start], q))) ++walk.start;
                if (walk.start == walk.total) return Cover::absent;
                walk.started = true;
            }
            const Poly* p = walk.next();
            if (!p || !m.of(*p) || !drawn_as(*p, q) || !same_light(*p, walk.first[walk.start])) {
                explain(t, q, m, p);
                return Cover::mismatch;
            }
            if (side) sides.push_back(walk.start + walk.found);
            ++walk.found;
        } else if (in_strip(t, pad)) {
            ++missing;
            if (planned == capacity) return Cover::full;
            auto& c = pieces[planned];
            if (!project(t, width, c.place)) return Cover::shape;
            c.place.depth -= nearer;
            c.material = m;
            c.before = walk.found;
            ++planned;
        }
        return Cover::extended;
    }
    void explain(const Tile& t, const Projected& q, const Material& m, const Poly* p) {
        if (!log || details >= 20) return;
        ++details;
        std::fprintf(stderr, "DEV_TERRAIN_COVER_DETAIL tile=(%d,%d,%d,%d) want=(%d,%d,%d,%d z%d) t(%d,%d,%d,%d) attr=%08x tex=%08x pal=%04x",
                     t.left, t.top, t.right, t.bottom, q.x.first, q.y.first, q.x.last, q.y.last, q.depth,
                     q.x.texFirst, q.y.texFirst, q.x.texLast, q.y.texLast, m.attr, m.texture, m.palette);
        if (p) {
            std::fprintf(stderr, " found attr=%08x tex=%08x pal=%04x", p->Attr, p->TexParam, p->TexPalette);
            for (unsigned j = 0; j < p->NumVertices && j < 4; ++j)
                std::fprintf(stderr, " (%d,%d z%d t%d/%d)", p->Vertices[j]->FinalPosition[0], p->Vertices[j]->FinalPosition[1],
                             p->FinalZ[j], p->Vertices[j]->TexCoords[0], p->Vertices[j]->TexCoords[1]);
        }
        std::fputc('\n', stderr);
    }
    Cover collect(const List& list, MapView& map) {
        planned = 0;
        missing = 0;
        if (!map.open(memory)) return Cover::no_map;
        // The game skips its screen test when the map is turned or zoomed out.
        if (map.turn || map.zoom < 4096) return Cover::uncut;
        if (map.zoom != 4096) return Cover::zoomed;
        if (!map.load(memory)) return Cover::layout;
        Walk walk;
        if (!begin(list, walk)) return Cover::order;
        const int width = list.width;
        Material m;
        if (!map.material(map.tile(0), 31, 1, m)) return Cover::layout;
        unsigned i = 0;
        for (unsigned g = 0; g < map.groups; ++g) {
            // The game moves each later group by its first tile's layer number.
            const int nearer = g ? 4096 * map.tile(i)[55] : 0;
            const unsigned found = walk.found, added = planned;
            for (const unsigned end = i + map.group_size(g); i < end; ++i) {
                const auto* r = map.tile(i);
                if (!MapView::valid(r)) return Cover::layout;
                if (map.switched_off(r)) continue;
                if (!MapView::upright(r)) return Cover::shape;
                const Cover c = tile(walk, map.place(r, MapView::depth(r)), nearer, m, width);
                if (c != Cover::extended) return c;
            }
            // Only two maps have a second group. Its depth has not been seen in
            // a recording, so a tile in the view has to confirm it first.
            if (g && planned != added && walk.found == found) return Cover::layout;
        }
        // The second pass follows directly.
        for (unsigned g = 0; g < map.upperGroups; ++g) {
            const auto* head = map.tile(i); // its first tile names the picture
            const unsigned found = walk.found, added = planned;
            for (const unsigned end = i + map.upper_group_size(g); i < end; ++i) {
                const auto* r = map.tile(i);
                int steps = 0, nearer = 0;
                if (!MapView::valid(r) || !map.upper_depth(r, steps, nearer) ||
                    !map.material(head, MapView::strength(r), MapView::number(r), m)) return Cover::layout;
                if (map.switched_off(r)) continue;
                if (!MapView::upright(r)) return Cover::shape;
                const Cover c = tile(walk, map.place(r, steps), nearer, m, width);
                if (c != Cover::extended) return c;
            }
            if (map.upper_direct() && planned != added && walk.found == found) return Cover::layout;
        }
        if (!walk.started) return Cover::absent;
        return finish(list, walk);
    }
    // Puts the side tiles where the game would have sent them.
    Cover finish(const List& list, const Walk& walk) {
        if (!planned) return Cover::complete;
        if (planned + walk.total > saved.size()) return Cover::full;
        const bool sorted = list.sorted;
        const auto key = [sorted](const Poly& p) { return p.Translucent && !sorted ? 0x10000u : p.SortKey; };
        const Poly& sample = walk.first[walk.start];
        entries.clear();
        for (unsigned i = 0; i < walk.total; ++i) {
            Poly* p = list.item[i];
            entries.push_back({key(*p), unsigned(p - walk.first) * 2 + 1, p});
        }
        for (unsigned i = 0; i < planned; ++i) {
            auto& c = pieces[i];
            make(c, sample);
            entries.push_back({key(c.poly), (walk.start + c.before) * 2, &c.poly});
        }
        std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
            return a.key != b.key ? a.key < b.key : a.rank < b.rank;
        });
        unsigned seen = 0;
        for (unsigned i = 0; i < entries.size(); ++i) {
            widened[i] = entries[i].poly;
            if (entries[i].rank & 1) { // the game's own polygons must keep their order
                if (list.item[seen] != entries[i].poly) return Cover::order;
                ++seen;
            }
        }
        return Cover::extended;
    }
    static bool same_piece(const Copy& c, const Poly& p) {
        return c.material.of(p) && drawn_as(p, c.place) && p.SortKey == c.poly.SortKey &&
            p.YTop == c.poly.YTop && p.YBottom == c.poly.YBottom && same_light(p, c.poly);
    }
    Cover compare(const List& game, MapView& map, unsigned long long frame) {
        sides.clear();
        wide = true;
        const Cover all = collect(game, map);
        wide = false;
        if (all != Cover::complete) return all; // every tile has to be found
        if (sides.empty()) return Cover::complete;
        const Poly* first = *std::min_element(game.item, game.item + game.total);
        back.assign(game.total, nullptr);
        reduced.clear();
        reduced.reserve(game.total); // the list points into it
        for (unsigned i = 0, k = 0; i < game.total; ++i) {
            if (k < sides.size() && sides[k] == i) { ++k; continue; }
            reduced.push_back(first[i]);
            back[i] = &reduced.back();
        }
        reducedList.clear();
        for (unsigned i = 0; i < game.total; ++i)
            if (Poly* p = back[unsigned(game.item[i] - first)]) reducedList.push_back(p);
        List list = game;
        list.item = reducedList.data();
        list.total = unsigned(reducedList.size());
        const Cover c = collect(list, map);
        if (c != Cover::extended) return c;
        bool ok = planned == sides.size() && entries.size() == game.total;
        for (unsigned i = 0; ok && i < planned; ++i) ok = same_piece(pieces[i], first[sides[i]]);
        for (unsigned i = 0; ok && i < game.total; ++i) {
            const unsigned at = unsigned(game.item[i] - first);
            const auto k = std::lower_bound(sides.begin(), sides.end(), at);
            ok = widened[i] == (back[at] ? back[at] : &pieces[unsigned(k - sides.begin())].poly);
        }
        if (ok) { ++equal; equalTiles += planned; }
        else if (++different <= 20)
            std::fprintf(stderr, "DEV_TERRAIN_CHECK_DIFFERENT frame=%llu map=%u+%u preview=%u game=%u\n",
                         frame, map.tiles, map.upper, planned, unsigned(sides.size()));
        return c;
    }
    void close_range() {
        if (range.swaps)
            std::fprintf(stderr, "DEV_TERRAIN_COVER from=%llu to=%llu swaps=%u cover=%s loses=%d map=%u+%u zoom=%u turn=%u side=%u\n",
                         range.from, range.to, range.swaps, name(range.cover), loses(range.cover) ? 1 : 0,
                         range.lower, range.upper, range.zoom, range.turn, range.worst);
        range = {};
    }
    void note(Cover c, const MapView& map, unsigned long long frame) {
        ++totals[static_cast<unsigned>(c)];
        if (!log) return;
        Range now;
        now.cover = c;
        if (c != Cover::no_map) {
            now.lower = map.tiles; now.upper = map.upper; now.zoom = map.zoom; now.turn = map.turn;
        }
        if (range.swaps && !range.same(now)) close_range();
        if (!range.swaps) { range = now; range.from = frame; }
        range.to = frame;
        ++range.swaps;
        range.worst = std::max(range.worst, missing);
    }
public:
    explicit Preview(Memory reader) : memory(reader) {}
    void reset() {
        if (log) close_range();
        count = original = installed = refused = tiles = details = 0;
        equal = equalTiles = different = 0;
        totals = {};
        const auto set = [](const char* key) {
            const char* value = std::getenv(key);
            return value && value[0] == '1' && !value[1];
        };
        const char* old = std::getenv("IVALICE_DEV_WIDE_TERRAIN");
        on = set("IVALICE_DEV_TERRAIN_PREVIEW") && (!old || !*old);
        const bool cover = set("IVALICE_DEV_TERRAIN_COVER");
        check = cover && set("IVALICE_DEV_WIDE_TERRAIN");
        log = cover && (on || check);
        if ((on || check) && pieces.empty()) { pieces.resize(capacity); entries.reserve(saved.size()); }
    }
    unsigned long long checked() const { return equal; }
    unsigned long long differences() const { return different; }
    unsigned guest_count(unsigned n) const { return original ? original : n; }
    void snapshot(GPU& gpu) const {
        if (!original) return;
        gpu.RenderPolygonRAM = saved;
        gpu.RenderNumPolygons = original;
    }
    void restore(GPU& gpu) { snapshot(gpu); original = 0; }
    void install(GPU& gpu, bool swapped, unsigned long long frame) {
        if (!(on || check) || gpu.GetRenderWidth() != 342 || !gpu.RenderNumPolygons ||
            !gpu.RenderingEnabled || !gpu.GeometryEnabled) { count = 0; return; }
        if (check) {
            if (!swapped) return;
            MapView map;
            const Cover c = compare(list_of(gpu), map, frame);
            missing = unsigned(sides.size());
            note(c, map, frame);
            return;
        }
        if (swapped) {
            MapView map;
            const Cover c = collect(list_of(gpu), map);
            count = c == Cover::extended ? planned : 0;
            note(c, map, frame);
            if (!count) { ++refused; return; }
        }
        if (!count || gpu.RenderNumPolygons + count != entries.size()) return;
        original = gpu.RenderNumPolygons;
        saved = gpu.RenderPolygonRAM;
        std::copy(widened.begin(), widened.begin() + original + count, gpu.RenderPolygonRAM.begin());
        gpu.RenderNumPolygons += count;
        ++installed;
        tiles += count;
    }
    void report() {
        if (!on && !check) return;
        if (on) std::fprintf(stderr, "DEV_TERRAIN_PREVIEW presentations=%u extra=%u skipped_swaps=%u\n", installed, tiles, refused);
        else std::fprintf(stderr, "DEV_TERRAIN_CHECK same=%llu tiles=%llu different=%llu\n", equal, equalTiles, different);
        if (log) close_range();
        std::fprintf(stderr, "DEV_TERRAIN_COVER_TOTAL");
        for (unsigned i = 0; i < totals.size(); ++i)
            std::fprintf(stderr, " %s=%llu", name(static_cast<Cover>(i)), totals[i]);
        std::fputc('\n', stderr);
    }
};
} // namespace terrain_projection
