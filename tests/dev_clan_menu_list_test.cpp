// The Clan Menu opens without an empty panel, its list slides in and out with its words, and its pages dissolve.
#include "dev_clan_transition.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace viewer_clan;

static void check(bool ok, int line) {
    if (ok) return;
    std::fprintf(stderr, "Clan menu list check failed at line %d\n", line);
    std::exit(1);
}
#define CHECK(x) check((x), __LINE__)

constexpr uint32_t rim_colour = 0xd38e45;
constexpr uint32_t outline_colour = 0x382814;
constexpr uint32_t ink_colour = 0x381818;
constexpr uint32_t card_ground = 0xe8cc90;
constexpr int french_list_width = 112;
constexpr int french_edge = french_list_width - viewer_clan_list::rim_from_right;

// Game memory with one open part and, behind it, the window of its list.
struct GameMemory {
    static constexpr uint32_t base = 0x02000000u;
    static constexpr uint32_t part = 0x021e8240u;
    static constexpr uint32_t window_header = 0x021ddc70u;
    std::vector<uint8_t> bytes = std::vector<uint8_t>(4 * 1024 * 1024);

    void write16(uint32_t address, int value) {
        bytes[address - base] = static_cast<uint8_t>(value);
        bytes[address - base + 1] = static_cast<uint8_t>(value >> 8);
    }
    void write32(uint32_t address, uint32_t value) {
        write16(address, static_cast<int>(value & 0xffff));
        write16(address + 2, static_cast<int>(value >> 16));
    }
    void open_list(int x, int list_width, int place_in_parts = 5) {
        const uint32_t parts = viewer_parts::list;
        write32(viewer_parts::list_count, 1);
        write32(parts + 4 * static_cast<uint32_t>(place_in_parts), part);
        write32(part, viewer_clan_list::list_part_kind);
        write32(part + 0x78, 7);
        write32(part - viewer_parts::header_size + viewer_parts::header_next, window_header);
        write16(window_header, viewer_parts::used_piece_mark);

        const uint32_t window = window_header + viewer_parts::header_size;
        write16(window + viewer_parts::window_x, x);
        write16(window + viewer_parts::window_y, viewer_clan_list::list_y);
        write16(window + viewer_parts::window_width, list_width);
        write16(window + viewer_parts::window_height, viewer_clan_list::list_height);
    }
    // The player has chosen a page: the list's part is no longer up, but its window still moves to the left.
    void move_list_out(int x, int list_width) {
        open_list(x, list_width);
        write32(part + viewer_parts::part_state, 3);
    }
    // The part stays in the list for a few pictures more, without a window.
    void take_window_away() {
        write32(part + viewer_parts::part_state, 0x83);
        write32(part - viewer_parts::header_size + viewer_parts::header_next, 0);
    }
    void close_list() {
        for (uint32_t i = 0; i < viewer_parts::places; ++i) write32(viewer_parts::list + 4 * i, 0);
    }
    void open_unknown_page() {
        constexpr uint32_t unknown_kind = 0x02100000u, standing = 7;
        close_list();
        write32(viewer_parts::list, part);
        write32(part, unknown_kind);
        write32(part + viewer_parts::part_state, standing);
    }
    viewer_clan_list::Ram ram() const { return {bytes.data()}; }
};

// The two DS screens of the Clan Menu; the list stands `x` columns from its place at rest.
struct Screens {
    std::vector<uint32_t> upper = std::vector<uint32_t>(256 * 192);
    std::vector<uint32_t> lower = std::vector<uint32_t>(256 * 192, 0xb9874f);

    void lower_pixel(int x, int y, uint32_t colour) {
        if (x >= 0) lower[static_cast<size_t>(y * 256 + x)] = colour;
    }
    Screens() {
        // The marks by which the clan's figures on the upper screen are known.
        upper[42 * 256 + 123] = 0xc3d392;
        upper[21 * 256 + 226] = 0xd3c379;
        upper[21 * 256 + 62] = 0x189279;
        upper[164] = 0x283830;
        draw_parchment();
    }
    void draw_parchment() {
        std::fill(lower.begin(), lower.end(), 0xb9874f);
        lower_pixel(124, 0, 0xe7ae5d);
        lower_pixel(208, 0, 0x9e6d34);
        lower_pixel(145, 20, 0xd7964d);
        lower_pixel(187, 21, 0xc7863c);
        lower_pixel(254, 36, 0x6d3c14);
    }
    void draw_list(int x) {
        draw_parchment();
        for (int y = viewer_clan_list::list_y; y < viewer_clan_list::list_y + viewer_clan_list::list_height; ++y) {
            for (int column = 0; column < french_edge; ++column) lower_pixel(column + x, y, 0xaa5134);
            lower_pixel(french_edge + x, y, rim_colour);
            lower_pixel(french_edge + 1 + x, y, outline_colour);
        }
        // Both marks are wider than one column, so the list looks finished one column before its place.
        for (const int column : {0, 1}) {
            lower_pixel(6 + column + x, 45, 0x551c1c);
            lower_pixel(9 + column + x, 62, 0xffffa6); // the chosen command's mark
        }
        lower_pixel(100 + x, 70, ink_colour); // the last letter of a command
    }
    // The marks by which the Quest Report is known.
    void draw_report() {
        draw_parchment();
        for (int x = 16; x <= 240; x += 16) {
            lower_pixel(x, 139, 0x862c1c);
            lower_pixel(x, 152, 0x9e3c2c);
        }
        for (int x = 7; x < 30; ++x) lower_pixel(x, 145, 0x3c1c1c);
    }
};

static uint32_t page_pixel(const viewer_clan_transition::State& state, int x, int y) {
    return state.canvas[static_cast<size_t>(y * width + x)];
}
static int panel_columns(const viewer_clan_transition::State& state) {
    int columns = 0;
    for (int x = 9; x < 111; ++x) columns += page_pixel(state, x, 100) == home_list_ground;
    return columns;
}

// One picture: memory is already one picture ahead of the screens, as in the game.
static void show(viewer_clan_transition::State& state, Screens& screens, GameMemory& memory) {
    const DrawData french{};
    state.update(screens.upper.data(), screens.lower.data(), nullptr, 256, true, nullptr, french, memory.ram());
}

// The place comes from the window behind the part, whichever of the 28 places the part has.
static void check_reading() {
    GameMemory memory;
    CHECK(!viewer_clan_list::read({}).open);
    CHECK(!viewer_clan_list::read(memory.ram()).open);

    for (const int place_in_parts : {0, 5, 27}) {
        memory.close_list();
        memory.open_list(-49, french_list_width, place_in_parts);
        const viewer_clan_list::Place place = viewer_clan_list::read(memory.ram());
        CHECK(place.open && place.x == -49 && place.rest_edge() == french_edge && place.on_screen());
    }
    memory.open_list(-french_list_width - 1, french_list_width);
    CHECK(viewer_clan_list::read(memory.ram()).open && !viewer_clan_list::read(memory.ram()).on_screen());

    // Something else behind the part is no list.
    memory.open_list(-49, 200);
    CHECK(!viewer_clan_list::read(memory.ram()).open);
    memory.open_list(20, french_list_width);
    CHECK(!viewer_clan_list::read(memory.ram()).open);
    memory.open_list(-49, french_list_width);
    memory.write16(GameMemory::window_header, 0x4652);
    CHECK(!viewer_clan_list::read(memory.ram()).open);
}

// The list comes in with its words, in every picture as far as the game has it, and ends where it stands at rest.
static void check_way_in() {
    GameMemory memory;
    Screens screens;
    viewer_clan_transition::State state;

    memory.open_list(-french_list_width - 1, french_list_width);
    show(state, screens, memory);
    CHECK(state.visible && panel_columns(state) == 0);
    CHECK(page_pixel(state, 60, 100) == card_ground);

    int columns_before = 0;
    int drawn_x = -french_list_width - 1;
    for (int memory_x = -97; drawn_x < 0; memory_x = std::min(0, memory_x + 16)) {
        memory.open_list(memory_x, french_list_width);
        show(state, screens, memory); // draws the place that memory had one picture before
        CHECK(state.visible && state.hits.pieces.empty());
        const int columns = panel_columns(state);
        CHECK(columns >= columns_before && columns - columns_before <= 16);
        if (drawn_x > -90) CHECK(page_pixel(state, 105 + drawn_x, 74) == ink_colour);
        columns_before = columns;

        drawn_x = memory_x;
        screens.draw_list(drawn_x);
    }
    const auto last_on_the_way = state.canvas;
    show(state, screens, memory);
    CHECK(!state.hits.pieces.empty()); // at rest it can be touched
    CHECK(page_pixel(state, 105, 74) == ink_colour && panel_columns(state) > columns_before);
    CHECK(page_pixel(state, 200, 100) == last_on_the_way[100 * width + 200]);
}

// The narrow English panel stands three columns inside the card, but goes out behind the card's rim as well.
static void check_narrow_panel_leaves_behind_the_rim() {
    constexpr viewer_layout::Rect panel = home_list_panel(narrow_list_edge);
    constexpr int inside_card = 9;
    std::vector<uint32_t> page(static_cast<size_t>(width * height));
    shell(page);
    for (int y = panel.y; y < panel.y + panel.h; ++y) {
        for (int x = panel.x; x < panel.x + panel.w; ++x) page[y * width + x] = home_list_ground;
    }
    const auto first_panel_column = [](const std::vector<uint32_t>& canvas) {
        int x = 0;
        while (canvas[100 * width + x] != home_list_ground) ++x;
        return x;
    };
    std::vector<uint32_t> moved = page;
    viewer_clan_list::move_list_left(moved, panel, 1);
    CHECK(first_panel_column(moved) == panel.x - 1);
    moved = page;
    viewer_clan_list::move_list_left(moved, panel, 48);
    CHECK(first_panel_column(moved) == inside_card);
}

// The wood around the card does not change when the list is there and its width is known.
static void check_one_paper_for_all_wide_lists() {
    std::vector<uint32_t> sheet(256 * 192);
    for (size_t i = 0; i < sheet.size(); ++i) sheet[i] = static_cast<uint32_t>(i);
    std::vector<uint32_t> before;
    std::vector<uint32_t> after;
    paper(sheet.data(), sheet.data(), before, home_edge(dev_game_language::Language::french));
    paper(sheet.data(), sheet.data(), after, french_edge);
    CHECK(before == after);
    paper(sheet.data(), sheet.data(), after, home_edge(dev_game_language::Language::spanish));
    CHECK(before == after);
    paper(sheet.data(), sheet.data(), after, narrow_list_edge);
    CHECK(before != after);
}

// A page of the menu closes: the menu's figures are back before the list is, and not the old page.
static void check_return_from_a_page() {
    GameMemory memory;
    Screens screens;
    viewer_clan_transition::State state;
    memory.open_list(0, french_list_width);
    screens.draw_list(0);
    show(state, screens, memory);
    show(state, screens, memory);
    const auto menu = state.canvas;

    // The list leaves for a page: the whole menu is held as before.
    screens.draw_list(-40);
    memory.open_list(-40, french_list_width);
    show(state, screens, memory);
    CHECK(state.canvas == menu);

    memory.close_list();
    screens.draw_parchment();
    show(state, screens, memory);
    show(state, screens, memory);
    CHECK(state.canvas == menu);

    memory.open_list(-french_list_width - 1, french_list_width);
    show(state, screens, memory);
    show(state, screens, memory);
    CHECK(state.visible && panel_columns(state) == 0);
}

// How far two pictures are apart: the largest difference in one colour of one pixel.
static int largest_step(const std::vector<uint32_t>& before, const std::vector<uint32_t>& after) {
    int largest = 0;
    for (size_t i = 0; i < after.size(); ++i) {
        for (const int channel : {0, 8, 16}) {
            const int old_value = before[i] >> channel & 255, new_value = after[i] >> channel & 255;
            largest = std::max(largest, std::abs(new_value - old_value));
        }
    }
    return largest;
}

// The player chooses a page. As on the DS the list goes out to the left with its words (measured: 16 columns a picture,
// Quest List, run clR 3353 to 3358), the clan's figures stay alone, and then the page dissolves in.
static void test_list_slides_out_before_a_page_dissolves_in() {
    GameMemory memory;
    Screens screens;
    viewer_clan_transition::State state;
    memory.open_list(0, french_list_width);
    screens.draw_list(0);
    show(state, screens, memory);
    show(state, screens, memory);

    int columns_before = panel_columns(state);
    for (int x = -16; x > -french_list_width; x -= 16) {
        memory.move_list_out(x, french_list_width);
        show(state, screens, memory); // memory is one picture ahead of the screens
        screens.draw_list(x);
        const int columns = panel_columns(state);
        CHECK(columns <= columns_before && columns_before - columns <= 16);
        columns_before = columns;
    }
    memory.take_window_away();
    show(state, screens, memory);
    screens.draw_parchment();
    show(state, screens, memory);
    CHECK(state.visible && panel_columns(state) == 0);

    screens.draw_report();
    std::vector<uint32_t> before = state.canvas;
    for (int picture = 1; picture <= viewer_pages::Dissolve::pictures; ++picture) {
        show(state, screens, memory);
        CHECK(largest_step(before, state.canvas) <= 256 / viewer_pages::Dissolve::pictures);
        CHECK(state.hits.pieces.empty() == (picture < viewer_pages::Dissolve::pictures));
        before = state.canvas;
    }
    show(state, screens, memory);
    CHECK(state.canvas == before);
}

// The player chooses a page that we do not know. Both DS screens are asked for, and not the empty menu for as long as the
// page is open.
static void test_unknown_page_after_the_list_has_left() {
    constexpr int longest_look = 100;
    GameMemory memory;
    Screens screens;
    viewer_clan_transition::State state;
    memory.open_list(0, french_list_width);
    screens.draw_list(0);
    show(state, screens, memory);
    show(state, screens, memory);
    memory.move_list_out(-16, french_list_width);
    show(state, screens, memory);
    memory.take_window_away();
    screens.draw_list(-16);
    show(state, screens, memory);

    screens.draw_parchment();
    for (int picture = 0; picture < longest_look; ++picture) {
        show(state, screens, memory);
        CHECK(state.visible && !state.native_pair); // nothing but the paper: ours, however long it lasts
    }
    memory.open_unknown_page();
    show(state, screens, memory);
    for (int picture = 0; picture < longest_look; ++picture) {
        show(state, screens, memory);
        CHECK(state.native_pair);
    }
}

// B in the middle of the dissolve: the menu comes back from the mixed picture, and nothing of the page stays.
static void test_quick_return_leaves_no_mixed_picture() {
    GameMemory memory;
    Screens screens;
    viewer_clan_transition::State state;
    memory.open_list(0, french_list_width);
    screens.draw_list(0);
    show(state, screens, memory);
    show(state, screens, memory);
    const auto menu = state.canvas;

    memory.close_list();
    screens.draw_report();
    for (int picture = 0; picture < 4; ++picture) show(state, screens, memory);
    CHECK(state.canvas != menu);

    memory.open_list(0, french_list_width);
    screens.draw_list(0);
    for (int picture = 0; picture < viewer_pages::Dissolve::pictures + 1; ++picture) show(state, screens, memory);
    CHECK(state.canvas == menu && !state.hits.pieces.empty());
}

int main() {
    check_reading();
    check_way_in();
    check_one_paper_for_all_wide_lists();
    check_narrow_panel_leaves_behind_the_rim();
    check_return_from_a_page();
    test_list_slides_out_before_a_page_dissolves_in();
    test_unknown_page_after_the_list_has_left();
    test_quick_return_leaves_no_mixed_picture();
    std::puts("dev_clan_menu_list: PASS");
}
