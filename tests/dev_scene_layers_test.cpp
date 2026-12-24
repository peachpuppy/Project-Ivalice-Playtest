// The flat layers of a summon (runtime/dev_scene_layers.hpp) go on to the edges of the wider picture: places, texture
// coordinates and formats as in Gaia's Wrath (sky), Tornado (turned wind), Meteor (the meteor) and Big Bang (glow).
#include "dev_scene_layers.hpp"
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            std::exit(1); \
        } \
    } while (0)

namespace {

// Stand-ins for the 3D engine's own types, with the members the header uses.
struct Vertex {
    int FinalPosition[2]{}, HiresPosition[2]{}, FinalColor[3]{};
    int16_t TexCoords[2]{};
};
struct Polygon {
    Vertex* Vertices[10]{};
    unsigned NumVertices = 0;
    int FinalZ[10]{}, FinalW[10]{};
    uint32_t TexParam = 0;
    bool Degenerate = false, FacingView = true, Translucent = true, PerspectiveProjection = false;
    bool IsShadowMask = false, IsShadow = false;
    int Type = 0;
    unsigned VTop = 0, VBottom = 0;
    int YTop = 0, YBottom = 0, XTop = 0, XBottom = 0;
};
using Piece = scene_layers::Piece<Polygon, Vertex>;

constexpr int picture_width = 684, ds_left = 214;
constexpr uint32_t sky_128 = 0x1a433000; // A5I3, 128 x 128 texels, repeats both ways

struct Corner {
    int x, y, s, t;
};
struct Layer {
    std::vector<Vertex> vertices;
    Polygon polygon;
    Layer(const std::vector<Corner>& corners, uint32_t texture) {
        vertices.resize(corners.size());
        for (size_t i = 0; i < corners.size(); ++i) {
            const Corner& corner = corners[i];
            Vertex& vertex = vertices[i];
            vertex.FinalPosition[0] = corner.x;
            vertex.FinalPosition[1] = corner.y;
            vertex.HiresPosition[0] = corner.x * 16;
            vertex.HiresPosition[1] = corner.y * 16;
            vertex.TexCoords[0] = static_cast<int16_t>(corner.s);
            vertex.TexCoords[1] = static_cast<int16_t>(corner.t);
            polygon.Vertices[i] = &vertex;
            polygon.FinalZ[i] = 16645632;
            polygon.FinalW[i] = 4096;
        }
        polygon.NumVertices = static_cast<unsigned>(corners.size());
        polygon.TexParam = texture;
    }
    bool is_layer() const { return scene_layers::is_layer(polygon, ds_left); }
};

std::vector<Corner> whole_ds_picture(int texels) {
    return {{214, 0, 0, 1843}, {214, 192, 0, 3891}, {470, 192, texels * 16, 3891}, {470, 0, texels * 16, 1843}};
}

void only_layers_are_continued() {
    CHECK(Layer(whole_ds_picture(256), sky_128).is_layer());
    CHECK(Layer(whole_ds_picture(128), 0x06433000).is_layer());   // A3I5
    CHECK(!Layer(whole_ds_picture(256), 0x1fff0000).is_layer());  // direct colours: a creature, the meteor
    CHECK(!Layer(whole_ds_picture(128), 0x1a4f3000).is_layer());  // mirrored: a glow
    CHECK(!Layer({{214, 29, 0, 0}, {214, 192, 0, 1}, {470, 192, 1, 1}, {470, 29, 1, 0}}, sky_128).is_layer());

    Layer from_dark_to_light(whole_ds_picture(256), sky_128);
    from_dark_to_light.vertices[2].FinalColor[0] = 511;
    CHECK(!from_dark_to_light.is_layer());
    Layer opaque(whole_ds_picture(256), sky_128);
    opaque.polygon.Translucent = false;
    CHECK(!opaque.is_layer());

    Layer white(whole_ds_picture(0), 0); // the end of a summon: a plain colour, at last without anything behind it
    CHECK(white.is_layer());
    white.polygon.Translucent = false;
    CHECK(white.is_layer());
    auto pieces = std::make_unique<std::array<Piece, 10>>();
    CHECK(scene_layers::continue_layer(white.polygon, picture_width, pieces->data()) == 2);
}

void upright_layer_gets_one_piece_at_each_side() {
    const Layer sky(whole_ds_picture(256), sky_128);
    auto pieces = std::make_unique<std::array<Piece, 10>>();
    const unsigned count = scene_layers::continue_layer(sky.polygon, picture_width, pieces->data());
    CHECK(count == 2);
    for (unsigned i = 0; i < count; ++i) {
        const Piece& piece = (*pieces)[i];
        for (const Vertex& corner : piece.corners) {
            CHECK(corner.TexCoords[0] == (corner.FinalPosition[0] - ds_left) * 16); // one texel per pixel goes on
            CHECK(corner.TexCoords[1] == (corner.FinalPosition[1] ? 3891 : 1843));
            CHECK(corner.HiresPosition[0] == corner.FinalPosition[0] * 16);
        }
        CHECK(piece.polygon.YTop == 0 && piece.polygon.YBottom == 192);
        CHECK(piece.polygon.Vertices[piece.polygon.VTop]->FinalPosition[1] == 0);
        CHECK(piece.polygon.Vertices[piece.polygon.VBottom]->FinalPosition[0] == piece.polygon.XBottom);
    }
}

bool is_inside(const Polygon& polygon, double x, double y) {
    return scene_layers::covers(polygon, {x, y});
}

// Every pixel of the wider picture is covered once, by the layer or by one piece, and the texture goes on in a plane.
void check_turned_layer(const Layer& layer, unsigned expected_pieces, double s_x, double s_y, double t_x, double t_y) {
    CHECK(layer.is_layer());
    auto pieces = std::make_unique<std::array<Piece, 10>>();
    const unsigned count = scene_layers::continue_layer(layer.polygon, picture_width, pieces->data());
    CHECK(count == expected_pieces);
    for (int y = 0; y < 192; ++y) {
        for (int x = 0; x < picture_width; ++x) {
            const double middle_x = x + 0.501, middle_y = y + 0.499;
            unsigned covered = is_inside(layer.polygon, middle_x, middle_y);
            for (unsigned i = 0; i < count; ++i) {
                covered += is_inside((*pieces)[i].polygon, middle_x, middle_y);
            }
            CHECK(covered == 1);
        }
    }
    const Vertex& origin = layer.vertices[0];
    for (unsigned i = 0; i < count; ++i) {
        for (const Vertex& corner : (*pieces)[i].corners) {
            const int right = corner.FinalPosition[0] - origin.FinalPosition[0];
            const int down = corner.FinalPosition[1] - origin.FinalPosition[1];
            const double s = origin.TexCoords[0] + right * s_x + down * s_y;
            const double t = origin.TexCoords[1] + right * t_x + down * t_y;
            const int half_texel = 8;
            CHECK(std::abs(corner.TexCoords[0] - s) < half_texel && std::abs(corner.TexCoords[1] - t) < half_texel);
        }
    }
}

std::vector<Corner> on_a_plane(const std::vector<std::array<int, 2>>& places, double s_x, double s_y, double t_x,
                               double t_y) {
    std::vector<Corner> corners;
    for (const auto& place : places) {
        corners.push_back({place[0], place[1], static_cast<int>(std::lround(place[0] * s_x + place[1] * s_y)),
                           static_cast<int>(std::lround(place[0] * t_x + place[1] * t_y))});
    }
    return corners;
}

void turned_layers_reach_the_edges() {
    // Tornado's wind: a leaning rectangle, and one with a corner in the picture at each side.
    const std::vector<std::array<int, 2>> leaning{{83, 0}, {56, 192}, {573, 192}, {600, 0}};
    const std::vector<std::array<int, 2>> with_corners{{99, 34}, {132, 192}, {551, 192}, {510, 0}, {200, 0}};
    for (const bool is_seen_from_front : {true, false}) {
        auto first = on_a_plane(leaning, 1.5, 0.25, -3.0, 20.0);
        auto second = on_a_plane(with_corners, 0.5, -1.0, 4.0, 13.0);
        if (!is_seen_from_front) {
            std::reverse(first.begin(), first.end());
            std::reverse(second.begin(), second.end());
        }
        Layer wind(first, sky_128), storm(second, sky_128);
        wind.polygon.FacingView = storm.polygon.FacingView = is_seen_from_front;
        check_turned_layer(wind, 2, 1.5, 0.25, -3.0, 20.0);
        check_turned_layer(storm, 3, 0.5, -1.0, 4.0, 13.0);
    }
}

void far_texture_places_stay_in_range() {
    // Four texels per pixel, starting near the end of the 16 bits: whole repeats less.
    const Layer layer({{214, 0, 16000, 0}, {214, 192, 16000, 3072}, {470, 192, 32384, 3072}, {470, 0, 32384, 0}},
                      sky_128);
    auto pieces = std::make_unique<std::array<Piece, 10>>();
    CHECK(scene_layers::continue_layer(layer.polygon, picture_width, pieces->data()) == 2);
    for (unsigned i = 0; i < 2; ++i) {
        const auto& corners = (*pieces)[i].corners;
        int low = corners[0].TexCoords[0], high = low, low_x = corners[0].FinalPosition[0], high_x = low_x;
        for (const Vertex& corner : corners) {
            low = std::min<int>(low, corner.TexCoords[0]);
            high = std::max<int>(high, corner.TexCoords[0]);
            low_x = std::min(low_x, corner.FinalPosition[0]);
            high_x = std::max(high_x, corner.FinalPosition[0]);
            const int unwrapped = 16000 + (corner.FinalPosition[0] - ds_left) * 64;
            CHECK((corner.TexCoords[0] - unwrapped) % (128 * 16) == 0);
        }
        CHECK(high - low == (high_x - low_x) * 64);
    }
}

} // namespace

int main() {
    only_layers_are_continued();
    upright_layer_gets_one_piece_at_each_side();
    turned_layers_reach_the_edges();
    far_texture_places_stay_in_range();
    std::printf("scene layers: ok\n");
    return 0;
}
