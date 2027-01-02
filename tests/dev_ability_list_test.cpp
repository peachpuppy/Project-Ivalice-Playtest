// The list of a set's abilities on the right-hand card: the two columns of the DS become one, each name with its mark
// beside it.
#include "dev_ability_cards.hpp"

#include <cstdio>
#include <cstdlib>
#include <utility>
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

// ---- Low letters: their tails reach into the half of the cell that holds the sign or the bar -------------------------

constexpr uint32_t star = 0xf3db71, star_edge = 0x182882, bar = 0x28b292;

// The last strokes of a name as the font has them: the row before the last, the last row, and the row below the line.
struct LowLetter {
    const char* rows[3];
};
constexpr LowLetter low_letters[] = {
    {{"..###", "....#", "..##."}}, // g
    {{"..###", "....#", "....#"}}, // q
    {{".###.", ".#...", ".#..."}}, // p
    {{"...#.", "..#..", ".#..."}}, // y
    {{"..#..", "..#..", ".#..."}}, // j
    {{".###.", "..#..", ".##.."}}, // the cedilla
};

// Draws a word that ends in this low letter, with the dark line the game puts around every stroke.
static void add_low_letter(Screen& screen, const LowLetter& low, int x, int cell) {
    const int y = top + cell * 2 * line;
    std::vector<std::pair<int, int>> strokes;
    for (int row = 3; row < 10; ++row) {
        strokes.push_back({x - 4, y + row}); // the letter before
    }
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; low.rows[row][column]; ++column) {
            if (low.rows[row][column] == '#') {
                strokes.push_back({x + column, y + 10 + row});
            }
        }
    }
    for (const auto& [stroke_x, stroke_y] : strokes) {
        screen.fill(stroke_x - 1, stroke_y - 1, 3, 3, shadow);
    }
    for (const auto& [stroke_x, stroke_y] : strokes) {
        screen.fill(stroke_x, stroke_y, 1, 1, letter);
    }
}

// The sign lies over the name. Its star has a tip of three columns in the row below the line, and five in the next.
static void add_sign(Screen& screen, int column_x, int cell) {
    const int y = top + cell * 2 * line + line, tip_x = column_x + 23;
    screen.fill(tip_x, y, 3, 1, star_edge);
    screen.fill(tip_x + 1, y, 1, 1, star);
    screen.fill(tip_x - 1, y + 1, 5, 1, star);
    screen.fill(column_x + 19, y + 2, 60, 7, star);
}
constexpr int sign_width = 60;

// An AP bar begins one row lower than the star.
static void add_bar(Screen& screen, int column_x, int cell) {
    screen.fill(column_x + 10, top + cell * 2 * line + line + 1, 80, 8, bar);
}

static bool is_same_part(const uint32_t* list, int at_x, int at_y, const Screen& wanted, int x, int y, int w, int h) {
    for (int row = 0; row < h; ++row) {
        for (int column = 0; column < w; ++column) {
            const uint32_t seen = list[(at_y + row) * pitch + at_x + column];
            if (seen != wanted.pixels[static_cast<size_t>((y + row) * pitch + x + column)]) {
                return false;
            }
        }
    }
    return true;
}

// Wherever the tail stands, over the star's tip or beside it: the name is whole, the sign is whole, both on one line.
static void test_low_letters_beside_the_sign_and_the_bar() {
    constexpr int word_width = 12, part_rows = line + tail_rows;
    for (const LowLetter& low : low_letters) {
        for (int x = left_column + 6; x < left_column + 60; ++x) {
            for (const bool has_sign : {true, false}) {
                Screen name_alone, mark_alone, screen;
                add_low_letter(name_alone, low, x, 0);
                add_low_letter(screen, low, x, 0);
                for (Screen* one : {&mark_alone, &screen}) {
                    has_sign ? add_sign(*one, left_column, 0) : add_bar(*one, left_column, 0);
                }
                std::vector<uint32_t> memory;
                const uint32_t* list = compose(screen.pixels.data(), memory);
                CHECK(list == memory.data());
                CHECK(is_same_part(list, name_x - 1, top, name_alone, x - 6, top, word_width, part_rows));
                const int width = has_sign ? sign_width : 80;
                const int mark_x = left_column + (has_sign ? 19 : 10);
                CHECK(is_same_part(list, marks_end_x - width, top, mark_alone, mark_x, top + line, width, line));
                const int marks = has_sign ? count_of(mark_alone.pixels.data(), top, 24, star) : 80 * 8;
                CHECK(count_of(list, top, height - top, has_sign ? star : bar) == marks);
            }
        }
    }
}

// Every ability of a page has its own line, whatever their number, also when all names have low letters.
static void test_one_line_for_each_ability() {
    const LowLetter& low = low_letters[2];
    for (int count = 1; count <= abilities_on_a_page; ++count) {
        Screen screen, tail;
        for (int i = 0; i < count; ++i) {
            const int x = i % 2 ? right_column : left_column;
            add_low_letter(screen, low, x + 24, i / 2);
            add_sign(screen, x, i / 2);
        }
        add_low_letter(tail, low, left_column + 24, 0);
        std::vector<uint32_t> memory;
        const uint32_t* list = compose(screen.pixels.data(), memory);
        CHECK(list == memory.data());
        for (int i = 0; i < count; ++i) {
            CHECK(is_same_part(list, name_x - 1, top + i * line_height + 2, tail, left_column + 18, top + 2, 12, 12));
        }
    }
}

// While the page comes or goes its colours are darker. Letter and sign are told apart all the same.
static void test_low_letter_in_a_fade() {
    Screen screen;
    add_low_letter(screen, low_letters[0], left_column + 22, 0);
    add_sign(screen, left_column, 0);
    std::vector<uint32_t> bright_memory, dark_memory;
    const uint32_t* bright = compose(screen.pixels.data(), bright_memory);
    const auto darker = [](uint32_t pixel) { return pixel >> 1 & 0x7f7f7fu; };
    Screen dark = screen;
    std::transform(dark.pixels.begin(), dark.pixels.end(), dark.pixels.begin(), darker);
    const uint32_t* list = compose(dark.pixels.data(), dark_memory);
    CHECK(list == dark_memory.data());
    for (int i = top * pitch; i < height * pitch; ++i) {
        CHECK(list[i] == darker(bright[i]));
    }
}

int main() {
    test_low_letters_beside_the_sign_and_the_bar();
    test_one_line_for_each_ability();
    test_low_letter_in_a_fade();
    test_accent_stays_with_its_letter();
    test_accent_of_the_first_names();
    test_card_shows_the_accents_of_the_first_name();
    std::puts("Ability list passed");
}
