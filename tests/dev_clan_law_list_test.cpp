// Laws and Clan Privileges have their wide page for any number of entries, from the first picture the page stands.
// With more than six entries the DS list is wider, begins further left and has a scroll bar.
#include "dev_clan_transition.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace viewer_clan;

static void check(bool ok, int line) {
    if (ok) return;
    std::fprintf(stderr, "Clan law list check failed at line %d\n", line);
    std::exit(1);
}
#define CHECK(x) check((x), __LINE__)

constexpr uint32_t list_ground = 0xae5538, chosen_ground = 0xff7d4d;
constexpr uint32_t letter = 0xdfd7cf, letter_outline = 0x3c1c1c, chosen_letter = 0xffcf6d;
constexpr uint32_t sign_blue = 0x24a6e7; // the sign of ice
constexpr uint32_t arrow = 0xf7961c, thumb = 0xffae24, track = 0x552424;

constexpr int first_row_y = 7, row_height = 16;
constexpr int text_x = 12, text_y = 120, text_columns = 43;
constexpr int wide_list_x = 17, wide_name_x = 27, wide_list_y = 73;
constexpr int wide_bar_from_right = 15, wide_text_from_right = 7, wide_text_y = 98; // from the card's right side

// The list's window as measured: five entries, twenty-one, and twenty-one with the longer Spanish names.
constexpr viewer_layout::Rect short_box{44, 3, 168, 104}, long_box{39, 3, 178, 104}, spanish_box{31, 3, 194, 104};
constexpr int longest_name = 131, longest_spanish_name = 162;

// Game memory with the page's part, the list's part and, behind that, the list's window.
struct GameMemory {
    static constexpr uint32_t base = 0x02000000u;
    static constexpr uint32_t page_part = 0x021e3000u, list_part = 0x021e8240u, window_header = 0x021dee10u;
    std::vector<uint8_t> bytes = std::vector<uint8_t>(4 * 1024 * 1024);

    void write16(uint32_t address, int value) {
        bytes[address - base] = static_cast<uint8_t>(value);
        bytes[address - base + 1] = static_cast<uint8_t>(value >> 8);
    }
    void write32(uint32_t address, uint32_t value) {
        write16(address, static_cast<int>(value & 0xffff));
        write16(address + 2, static_cast<int>(value >> 16));
    }
    void open_page(int entries, viewer_layout::Rect box) {
        write32(viewer_parts::list_count, 2);
        write32(viewer_parts::list + 4, page_part);
        write32(viewer_parts::list + 8, list_part);
        write32(page_part, viewer_law_list::page_part_kind);
        write32(page_part + viewer_parts::part_state, 7);
        set_step(viewer_law_list::page_stands);
        bytes[page_part + viewer_law_list::entry_count - base] = static_cast<uint8_t>(entries);

        write32(list_part, viewer_law_list::list_part_kind);
        write32(list_part + viewer_parts::part_state, 7);
        write32(list_part - viewer_parts::header_size + viewer_parts::header_next, window_header);
        write16(window_header, viewer_parts::used_piece_mark);
        const uint32_t window = window_header + viewer_parts::header_size;
        write16(window + viewer_parts::window_x, box.x);
        write16(window + viewer_parts::window_y, box.y);
        write16(window + viewer_parts::window_width, box.w);
        write16(window + viewer_parts::window_height, box.h);
    }
    void set_step(uint32_t step) { write32(page_part + viewer_law_list::page_step, step); }
    viewer_law_list::Ram ram() const { return {bytes.data()}; }
};

// The two DS screens of the page, with `marked_row` chosen. Each name has its own length; each second one has a sign.
struct Screens {
    std::vector<uint32_t> upper = std::vector<uint32_t>(256 * 192);
    std::vector<uint32_t> lower = std::vector<uint32_t>(256 * 192, 0xb9874f);

    void fill(int x, int y, int columns, int rows, uint32_t colour) {
        for (int row = y; row < y + rows; ++row) {
            std::fill_n(lower.begin() + row * 256 + x, columns, colour);
        }
    }
    int longest;
    int name_columns(int row) const { return longest - 17 * row; }
    static bool has_sign(int row) { return row % 2 == 0; }

    static int rows_shown(int entries) { return std::min(entries, viewer_law_list::rows_in_view); }

    Screens(viewer_layout::Rect box, int entries, int marked_row)
        : longest(box.x == spanish_box.x ? longest_spanish_name : longest_name) {
        // The marks by which the clan's figures on the upper screen are known.
        upper[42 * 256 + 123] = 0xc3d392;
        upper[21 * 256 + 226] = 0xd3c379;
        upper[21 * 256 + 62] = 0x189279;
        upper[164] = 0x283830;

        fill(box.x, box.y, box.w, box.h, letter_outline); // the rim
        fill(box.x + 2, box.y + 2, box.w - 4, box.h - 4, list_ground);
        fill(4, 112, 248, 56, list_ground);
        fill(text_x, text_y, 20, 9, letter); // "100": one empty column after the 1
        fill(text_x + 21, text_y, 9, 9, letter);
        fill(text_x + 33, text_y - law_sign_overhang, 10, 13, sign_blue);
        for (int row = 0; row < rows_shown(entries); ++row) {
            const int y = first_row_y + row * row_height;
            const bool is_marked = row == marked_row;
            fill(box.x + 6, y + 5, 6, 6, is_marked ? chosen_letter : letter_outline);
            if (is_marked) fill(box.x + 14, y + 3, longest + 2, 11, chosen_ground);
            fill(box.x + 15, y + 3, name_columns(row), 9, is_marked ? chosen_letter : letter);
            if (has_sign(row)) fill(box.x + 15, y + 1, 10, 13, sign_blue);
        }
        if (entries > viewer_law_list::rows_in_view) {
            const int bar_x = box.x + box.w - 13;
            fill(bar_x, 7, 12, 7, arrow);
            fill(bar_x + 2, 16, 8, 22, thumb);
            fill(bar_x + 2, 38, 8, 56, track);
            fill(bar_x, 97, 12, 7, arrow);
        }
    }
};

struct Case {
    int entries;
    viewer_layout::Rect box;
    int card_right; // the first column after our list's card
};
constexpr Case all_cases[] = {{5, short_box, 178}, {6, short_box, 178}, {7, long_box, 190},
                              {21, long_box, 190}, {100, long_box, 190}, {21, spanish_box, 206}};

static uint32_t page_pixel(const viewer_clan_transition::State& state, int x, int y) {
    return state.canvas[static_cast<size_t>(y * width + x)];
}
static void show(viewer_clan_transition::State& state, const Screens& screens, const GameMemory& memory) {
    state.update(screens.upper.data(), screens.lower.data(), nullptr, 256, true, nullptr, {}, memory.ram());
}

static void check_reading() {
    CHECK(!viewer_law_list::read({}).open);
    GameMemory memory;
    CHECK(!viewer_law_list::read(memory.ram()).open);
    for (const Case& test : all_cases) {
        memory.open_page(test.entries, test.box);
        const viewer_law_list::LawList list = viewer_law_list::read(memory.ram());
        CHECK(list.open && list.entries == test.entries && list.box.x == test.box.x && list.box.w == test.box.w);
        CHECK(list.has_bar() == (test.entries > 6));
    }
    for (const uint32_t other_step : {0u, 5u}) { // its windows open, or close after B
        memory.set_step(other_step);
        CHECK(!viewer_law_list::read(memory.ram()).open);
    }
}

// Numbers that no list has. The page used to be drawn from them, outside of both pictures or without an end.
static void test_impossible_window_is_no_list() {
    constexpr viewer_layout::Rect impossible[] = {
        {-5, 3, 168, 104}, {44, -3, 168, 104}, {44, 3, 0, 104},    {44, 3, 20, 104},     {44, 3, -168, 104},
        {44, 3, 168, 0},   {200, 3, 168, 104}, {44, 150, 168, 104}, {44, 3, 32767, 104}, {32767, 32767, 32767, 32767},
    };
    for (const viewer_layout::Rect& box : impossible) {
        GameMemory memory;
        memory.open_page(21, box);
        CHECK(!viewer_law_list::read(memory.ram()).open);
    }
}

// Every pixel of the names, signs and marks is on our page, in the row of the same number.
static void check_rows(const viewer_clan_transition::State& state, const Screens& screens, const Case& test) {
    for (int row = 0; row < Screens::rows_shown(test.entries); ++row) {
        for (int y = 0; y < row_height; ++y) {
            for (int x = 0; x < 10 + screens.name_columns(row); ++x) {
                const int ds_x = test.box.x + 5 + x, ds_y = first_row_y + row * row_height + y;
                const uint32_t expected = screens.lower[static_cast<size_t>(ds_y * 256 + ds_x)];
                if (ledger_ground(expected)) continue;
                CHECK(page_pixel(state, wide_list_x + x, wide_list_y + row * row_height + y) == expected);
            }
        }
    }
}

static void check_bar(const viewer_clan_transition::State& state, const Case& test) {
    int bar_pixels = 0;
    for (int y = wide_list_y; y < wide_list_y + viewer_law_list::bar_rows; ++y) {
        for (int x = 0; x < viewer_law_list::bar_columns; ++x) {
            const uint32_t pixel = page_pixel(state, test.card_right - wide_bar_from_right + x, y);
            bar_pixels += viewer_law_list::is_bar_pixel(pixel);
        }
    }
    constexpr int whole_bar = 2 * 12 * 7 + 8 * (22 + 56);
    CHECK(bar_pixels == (test.entries > 6 ? whole_bar : 0));
}

// The words below keep their own gaps, and the sign of an element stands between them.
static void check_description(const viewer_clan_transition::State& state, const Screens& screens, int text_left,
                              int text_top) {
    for (int y = -law_sign_overhang; y < 11; ++y) {
        for (int x = 0; x < text_columns; ++x) {
            const uint32_t expected = screens.lower[static_cast<size_t>((text_y + y) * 256 + text_x + x)];
            const uint32_t shown = page_pixel(state, text_left + x, text_top + y);
            CHECK(ledger_ground(expected) ? shown != letter && shown != sign_blue : shown == expected);
        }
    }
}

static void test_page_is_whole_for_any_number_of_entries() {
    for (const Case& test : all_cases) {
        for (const int marked_row : {0, 3, 5}) {
            if (marked_row >= test.entries) continue;
            const Screens screens(test.box, test.entries, marked_row);
            GameMemory memory;
            memory.open_page(test.entries, test.box);

            viewer_clan_transition::State state;
            show(state, screens, memory); // the screens are one picture behind the memory
            show(state, screens, memory);
            CHECK(state.visible && !state.hits.pieces.empty());
            check_rows(state, screens, test);
            check_bar(state, test);
            // A name that is too long for one line takes two, further down, and the description follows it.
            constexpr int text_right = 369, second_line_down = 30;
            const int description_x = test.card_right + wide_text_from_right;
            const bool is_long = screens.name_columns(marked_row) > text_right - description_x;
            check_description(state, screens, description_x, wide_text_y + (is_long ? second_line_down : 0));

            // A touch on a name reaches the DS where that name is.
            const viewer_layout::Point touched = touch(state.hits, width, height, wide_name_x + 4, wide_list_y + 8);
            CHECK(touched.x == test.box.x + 15 + 4 && touched.y == 192 + first_row_y + 8);
        }
    }
}

// A line that ends right after a sign takes the sign down with the word it belongs to.
static void test_sign_stays_with_its_word() {
    constexpr int room = 60, sign_columns = 10;
    std::vector<uint32_t> lower(256 * 192, list_ground);
    const auto fill = [&](int x, int y, int columns, int rows, uint32_t colour) {
        for (int row = y; row < y + rows; ++row) std::fill_n(lower.begin() + row * 256 + x, columns, colour);
    };
    fill(text_x, text_y, 40, 9, letter);
    fill(text_x + 43, text_y - law_sign_overhang, sign_columns, 13, sign_blue);
    fill(text_x + 56, text_y, 20, 9, letter);

    std::vector<uint32_t> canvas(static_cast<size_t>(width * height));
    constexpr int x = 100, y = 50;
    ledger_description(lower.data(), {8, 117, 241, 46}, law_line_pitch, x, y, room, canvas, law_ink, law_sign_overhang);
    const auto at = [&](int column, int row) { return canvas[static_cast<size_t>(row * width + column)]; };
    CHECK(at(x + 43, y) == 0);
    CHECK(at(x, y + law_line_pitch) == sign_blue);
    CHECK(at(x + sign_columns + word_space, y + law_line_pitch) == letter);
}

int main() {
    test_sign_stays_with_its_word();
    check_reading();
    test_impossible_window_is_no_list();
    test_page_is_whole_for_any_number_of_entries();
    std::puts("Clan law list passed");
}
