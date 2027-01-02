// The scroll bar beside the list of Set Abilities and beside the choices for a reaction or passive ability: the game's
// own, with both arrows. Authored pixels only. Their places are measured on the DS in English, French and Spanish.
#include "dev_ability_pages.hpp"
#include "outlined_letters_fixture.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

using namespace viewer_ability_cards;
using dev_game_language::Language;
using viewer_scroll_bar::arrow_colour;
using viewer_scroll_bar::blue;

#define CHECK(condition)                                                                 \
    do {                                                                                 \
        if (!(condition)) {                                                              \
            std::fprintf(stderr, "Ability scroll bar check failed at line %d\n", __LINE__); \
            std::exit(1);                                                                \
        }                                                                                \
    } while (false)

constexpr int wide = viewer_clan::width, high = viewer_clan::height;
constexpr uint32_t ground = 0x1c969e, cursor = 0x2cefb6;
constexpr uint32_t letter = 0xcfe7df, round_mark = 0x003461, ap_bar = 0x1c4559;
constexpr Language languages[] = {Language::english, Language::french, Language::spanish};
constexpr int first_row = 89, row_height = 16, rows_in_view = 5;

struct Extent {
    int left = wide, top = high, right = -1, bottom = -1, count = 0;
};
static Extent extent_of(const Canvas& canvas, uint32_t colour, Rect in = {0, 0, wide, high}) {
    Extent found;
    for (int y = in.y; y < in.y + in.h; ++y) {
        for (int x = in.x; x < in.x + in.w; ++x) {
            if (canvas[static_cast<size_t>(y * wide + x)] == colour) {
                found.left = std::min(found.left, x);
                found.top = std::min(found.top, y);
                found.right = std::max(found.right, x);
                found.bottom = std::max(found.bottom, y);
                ++found.count;
            }
        }
    }
    return found;
}

// The DS's lower screen with five rows of a list, and the upper one with the page of a set.
struct Screens {
    ListColumns at;
    std::vector<uint32_t> upper = std::vector<uint32_t>(256 * 192, 0x1882cb);
    std::vector<uint32_t> lower = std::vector<uint32_t>(256 * 192, ground);

    explicit Screens(Language language) : at(list_columns(language)) {
        fill(upper, {0, 0, 14, 192}, 0x08b2b2);
        fill(lower, {at.left, 145, 1, 1}, 0x0c1424);
        fill(lower, {at.left + 1, 145, 1, 1}, 0x1ce7e7);
        fill(lower, {245, 172, 1, 1}, 0x146d86);
        fill(lower, {245, 173, 1, 1}, 0x0c1424);
    }
    static void fill(std::vector<uint32_t>& screen, Rect area, uint32_t colour) {
        for (int y = area.y; y < area.y + area.h; ++y) {
            std::fill_n(screen.begin() + y * 256 + area.x, area.w, colour);
        }
    }
    // The round mark is one column wider at the left in the chosen row. The name begins 13 columns after `at.name`.
    void add_row(int row, int name_columns, bool is_chosen) {
        const int y = first_row + row * row_height;
        if (is_chosen) {
            fill(lower, {at.name + 9, y, 190, 14}, cursor);
        }
        fill(lower, {at.name + (is_chosen ? 1 : 2), y + 4, is_chosen ? 8 : 6, 6}, round_mark);
        fill(lower, {at.name + 13, y + 2, name_columns, 9}, letter);
        fill(lower, {at.progress + 2, y + 3, 64, 8}, ap_bar);
    }
    void add_bar() {
        constexpr int half_widths[viewer_scroll_bar::arrow_rows] = {1, 2, 3, 4, 5, 6, 6};
        const int middle = at.bar.x + at.bar.w / 2, last = at.bar.y + at.bar.h - 1;
        for (int row = 0; row < viewer_scroll_bar::arrow_rows; ++row) {
            const int half = half_widths[row];
            fill(lower, {middle - half, at.bar.y + row, 2 * half, 1}, arrow_colour);
            fill(lower, {middle - half, last - row, 2 * half, 1}, arrow_colour);
        }
        fill(lower, {middle - 4, at.bar.y + 8, 8, 40}, blue.thumb);
        fill(lower, {middle - 4, at.bar.y + 48, 8, 24}, blue.track);
    }
};

static viewer_law::Assets test_assets() {
    viewer_law::Assets assets;
    assets.font.chars.push_back(' ');
    assets.font.image.assign(12, 0);
    assets.page_art.tiles.resize(viewer_shop::page_art_tiles * viewer_shop::page_art_tile_bytes);
    return assets;
}

// Avoid compiling two static aggregate initializers for the same empty unit.
static const viewer_fitting_room::Tracker& empty_unit() {
    static const auto unit = std::make_unique<viewer_fitting_room::Tracker>();
    return *unit;
}

// The list of Set Abilities with `count` sets.
static Canvas draw_sets(const Screens& screens, int count, int row, Layout& hits, const viewer_law::Assets& assets,
                        const viewer_fitting_room::Tracker& unit) {
    Canvas canvas(wide * high, 0);
    std::vector<uint32_t> scratch;
    viewer_jobs::UnitMenuState page;
    page.page = viewer_jobs::UnitMenuPage::ability_choices;
    page.row = row;
    page.length = count;
    const bool is_drawn = render(canvas, hits, scratch, screens.upper.data(), screens.lower.data(), unit, assets, page,
                                 true, true, nullptr, screens.at);
    CHECK(is_drawn);
    return canvas;
}
static Canvas draw_sets(const Screens& screens, int count, int row, Layout& hits) {
    static const viewer_law::Assets assets = test_assets();
    return draw_sets(screens, count, row, hits, assets, empty_unit());
}
static Screens set_list(Language language, int count, int chosen, int name_columns) {
    Screens screens(language);
    for (int row = 0; row < std::min(count, rows_in_view); ++row) {
        screens.add_row(row, name_columns, row == chosen);
    }
    if (count > rows_in_view) {
        screens.add_bar();
    }
    return screens;
}
constexpr Rect left_card{0, 0, 146, high};
constexpr int first_list_row = 45, second_line = 13;

// Five sets have no bar. With the sixth it comes, whole, and as long as the list. The names stay where they are, the
// bars for the AP make room.
static void test_bar_beside_the_sets() {
    constexpr int short_name = 20, long_name = 60;
    for (const Language language : languages) {
        for (const int name_columns : {short_name, long_name}) {
            Layout hits_of_five, hits_of_six;
            const Canvas five = draw_sets(set_list(language, 5, 1, name_columns), 5, 1, hits_of_five);
            const Canvas six = draw_sets(set_list(language, 6, 1, name_columns), 6, 1, hits_of_six);
            CHECK(extent_of(five, arrow_colour).count == 0 && extent_of(five, blue.thumb).count == 0);

            const int lines = name_columns == long_name ? row_height + second_line : row_height;
            const Extent arrows = extent_of(six, arrow_colour);
            CHECK(arrows.count == 2 * 54 && arrows.left == 132 && arrows.right == 143);
            CHECK(arrows.top == first_list_row && arrows.bottom == first_list_row + rows_in_view * lines - 2);
            const Extent thumb = extent_of(six, blue.thumb), track = extent_of(six, blue.track);
            CHECK(thumb.left == 134 && thumb.right == 141 && thumb.top == first_list_row + 8);
            CHECK(track.top == thumb.bottom + 1 && track.bottom == arrows.bottom - 8);

            const Extent names = extent_of(five, letter, left_card), same_names = extent_of(six, letter, left_card);
            CHECK(names.left == 22 && same_names.left == 22 && names.right == same_names.right);
            CHECK(names.count == same_names.count);
            const Extent bars = extent_of(five, ap_bar, left_card), moved_bars = extent_of(six, ap_bar, left_card);
            CHECK(moved_bars.right == bars.right - columns_for_bar && moved_bars.count == bars.count);
            CHECK(extent_of(six, cursor, left_card).right == 130); // one column before the bar

            const Rect ds_bar = list_columns(language).bar;
            const auto upper_arrow = viewer_clan::touch(hits_of_six, wide, high, 138, first_list_row + 3);
            CHECK(upper_arrow.x == ds_bar.x + 6 && upper_arrow.y == 192 + ds_bar.y + 3);
            const auto lower_arrow = viewer_clan::touch(hits_of_six, wide, high, 138, arrows.bottom - 3);
            CHECK(lower_arrow.y == 192 + ds_bar.y + 79 - 3);
            CHECK(viewer_clan::touch(hits_of_six, wide, high, 125, first_list_row + 3).x < 240);
        }
    }
}

// The longest name of a set is 85 columns wide ("Paper-Rock-Scissors"). It is whole beside the bar.
static void test_longest_name_beside_the_bar() {
    constexpr int longest_name = 87; // with its outline
    for (const Language language : languages) {
        Layout hits;
        const Canvas canvas = draw_sets(set_list(language, 6, 2, longest_name), 6, 2, hits);
        const Extent names = extent_of(canvas, letter, left_card);
        CHECK(names.count == rows_in_view * longest_name * 9 && names.right < 131);
    }
}

// The chosen row's round mark begins one column earlier. Its name stays in its place, and no row changes its height,
// whatever the width of the names.
static void test_cursor_moves_nothing_beside_the_sets() {
    const auto is_mark_or_ground = [](uint32_t pixel) {
        return pixel == ground || pixel == cursor || pixel == round_mark;
    };
    for (const Language language : languages) {
        for (int name_columns = 30; name_columns < 60; ++name_columns) {
            Layout hits;
            const Canvas before = draw_sets(set_list(language, 6, 1, name_columns), 6, 1, hits);
            const Canvas after = draw_sets(set_list(language, 6, 2, name_columns), 6, 2, hits);
            for (size_t i = 0; i < before.size(); ++i) {
                CHECK(before[i] == after[i] || (is_mark_or_ground(before[i]) && is_mark_or_ground(after[i])));
            }
        }
    }
}

static Canvas draw_choices(Language language, int count, int chosen, Layout& hits, const pages::Places& places,
                           int name_columns = 60) {
    static const viewer_law::Assets assets = test_assets();
    const auto& unit = empty_unit();
    const Screens screens = set_list(language, count, chosen, name_columns);
    viewer_ability_info::Page page;
    page.kind = viewer_ability_info::Page::reaction;
    page.count = count;
    page.visible = rows_in_view;
    page.row = chosen;
    Canvas canvas(wide * high, 0);
    const DrawData data{&assets};
    pages::choices(canvas, hits, data, unit, screens.lower.data(), page, screens.at, places, true);
    return canvas;
}

static void test_bar_beside_the_choices() {
    pages::Places places;
    places.list = {111, 114, 271, 100};
    for (const Language language : languages) {
        Layout hits_of_five, hits_of_six;
        const Canvas five = draw_choices(language, 5, 1, hits_of_five, places);
        const Canvas six = draw_choices(language, 6, 1, hits_of_six, places);
        CHECK(extent_of(five, arrow_colour).count == 0 && extent_of(five, blue.thumb).count == 0);

        const Extent arrows = extent_of(six, arrow_colour), thumb = extent_of(six, blue.thumb);
        CHECK(arrows.count == 2 * 54 && arrows.left == 367 && arrows.right == 378);
        CHECK(arrows.top == 136 && arrows.bottom == 208);
        CHECK(thumb.left == 369 && thumb.right == 376 && thumb.top == 144);

        const Extent names = extent_of(five, letter), same_names = extent_of(six, letter);
        CHECK(names.left == same_names.left && names.right == same_names.right && names.count == same_names.count);
        const Extent bars = extent_of(five, ap_bar), moved_bars = extent_of(six, ap_bar);
        CHECK(moved_bars.right == bars.right - columns_for_bar && moved_bars.count == bars.count);
        CHECK(extent_of(six, cursor).right < arrows.left - 1);

        const auto lower_arrow = viewer_clan::touch(hits_of_six, wide, high, 373, 205);
        const Rect ds_bar = list_columns(language).bar;
        CHECK(lower_arrow.x == ds_bar.x + 6 && lower_arrow.y == 192 + ds_bar.y + 79 - 3);
    }
}

// The longest name is 99 columns wide with its outline ("Intensification magique"). It is in one piece.
static void test_longest_name_of_the_choices() {
    constexpr int longest_name = 99;
    pages::Places places;
    places.list = {111, 114, 271, 100};
    for (const Language language : languages) {
        Layout hits;
        const Canvas canvas = draw_choices(language, 6, 2, hits, places, longest_name);
        const Extent names = extent_of(canvas, letter);
        CHECK(names.count == rows_in_view * longest_name * 9 && names.right - names.left + 1 == longest_name);
        CHECK(extent_of(canvas, ap_bar).count == rows_in_view * 64 * 8);
    }
}

// A name and a job of any width are in our own letters, whole. Nothing of the DS page's header is copied.
static void test_long_names_are_whole() {
    constexpr uint32_t plate = 0x003051, ds_name = 0xcbe3db;
    struct Names {
        const char *unit, *job;
    };
    const Names all_names[] = {{"Smoldering Incubus the Elder", "Chocobo Knight"},
                               {"S\xE9leb la Noctambule", "Ma\xEEtre-chocobo"},
                               {"Guardi\xE1n del tesoro perdido", "Chocojinete marr\xF3n"},
                               {"Al", "Ninja"}};
    viewer_law::Assets assets = test_assets();
    assets.font = outlined_letters();
    const viewer_clan::DrawData data{&assets};
    for (const auto& names : all_names) {
        viewer_fitting_room::Tracker unit;
        unit.unit.unit_number = 88;
        std::snprintf(unit.name, sizeof unit.name, "%s", names.unit);
        std::snprintf(unit.job_name, sizeof unit.job_name, "%s", names.job);
        Screens screens = set_list(Language::english, 5, 1, 20);
        Screens::fill(screens.upper, {18, 0, 100, 28}, ds_name);
        Layout hits;
        const Canvas canvas = draw_sets(screens, 5, 1, hits, assets, unit);
        CHECK(extent_of(canvas, ds_name).count == 0);

        const int x = extent_of(canvas, plate).left + 4, room = 272 - x;
        const std::string numbered = std::string("88 ") + names.unit;
        const bool is_one_line = std::string(names.job) == "Ninja";
        const auto steps = viewer_jobs_cards::accept::name_steps(data, numbered, room);
        check_whole_letters(canvas, assets.font, numbered, x, is_one_line ? 9 : 6, letter, &steps);
        check_whole_letters(canvas, assets.font, names.job, is_one_line ? x + 57 : x, is_one_line ? 9 : 18, letter);
    }
}

int main() {
    test_long_names_are_whole();
    test_bar_beside_the_sets();
    test_longest_name_beside_the_bar();
    test_cursor_moves_nothing_beside_the_sets();
    test_bar_beside_the_choices();
    test_longest_name_of_the_choices();
    std::puts("Ability scroll bar passed");
}
