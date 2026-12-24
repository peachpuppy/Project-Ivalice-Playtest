// The list of a set's abilities on the right-hand card: the two columns of the DS become one, each name with its mark
// beside it.
#include "dev_ability_cards.hpp"

#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace viewer_ability_list;

#define CHECK(condition)                                                          \
    do {                                                                          \
        if (!(condition)) {                                                       \
            std::fprintf(stderr, "Ability list check failed at line %d\n", __LINE__); \
            std::exit(1);                                                         \
        }                                                                         \
    } while (false)

constexpr uint32_t page = 0x1882cb, page_edge = 0x146d86, beside_page = 0x08b2b2;
constexpr uint32_t letter = 0xcbe3db, shadow = 0x182038, mark = 0xffae24;
constexpr int left_column = 18, right_column = 146, mark_from_column = 20, mark_width = 60;

struct Screen {
    std::vector<uint32_t> pixels = std::vector<uint32_t>(pitch * height, page);

    Screen() {
        for (int y = 0; y < height; ++y) {
            fill(0, y, 14, 1, beside_page);
            fill(14, y, 1, 1, page_edge);
            fill(255, y, 1, 1, page_edge);
        }
    }

    void fill(int x, int y, int w, int h, uint32_t color) {
        for (int row = y; row < y + h; ++row) {
            std::fill_n(pixels.begin() + row * pitch + x, w, color);
        }
    }

    // A name of 40 columns and its mark, as far apart as in the game.
    void add_ability(int column_x, int cell) {
        const int y = top + cell * 2 * line;
        fill(column_x, y + 2, 40, 8, letter);
        fill(column_x + mark_from_column, y + line + 1, mark_width, 7, mark);
    }

    // The accent of the first letter, as measured on "Étourdir": three pixels above the cell, more of it inside.
    void add_accent(int column_x, int cell) {
        const int y = top + cell * 2 * line;
        fill(column_x, y - 1, 3, 1, shadow);
        fill(column_x - 1, y, 4, 2, shadow);
    }
};

static int count_of(const uint32_t* pixels, int first_row, int rows, uint32_t color) {
    int count = 0;
    for (int i = first_row * pitch; i < (first_row + rows) * pitch; ++i) {
        count += (pixels[i] & 0xffffffu) == color;
    }
    return count;
}

// An accent belongs to its own letter and leaves nothing beside the mark of the ability above it.
static void test_accent_stays_with_its_letter() {
    Screen screen;
    screen.add_ability(left_column, 0);
    screen.add_ability(right_column, 0);
    screen.add_ability(left_column, 1);
    screen.add_ability(right_column, 1);
    screen.add_accent(right_column, 1);

    std::vector<uint32_t> memory;
    const uint32_t* list = compose(screen.pixels.data(), memory);
    CHECK(list == memory.data());

    constexpr int row_height = 16, second_row = top + row_height, fourth_row = top + 3 * row_height;
    CHECK(count_of(list, second_row, row_height, shadow) == 0);
    CHECK(count_of(list, fourth_row - 1, 1, shadow) == 3);
    CHECK(count_of(list, fourth_row, row_height, shadow) == 8);
    for (int row = 0; row < 4; ++row) {
        CHECK(count_of(list, top + row * row_height, row_height, mark) == mark_width * 7);
    }
}

// The accents of the first two names stand above the list, in the last row of the page's heading.
static void test_accent_of_the_first_names() {
    constexpr uint32_t heading = 0x083079;
    constexpr int heading_row = top - 1, second_row = top + 16;
    Screen screen;
    screen.fill(left_column, heading_row - 5, 60, 6, heading);
    screen.fill(left_column + 60, heading_row, 3, 1, heading); // the foot of a letter, with nothing right above it
    screen.add_ability(left_column, 0);
    screen.add_ability(right_column, 0);
    screen.add_accent(right_column, 0);

    std::vector<uint32_t> memory;
    const uint32_t* list = compose(screen.pixels.data(), memory);
    CHECK(list == memory.data());
    CHECK(count_of(list, second_row - 1, 1, shadow) == 3);
    CHECK(count_of(list, heading_row, 1, page) == 240);

    // The heading's letters stand right above the accent, as in French.
    Screen first_name;
    first_name.fill(left_column - 1, heading_row - 5, 3, 5, heading);
    first_name.add_ability(left_column, 0);
    first_name.add_accent(left_column, 0);
    list = compose(first_name.pixels.data(), memory);
    CHECK(list == memory.data());
    CHECK(count_of(list, heading_row, 1, shadow) == 3);
}

// The card draws the list from the row of those accents on, and the game's own list only below its heading.
static void test_card_shows_the_accents_of_the_first_name() {
    using namespace viewer_ability_cards;
    constexpr int wide_x = 160, accent_y = 87;
    Screen screen;
    screen.add_ability(left_column, 0);
    screen.add_accent(left_column, 0);
    std::vector<uint32_t> memory;
    const uint32_t* list = compose(screen.pixels.data(), memory);
    CHECK(list == memory.data());

    for (const bool is_in_one_column : {true, false}) {
        Canvas canvas(viewer_clan::width * viewer_clan::height, 0);
        draw_learned_list(canvas, list, learned_area(list), wide_x, is_in_one_column);
        const auto row = canvas.begin() + accent_y * viewer_clan::width;
        CHECK(std::count(row, row + viewer_clan::width, shadow) == (is_in_one_column ? 3 : 0));
        CHECK(std::count(row + viewer_clan::width, row + 2 * viewer_clan::width, shadow) == 4);
    }
}

int main() {
    test_accent_stays_with_its_letter();
    test_accent_of_the_first_names();
    test_card_shows_the_accents_of_the_first_name();
    std::puts("Ability list passed");
}
