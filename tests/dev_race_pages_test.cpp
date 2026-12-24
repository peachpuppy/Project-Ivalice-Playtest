// The race pages of the intro in the 16:9 picture (dev_race_pages.hpp).
// The pieces are those of two standing pages, with their columns as the DS has them.
#include "dev_race_pages.hpp"

#include "dev_list_again.hpp"

#include <cstdio>
#include <cstdlib>
#include <deque>

namespace {

#define CHECK(condition)                                                              \
    do {                                                                              \
        if (!(condition)) {                                                           \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);      \
            std::exit(1);                                                             \
        }                                                                             \
    } while (0)

constexpr int picture_side = 43;
constexpr int wide_width = 342;
// From a column on the DS to the same distance from the right edge of the 16:9 picture.
constexpr int to_right_edge = 2 * picture_side;

// Texture words as the game writes them.
constexpr uint32_t plain_texture = 0x064f9000;
constexpr uint32_t figure_texture = 0x06cf8000;
constexpr uint32_t letter_texture = 0x2b909cc8;
constexpr uint32_t battle_texture = 0x45236580;

constexpr int32_t first_text_line = 574976;
constexpr int32_t last_text_line = 558592;
constexpr int32_t battle_depth = 13630976;

// The six depths of a page, from the nearest to the furthest.
constexpr int32_t piece_depth(int step) {
    return race_pages::nearest_piece_depth + step * race_pages::piece_depth_step;
}

struct Vertex {
    int32_t FinalPosition[2]{};
    int32_t HiresPosition[2]{};
    int16_t TexCoords[2]{};
};

struct Polygon {
    Vertex* Vertices[10]{};
    uint32_t NumVertices = 4;
    int32_t FinalZ[10]{};
    uint32_t TexParam = 0;
    bool Degenerate = false;
    uint32_t VTop = 0;
    uint32_t VBottom = 1;
    int32_t XTop = 0;
    int32_t XBottom = 0;
    int32_t YTop = 0;
    int32_t YBottom = 0;
};

struct Scene {
    std::deque<Vertex> vertices;
    std::deque<Polygon> polygons;
    std::vector<Polygon*> list;

    // Adds a rectangle. Its corners go left top, left bottom, right bottom, right top.
    Polygon& add(int32_t depth, uint32_t texture, int ds_left, int ds_right, int texture_left = 0,
                 int texture_right = 16) {
        const int columns[4] = {ds_left, ds_left, ds_right, ds_right};
        const int rows[4] = {0, 20, 20, 0};
        Polygon polygon;
        polygon.TexParam = texture;
        for (int i = 0; i < 4; ++i) {
            Vertex vertex;
            vertex.FinalPosition[0] = columns[i] + picture_side;
            vertex.FinalPosition[1] = rows[i];
            vertex.HiresPosition[0] = vertex.FinalPosition[0] * race_pages::fine_steps;
            vertex.HiresPosition[1] = rows[i] * race_pages::fine_steps;
            vertex.TexCoords[0] = static_cast<int16_t>(i < 2 ? texture_left : texture_right);
            vertices.push_back(vertex);
            polygon.Vertices[i] = &vertices.back();
            polygon.FinalZ[i] = depth;
        }
        polygon.XTop = polygon.XBottom = ds_left + picture_side;
        polygons.push_back(polygon);
        list.push_back(&polygons.back());
        return polygons.back();
    }

    unsigned count() const { return static_cast<unsigned>(list.size()); }
};

using Layout = race_pages::Layout<Polygon, Vertex>;

bool is_letter(const Polygon* polygon) { return polygon->TexParam == letter_texture; }
bool apply(Layout& layout, Scene& scene) {
    return layout.apply(scene.list, scene.count(), picture_side, is_letter);
}

// Columns of the 16:9 picture.
int left(const Polygon& polygon) { return polygon.Vertices[0]->FinalPosition[0]; }
int right(const Polygon& polygon) { return polygon.Vertices[2]->FinalPosition[0]; }
bool fills_the_width(const Polygon& polygon) { return left(polygon) == 0 && right(polygon) >= wide_width; }

struct BangaaPage {
    Scene scene;
    Polygon& fighter = scene.add(battle_depth, battle_texture, 161, 193);
    Polygon& base_strip = scene.add(piece_depth(5), plain_texture, -9, 264, 2016, 2032);
    Polygon& bar = scene.add(piece_depth(4), plain_texture, 157, 246, 16, 1456);
    Polygon& strip_end = scene.add(piece_depth(3), plain_texture, 249, 257);
    // This strip reaches so far out that the edge of the 16:9 picture has cut it off.
    Polygon& cut_strip = scene.add(piece_depth(3), plain_texture, -43, 174);
    Polygon& thin_strip = scene.add(piece_depth(3), plain_texture, -5, 258);
    Polygon& top_strip = scene.add(piece_depth(3), plain_texture, -9, 264);
    Polygon& name = scene.add(piece_depth(2), plain_texture, 93, 220, 0, 2048);
    Polygon& shadow = scene.add(piece_depth(1), figure_texture, -1, 127);
    Polygon& figure = scene.add(piece_depth(0), figure_texture, -14, 114);
    Polygon& end_of_text = scene.add(last_text_line, letter_texture, 250, 266);
    Polygon& start_of_text = scene.add(first_text_line, letter_texture, 137, 153);
    Polygon& no_letter = scene.add(last_text_line, plain_texture, 10, 20);
};

void check_page_as_the_game_gave_it(const BangaaPage& page) {
    CHECK(left(page.figure) == -14 + picture_side);
    CHECK(left(page.base_strip) == -9 + picture_side);
    CHECK(right(page.base_strip) == 264 + picture_side);
    CHECK(page.base_strip.Vertices[2]->HiresPosition[0] == (264 + picture_side) * race_pages::fine_steps);
    CHECK(left(page.end_of_text) == 250 + picture_side);
    CHECK(page.bar.XTop == 157 + picture_side);
}

void check_page_in_16_by_9(const BangaaPage& page) {
    // The left edge of the picture hides what the edge of the DS screen hid.
    CHECK(left(page.figure) == -14);
    CHECK(right(page.figure) == 114);
    CHECK(left(page.shadow) == -1);

    CHECK(fills_the_width(page.base_strip));
    CHECK(page.base_strip.Vertices[0]->TexCoords[0] == 2016);
    CHECK(fills_the_width(page.top_strip));
    CHECK(fills_the_width(page.thin_strip));
    CHECK(left(page.cut_strip) == 0);
    CHECK(right(page.cut_strip) == 174 + to_right_edge);
    CHECK(left(page.strip_end) == 249 + to_right_edge);
    CHECK(right(page.strip_end) >= wide_width);

    CHECK(left(page.bar) == 157 + to_right_edge);
    CHECK(right(page.bar) == 246 + to_right_edge);
    CHECK(left(page.name) == 93 + to_right_edge);
    CHECK(page.name.Vertices[0]->TexCoords[0] == 0);
    CHECK(left(page.end_of_text) == 250 + to_right_edge);
    CHECK(left(page.start_of_text) == 137 + to_right_edge);

    // The renderer's other copies of the columns go along.
    CHECK(page.figure.XTop == -14);
    CHECK(page.bar.XTop == 157 + to_right_edge);
    CHECK(page.bar.Vertices[2]->HiresPosition[0] == (246 + to_right_edge) * race_pages::fine_steps);

    CHECK(left(page.fighter) == 161 + picture_side);
    CHECK(left(page.no_letter) == 10 + picture_side);
}

// The game does not send a new list for every picture. A page that is shown again comes out the same, and a saved state
// holds the places the game gave.
void test_page_is_laid_out_the_same_every_time() {
    struct Memory {
        int unused = 0;
    };
    BangaaPage page;
    Layout layout;
    Memory memory;
    dev_list_again::Keeper<Polygon, Vertex, Memory> keeper;
    for (int picture = 0; picture < 3; ++picture) {
        const bool is_new_list = picture == 0;
        keeper.swapped(page.scene.list.data(), page.scene.count(), is_new_list, true, memory);
        check_page_as_the_game_gave_it(page);
        CHECK(apply(layout, page.scene));
        check_page_in_16_by_9(page);

        keeper.with_given(page.scene.list.data(), page.scene.count(), [&] { check_page_as_the_game_gave_it(page); });
        check_page_in_16_by_9(page);
    }
}

// The game hands out the depths in another order here: the shadow lies where the Bangaa page has the name, and the
// names of the bars lie where it has the figure. Each piece still goes with its own edge. Recorded on the French page of
// the nu mou; the French seeq and the Spanish hume and nu mou have the same order, all other pages the one above.
void test_order_of_depths_does_not_matter() {
    Layout layout;
    Scene french_nu_mou_page;
    Scene& scene = french_nu_mou_page;
    const Polygon& shadow = scene.add(piece_depth(2), figure_texture, 0, 128, 0, 2048);
    const Polygon& staff_of_shadow = scene.add(piece_depth(2), figure_texture, 128, 152, 0, 384);
    const Polygon& name = scene.add(piece_depth(2), plain_texture, 93, 220, 0, 2048);
    const Polygon& figure = scene.add(piece_depth(1), figure_texture, -13, 115, 0, 2048);
    const Polygon& names_of_bars = scene.add(piece_depth(0), plain_texture, 63, 175, 0, 1792);
    CHECK(apply(layout, scene));
    CHECK(left(shadow) == 0);
    CHECK(left(staff_of_shadow) == 128);
    CHECK(left(figure) == -13);
    CHECK(left(name) == 93 + to_right_edge);
    CHECK(left(names_of_bars) == 63 + to_right_edge);
}

void test_piece_between_the_depths_is_not_part_of_a_page() {
    Layout layout;
    Scene scene;
    scene.add(piece_depth(2) + 4096, figure_texture, 0, 128, 0, 2048);
    CHECK(!apply(layout, scene));
}

// A step from one picture to the next is as long as the game's own.
void test_slides_keep_the_games_steps() {
    using race_pages::Kind;
    using race_pages::wide_column;
    for (int column = -200; column < 256; ++column) {
        for (const Kind kind : {Kind::figure, Kind::text}) {
            CHECK(wide_column(kind, column + 1, picture_side) - wide_column(kind, column, picture_side) == 1);
        }
    }
}

// While the name comes in three times its size, its cut left end is never in view.
void test_name_never_shows_its_cut_end() {
    constexpr int texture_width = 2048;
    constexpr int name_width = 384;
    for (int hidden = 0; hidden < 120; ++hidden) {
        const int texture_left = hidden * texture_width / name_width;
        const int right_end = -picture_side + name_width - hidden;
        const race_pages::LeftEnd end =
            race_pages::left_end_of_name(-picture_side, right_end, texture_left, texture_width, picture_side);

        // Either all of the name is there, or it still goes on beyond the edge of the picture. Whole texture columns
        // are up to 5 wide here, so the end may be one column short.
        const int added = std::min(hidden, picture_side);
        CHECK(end.column == -added || (hidden > 0 && end.column == 1 - added));
        CHECK(end.texture_column >= 0);
        CHECK(hidden > picture_side || end.texture_column <= 12);
        const int added_texture = texture_left - end.texture_column;
        CHECK(std::abs(added_texture + end.column * texture_width / name_width) <= 6);
    }
    const race_pages::LeftEnd whole = race_pages::left_end_of_name(-20, 100, 0, texture_width, picture_side);
    CHECK(whole.column == -20 + picture_side);
    CHECK(whole.texture_column == 0);
}

// The text sets out before the rest of its page and must not jump when the page follows.
void test_text_alone_belongs_to_a_page_only_while_it_comes_in() {
    Layout layout;
    Scene arriving;
    const Polygon& outside = arriving.add(first_text_line, letter_texture, 284, 299);
    const Polygon& inside = arriving.add(first_text_line, letter_texture, 233, 249);
    CHECK(apply(layout, arriving));
    CHECK(left(outside) == 284 + to_right_edge);
    CHECK(left(inside) == 233 + to_right_edge);

    Scene with_a_card;
    const Polygon& letter = with_a_card.add(first_text_line, letter_texture, 284, 299);
    with_a_card.add(540160, plain_texture, 68, 102);
    CHECK(!apply(layout, with_a_card));
    CHECK(left(letter) == 284 + picture_side);

    Scene standing;
    standing.add(first_text_line, letter_texture, 233, 249);
    CHECK(!apply(layout, standing));
}

void test_shared_corner_moves_once() {
    Layout layout;
    Scene scene;
    Polygon& first = scene.add(piece_depth(3), plain_texture, 177, 214);
    Polygon& second = scene.add(piece_depth(3), plain_texture, 214, 250);
    second.Vertices[0] = first.Vertices[3];
    second.Vertices[1] = first.Vertices[2];
    CHECK(apply(layout, scene));
    CHECK(right(first) == 214 + to_right_edge);
    CHECK(left(second) == 214 + to_right_edge);
}

} // namespace

int main() {
    test_page_is_laid_out_the_same_every_time();
    test_order_of_depths_does_not_matter();
    test_piece_between_the_depths_is_not_part_of_a_page();
    test_slides_keep_the_games_steps();
    test_name_never_shows_its_cut_end();
    test_text_alone_belongs_to_a_page_only_while_it_comes_in();
    test_shared_corner_moves_once();
    std::puts("race pages ok");
}
