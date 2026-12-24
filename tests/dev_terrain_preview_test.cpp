// SPDX-License-Identifier: GPL-3.0-or-later
// The battle map walk of dev_terrain_preview.hpp against tiles and polygons
// measured in the real game (tile rectangles, depths and texture coordinates
// only; no picture data). The memory around them is invented.
#include "dev_terrain_preview.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); return 1; } } while (0)

namespace {
struct Vertex { int FinalPosition[2]{}, HiresPosition[2]{}, FinalColor[3]{}; std::int16_t TexCoords[2]{}; };
struct Polygon {
    Vertex* Vertices[10]{};
    unsigned NumVertices = 4;
    int FinalZ[10]{}, FinalW[10]{};
    bool WBuffer = false;
    std::uint32_t Attr = 0, TexParam = 0, TexPalette = 0;
    bool Degenerate = false, Translucent = false, PerspectiveProjection = false, IsShadowMask = false, IsShadow = false;
    int Type = 0;
    unsigned VTop = 0, VBottom = 0;
    int YTop = 0, YBottom = 0, XTop = 0, XBottom = 0;
    std::uint32_t SortKey = 0;
};
struct Gpu {
    std::array<Polygon*, 2048> RenderPolygonRAM{};
    unsigned RenderNumPolygons = 0;
    unsigned FlushAttributes = 1; // the game keeps the order of see-through polygons
    bool RenderingEnabled = true, GeometryEnabled = true;
    unsigned GetRenderWidth() const { return 342; }
};
std::vector<std::uint8_t> ram(0x400000);
unsigned unlit = 0; // a polygon to draw in another colour, 0 for none
const std::uint8_t* read(std::uint32_t a, unsigned n) {
    return a < 0x02000000u || a >= 0x02400000u || n > 0x02400000u - a ? nullptr : ram.data() + (a - 0x02000000u);
}
void put(std::uint32_t a, unsigned n, std::uint32_t v) {
    for (unsigned i = 0; i < n; ++i) ram[a - 0x02000000u + i] = std::uint8_t(v >> (8 * i));
}
void option(const char* key, const char* value) {
#ifdef _WIN32
    _putenv_s(key, value);
#else
    setenv(key, value, 1);
#endif
}

// A tile record and the polygon seen for it in the 342-pixel picture.
struct Drawn { int left, top, right, bottom, z, u0, v0, u1, v1; };
struct Row {
    int left, top, right, bottom;  // DS pixels, before the clip
    int height;                    // the tile's own depth value
    int u0, v0, u1, v1;            // texels
    unsigned picture, palette, alpha, kind, family, layer, order; // record bytes 50-57
    Drawn seen;
    std::uint32_t attr, tex, pal;
};
constexpr std::uint32_t object = 0x022938c0u, view = object + 32, table = 0x02293ae0u, texs = 0x02297998u, pals = 0x022979c0u;
int scrollX = 400, scrollY = 176;

struct Scene {
    std::vector<Polygon> polygons;
    std::vector<Vertex> vertices;
    Gpu gpu{};
    void add(const Row& r, bool translucent) {
        Polygon p;
        p.Attr = r.attr; p.TexParam = r.tex; p.TexPalette = r.pal; p.Translucent = translucent;
        for (unsigned j = 0; j < 4; ++j) {
            Vertex v;
            const bool right = j >= 2, bottom = j == 1 || j == 2;
            v.FinalPosition[0] = right ? r.seen.right : r.seen.left;
            v.FinalPosition[1] = bottom ? r.seen.bottom : r.seen.top;
            v.TexCoords[0] = std::int16_t(right ? r.seen.u1 : r.seen.u0);
            v.TexCoords[1] = std::int16_t(bottom ? r.seen.v1 : r.seen.v0);
            v.FinalColor[0] = unlit && polygons.size() == unlit ? 144 : 143; v.FinalColor[1] = 271; v.FinalColor[2] = 335;
            vertices.push_back(v);
            p.FinalZ[j] = r.seen.z; p.FinalW[j] = 4096;
        }
        p.YTop = r.seen.top; p.YBottom = r.seen.bottom;
        p.SortKey = unsigned((r.seen.bottom << 8) | r.seen.top) | (translucent ? 0x10000u : 0u);
        polygons.push_back(p);
    }
    // The order the hardware model gives the list at VBlank.
    void sort() {
        for (unsigned i = 0; i < polygons.size(); ++i) {
            for (unsigned j = 0; j < 4; ++j) polygons[i].Vertices[j] = &vertices[4 * i + j];
            gpu.RenderPolygonRAM[i] = &polygons[i];
        }
        gpu.RenderNumPolygons = unsigned(polygons.size());
        std::stable_sort(gpu.RenderPolygonRAM.begin(), gpu.RenderPolygonRAM.begin() + gpu.RenderNumPolygons,
            [](const Polygon* a, const Polygon* b) {
                const auto key = [](const Polygon* p) { return p->Translucent ? 0x10000u : p->SortKey; };
                return key(a) < key(b);
            });
    }
};
bool same(const Polygon& a, const Polygon& b) {
    if (a.Attr != b.Attr || a.TexParam != b.TexParam || a.TexPalette != b.TexPalette || a.Translucent != b.Translucent ||
        a.SortKey != b.SortKey) return false;
    for (unsigned j = 0; j < 4; ++j)
        if (std::memcmp(a.Vertices[j]->FinalPosition, b.Vertices[j]->FinalPosition, sizeof(int) * 2) ||
            std::memcmp(a.Vertices[j]->TexCoords, b.Vertices[j]->TexCoords, sizeof(std::int16_t) * 2) ||
            std::memcmp(a.Vertices[j]->FinalColor, b.Vertices[j]->FinalColor, sizeof(int) * 3) ||
            a.FinalZ[j] != b.FinalZ[j] || a.FinalW[j] != b.FinalW[j]) return false;
    return true;
}

struct Texture { unsigned width, height, format, offset; };
void write_map(const std::vector<Row>& rows, const std::vector<Texture>& pictures, unsigned palettes) {
    std::fill(ram.begin(), ram.end(), std::uint8_t(0));
    put(0x0212eea8u, 4, object);
    put(object + 12, 4, 0x71);
    put(view, 2, unsigned(scrollX)); put(view + 2, 2, unsigned(scrollY));
    put(view + 16, 4, 4096);
    put(view + 172, 4, 0);
    put(view + 192, 2, 0x2e00);
    put(view + 208, 4, table); put(view + 216, 4, texs); put(view + 220, 4, pals);
    put(texs, 4, 0x20584554u); put(texs + 8, 4, std::uint32_t(pictures.size()));
    for (unsigned i = 0; i < pictures.size(); ++i) {
        const auto& t = pictures[i];
        put(texs + 16 + 12 * i, 2, t.width); put(texs + 18 + 12 * i, 2, t.height);
        put(texs + 20 + 12 * i, 1, t.format); put(texs + 24 + 12 * i, 4, t.offset);
    }
    put(pals, 4, 0x54544c50u); put(pals + 8, 4, palettes);
    for (unsigned i = 0; i < palettes; ++i) put(pals + 16 + 4 * i, 1, 4);
    unsigned lower = 0, upper = 0, group = 0, groups = 0, upperGroups = 0;
    const Row* last = nullptr;
    for (unsigned i = 0; i < rows.size(); ++i) {
        const Row& r = rows[i];
        const std::uint32_t a = table + 12 + 60 * i;
        for (unsigned j = 0; j < 4; ++j) {
            const bool right = j >= 2, bottom = j == 1 || j == 2;
            put(a + 12 * j, 2, unsigned((right ? r.right : r.left) + scrollX));
            put(a + 12 * j + 2, 2, unsigned((bottom ? r.bottom : r.top) + scrollY));
            put(a + 12 * j + 4, 2, unsigned(r.height));
            put(a + 12 * j + 6, 2, unsigned(right ? r.u1 : r.u0));
            put(a + 12 * j + 8, 2, unsigned(bottom ? r.v1 : r.v0));
        }
        const unsigned bytes[] = {r.picture, r.palette, r.alpha, r.kind, r.family, r.layer};
        for (unsigned j = 0; j < 6; ++j) put(a + 50 + j, 1, bytes[j]);
        put(a + 56, 2, r.order);
        put(a + 58, 2, unsigned(r.height) + (r.kind || r.order ? 72u : 104u));
        if (!r.order) {
            if (!last || last->layer != r.layer) { ++groups; group = 0; }
            put(view + 26 + 2 * (groups - 1), 2, ++group);
            ++lower;
        } else {
            if (!upperGroups || last->picture != r.picture) { ++upperGroups; upper = 0; }
            put(view + 46 + 2 * (upperGroups - 1), 2, ++upper);
        }
        last = &r;
    }
    put(view + 22, 2, lower);
    ram[view + 24 - 0x02000000u] = std::uint8_t(groups);
    ram[view + 44 - 0x02000000u] = std::uint8_t(upperGroups);
}
bool on_screen(const Row& r) { return r.right > 0 && r.left < 256 && r.bottom > 0 && r.top < 192; }
bool see_through(const Row& r) { const unsigned f = (r.tex >> 26) & 7; return f == 1 || f == 6 || r.alpha < 31; }

// Runs the preview on what the game drew and compares with what it would have
// drawn for the wide picture: same polygons in the same places of the list.
int compare(const std::vector<Row>& rows, bool expectExtra = true) {
    using namespace terrain_projection;
    Scene plain, wide;
    const Row backdrop{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 31, 0, 0, 0, 0, {0, 0, 342, 80, 16773120, 0, 0, 0, 0}, 0x001f00c0u, 0, 0};
    const Row unit{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 31, 0, 0, 0, 0, {100, 80, 132, 104, 13000000, 0, 0, 512, 512}, 0x3f1f00c0u, 0x70000000u, 5};
    for (Scene* s : {&plain, &wide}) s->add(backdrop, false);
    for (const Row& r : rows) {
        if (on_screen(r)) plain.add(r, see_through(r));
        wide.add(r, see_through(r));
    }
    for (Scene* s : {&plain, &wide}) { s->add(unit, false); s->sort(); }
    const Gpu before = plain.gpu;
    Preview<Gpu> preview(read);
    preview.reset();
    preview.install(plain.gpu, true, 1);
    if (!expectExtra) {
        CHECK(plain.gpu.RenderNumPolygons == before.RenderNumPolygons);
        CHECK(plain.gpu.RenderPolygonRAM == before.RenderPolygonRAM);
        return 0;
    }
    CHECK(plain.gpu.RenderNumPolygons == wide.gpu.RenderNumPolygons);
    for (unsigned i = 0; i < wide.gpu.RenderNumPolygons; ++i)
        CHECK(same(*plain.gpu.RenderPolygonRAM[i], *wide.gpu.RenderPolygonRAM[i]));
    CHECK(preview.guest_count(plain.gpu.RenderNumPolygons) == before.RenderNumPolygons);
    // The game's own list comes back untouched, and a picture without a new
    // swap shows the same extended list again.
    preview.restore(plain.gpu);
    CHECK(plain.gpu.RenderNumPolygons == before.RenderNumPolygons && plain.gpu.RenderPolygonRAM[0] == before.RenderPolygonRAM[0]);
    preview.install(plain.gpu, false, 2);
    CHECK(plain.gpu.RenderNumPolygons == wide.gpu.RenderNumPolygons);
    preview.restore(plain.gpu);
    return 0;
}

// Recording 35, frame 12311 (camera 400,176). Places right of the centre are those of the corrected
// 16:9 picture: the DS pixel plus 43 (dev_wide_clip.hpp), one more than in the recording.
constexpr std::uint32_t A = 0x011f00c0u, T = 0x73500000u;
const std::vector<Texture> nazan_pictures{{256, 512, 4, 0}, {256, 512, 4, 0}};
const std::vector<Row> nazan{
    {112, 184, 144, 192, 576, 48, 376, 80, 384, 1, 0, 31, 1, 2, 0, 0, {155, 184, 187, 192, 14122496, 768, 6016, 1280, 6144}, A, T, 0x2e0},
    {160, 160, 192, 168, 544, 48, 288, 80, 296, 0, 0, 31, 0, 0, 0, 0, {203, 160, 235, 168, 14122496, 768, 4608, 1280, 4736}, A, T, 0x2e0},
    {-16, 120, 0, 184, 384, 192, 80, 208, 144, 1, 0, 31, 1, 2, 0, 0, {27, 120, 43, 184, 14908928, 3072, 1280, 3328, 2304}, A, T, 0x2e0},
    {16, 128, 32, 136, 384, 32, 360, 48, 368, 1, 0, 31, 1, 2, 0, 0, {59, 128, 75, 136, 14908928, 512, 5760, 768, 5888}, A, T, 0x2e0},
    {-16, 80, 0, 104, 352, 240, 176, 256, 200, 0, 0, 31, 0, 0, 0, 0, {27, 80, 43, 104, 14908928, 3840, 2816, 4096, 3200}, A, T, 0x2e0},
    {-32, 80, -16, 176, 352, 32, 0, 48, 96, 1, 0, 31, 1, 2, 0, 0, {11, 80, 27, 176, 15040000, 512, 0, 768, 1536}, A, T, 0x2e0},
    {32, 80, 64, 104, 352, 64, 200, 96, 224, 1, 0, 31, 1, 2, 0, 0, {75, 80, 107, 104, 15040000, 1024, 3200, 1536, 3584}, A, T, 0x2e0},
    {-48, 0, -16, 80, 320, 160, 0, 192, 80, 1, 0, 31, 1, 2, 0, 0, {0, 0, 27, 80, 15171072, 2640, 0, 3072, 1280}, A, T, 0x2e0},
    {256, 80, 272, 168, 320, 80, 0, 96, 88, 1, 0, 31, 1, 2, 0, 0, {299, 80, 315, 168, 15171072, 1280, 0, 1536, 1408}, A, T, 0x2e0},
    {112, -40, 128, 16, 128, 64, 88, 80, 144, 1, 0, 31, 1, 2, 0, 0, {155, 0, 171, 16, 15957504, 1024, 2047, 1280, 2304}, A, T, 0x2e0},
};

// Map 3, frame 16900, camera 257,198. The third see-through
// tile is moved 119 pixels left, into the strip: no such tile was in this view.
constexpr std::uint32_t G = 0x5b500000u;
const std::vector<Texture> shade_pictures{{256, 512, 6, 0}, {256, 512, 4, 0}, {256, 512, 4, 0}};
const std::vector<Row> shade{
    {127, 170, 143, 194, 672, 240, 144, 256, 168, 1, 1, 31, 0, 1, 0, 0, {170, 170, 186, 192, 13598208, 3840, 2304, 4096, 2656}, A, T, 0x2e1},
    {143, 178, 175, 194, 672, 96, 216, 128, 232, 1, 1, 31, 0, 1, 0, 0, {186, 178, 218, 192, 13598208, 1536, 3456, 2048, 3680}, A, T, 0x2e1},
    {191, 146, 223, 154, 512, 128, 376, 160, 384, 2, 1, 31, 1, 3, 0, 0, {234, 146, 266, 154, 14384640, 2048, 6016, 2560, 6144}, A, T, 0x2e1},
    {271, 138, 287, 154, 416, 128, 248, 144, 264, 2, 1, 31, 1, 3, 0, 0, {314, 138, 330, 154, 14777856, 2048, 3968, 2304, 4224}, A, T, 0x2e1},
    {271, 66, 287, 122, 384, 224, 56, 240, 112, 2, 1, 31, 1, 3, 0, 0, {314, 66, 330, 122, 14908928, 3584, 896, 3840, 1792}, A, T, 0x2e1},
    {71, 146, 103, 154, 2016, 112, 304, 144, 312, 0, 0, 31, 0, 0, 0, 1, {114, 146, 146, 154, 8093184, 1792, 4864, 2304, 4992}, A, G, 0x2e0},
    {71, 138, 103, 146, 2016, 208, 304, 240, 312, 0, 0, 31, 0, 0, 0, 1, {114, 138, 146, 146, 8093184, 3328, 4864, 3840, 4992}, A, G, 0x2e0},
    {-16, 154, 0, 162, 608, 48, 208, 64, 216, 0, 0, 31, 0, 0, 1, 1, {27, 154, 43, 162, 13858304, 768, 3328, 1024, 3456}, A, G, 0x2e0},
    {71, 154, 103, 162, 608, 80, 296, 112, 304, 0, 0, 31, 0, 0, 1, 1, {114, 154, 146, 162, 13858304, 1280, 4736, 1792, 4864}, A, G, 0x2e0},
    {71, 162, 103, 170, 608, 176, 296, 208, 304, 0, 0, 31, 0, 0, 1, 1, {114, 162, 146, 170, 13858304, 2816, 4736, 3328, 4864}, A, G, 0x2e0},
};
} // namespace

int main() {
    using namespace terrain_projection;
    option("IVALICE_DEV_TERRAIN_PREVIEW", "1");
    option("IVALICE_DEV_WIDE_TERRAIN", "");
    write_map(nazan, nazan_pictures, 1);
    if (compare(nazan)) return 1;

    // A switched-off tile family is neither expected nor added (family 0: one
    // tile in the view, one in the left strip).
    std::vector<Row> rows;
    for (const Row& r : nazan) if (r.family != 0) rows.push_back(r);
    ram[view + 198 - 0x02000000u] = 1;
    if (compare(rows)) return 1;
    ram[view + 198 - 0x02000000u] = 0;

    // Anything that does not match what the game drew leaves the list alone.
    if (compare(rows, false)) return 1;                       // tiles missing from the picture
    put(view, 2, unsigned(scrollX + 1));
    if (compare(nazan, false)) return 1;                      // camera moved on
    put(view, 2, unsigned(scrollX));
    rows = nazan;
    std::swap(rows[0], rows[1]);
    if (compare(rows, false)) return 1;                       // not the game's order
    rows = nazan;
    for (Row& r : rows) r.pal = 0x2f0;
    if (compare(rows, false)) return 1;                       // other colours
    put(view + 16, 4, 4000);
    if (compare(nazan, false)) return 1;                      // zoomed out: the game sends every tile itself
    put(view + 16, 4, 4200);
    if (compare(nazan, false)) return 1;                      // zoomed in: not verified
    put(view + 16, 4, 4096);
    put(view + 20, 2, 5);
    if (compare(nazan, false)) return 1;                      // turned
    put(view + 20, 2, 0);
    put(table + 12 + 12, 2, 7);
    if (compare(nazan, false)) return 1;                      // a tile that is not an upright rectangle
    write_map(nazan, nazan_pictures, 1);
    put(texs, 4, 0);
    if (compare(nazan, false)) return 1;                      // unknown texture list
    write_map(nazan, nazan_pictures, 1);
    put(object + 12, 4, 0x70);
    if (compare(nazan, false)) return 1;                      // map not shown
    put(0x0212eea8u, 4, 0);
    if (compare(nazan, false)) return 1;                      // no map

    // Two maps draw the first pass in two groups, the second one a step nearer.
    // The group is only extended when a tile in the view confirms its depth.
    rows = nazan;
    for (unsigned i = 7; i < rows.size(); ++i) { rows[i].layer = 1; rows[i].seen.z -= 4096; }
    write_map(rows, nazan_pictures, 1);
    if (compare(rows)) return 1;
    rows.pop_back(); // its only tile in the view
    write_map(rows, nazan_pictures, 1);
    if (compare(rows, false)) return 1;

    // Second pass: the see-through tiles of map 3 (camera 257,198) after the
    // opaque ones. They end up last in the list, in the game's own order.
    scrollX = 257; scrollY = 198;
    write_map(shade, shade_pictures, 2);
    put(pals + 16, 1, 6);
    put(pals + 16 + 4 + 2, 2, 16);
    if (compare(shade)) return 1;
    rows = shade;
    for (Row& r : rows) if (r.order) r.seen.z -= 2048;
    if (compare(rows, false)) return 1;                       // another depth
    rows = shade;
    for (Row& r : rows) if (r.order) r.attr = 0x011000c0u;
    if (compare(rows, false)) return 1;                       // another strength
    rows = shade;
    rows.pop_back(); rows.pop_back();
    if (compare(rows, false)) return 1;                       // a tile missing
    put(table + 12 + 60 * 5 + 53, 1, 2);
    if (compare(shade, false)) return 1;                      // a depth kind no map uses
    put(table + 12 + 60 * 5 + 53, 1, 0);
    put(object + 12, 4, 0x471);
    if (compare(shade, false)) return 1;                      // the other way of drawing it
    put(object + 12, 4, 0x71);
    if (compare(shade)) return 1;
    write_map(nazan, nazan_pictures, 1);
    scrollX = 400; scrollY = 176;

    // An empty group has no first tile to read a layer or a picture from.
    write_map(nazan, nazan_pictures, 1);
    ram[view + 24 - 0x02000000u] = 2;
    if (compare(nazan, false)) return 1;
    ram[view + 24 - 0x02000000u] = 1;
    ram[view + 44 - 0x02000000u] = 1;
    if (compare(nazan, false)) return 1;
    ram[view + 44 - 0x02000000u] = 0;
    if (compare(nazan)) return 1;

    // Tiles lit differently: the side tiles' colour would be a guess.
    unlit = 3;
    if (compare(nazan, false)) return 1;
    unlit = 0;

    // Never together with the setting that gives the game more work.
    write_map(nazan, nazan_pictures, 1);
    option("IVALICE_DEV_WIDE_TERRAIN", "1");
    if (compare(nazan, false)) return 1;
    option("IVALICE_DEV_WIDE_TERRAIN", "");
    if (compare(nazan)) return 1;

    // The check mode finds the preview's tiles in a list the game widened
    // itself, leaves that list alone and notices a wrong side tile.
    option("IVALICE_DEV_WIDE_TERRAIN", "1");
    option("IVALICE_DEV_TERRAIN_COVER", "1");
    Scene game;
    for (const Row& r : nazan) game.add(r, false);
    game.sort();
    Preview<Gpu> checker(read);
    checker.reset();
    checker.install(game.gpu, true, 1);
    CHECK(checker.checked() == 1 && checker.differences() == 0 && game.gpu.RenderNumPolygons == nazan.size());
    game.polygons[2].YTop += 1; // a side tile
    checker.install(game.gpu, true, 2);
    CHECK(checker.checked() == 1 && checker.differences() == 1);
    return 0;
}
