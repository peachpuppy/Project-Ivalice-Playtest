// The two lists of the Bazaar and its question show the game's own heading, marks and words whole.
// All pictures, letters and words here are made up; colours, places and sizes are those of the DS lists.
#include "dev_bazaar_cards.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#define CHECK(condition)                                                         \
    do {                                                                         \
        if (!(condition)) {                                                      \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);         \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

using viewer_layout::Rect;
using Language = dev_game_language::Language;

namespace {

constexpr int page_width = viewer_clan::width;
constexpr int page_height = viewer_clan::height;
constexpr int screen_width = 256;
constexpr int screen_height = 192;
constexpr uint32_t list_background = 0xa24d38;
constexpr uint32_t heading_letter = 0xffefcd;
constexpr uint32_t letter = 0xdfd7cf;
constexpr uint32_t letter_on_page = 0xffefcd;
constexpr uint32_t window_background = 0x963c2c;
constexpr uint32_t paper_letter = 0x573023;
constexpr uint32_t marked_row = 0xff7d4d;

// The three kinds of round mark: a square of 6 x 6, a dot of 8 x 8, and a ring of 16 x 16 around either.
constexpr uint32_t square_corner = 0x652c24, square_edge = 0x4d1c1c, square_middle = 0x5d2c2c;
constexpr uint32_t dot_edge = 0xff4d0c, dot_outer = 0xff9e34, dot_inner = 0xffcf55, dot_middle = 0xffffa6;
constexpr uint32_t ring = 0xffbe3c;

// A picture of the game's lower screen and the page that is drawn from it.
struct Bazaar {
    std::vector<uint32_t> screen = std::vector<uint32_t>(screen_width * screen_height, list_background);
    std::vector<uint32_t> page = std::vector<uint32_t>(page_width * page_height);
    viewer_clan::Layout hits;
    viewer_law::Assets assets;

    void put(int x, int y, uint32_t colour) {
        screen[static_cast<size_t>(y * screen_width + x)] = 0xff000000 | colour;
    }
    uint32_t dot(int x, int y) const {
        return page[static_cast<size_t>(y * page_width + x)];
    }
    void draw_list(bool recipes, int header_y, Rect question = {}) {
        viewer_bazaar::Painter painter{page, hits, &assets};
        viewer_bazaar::draw_empty_card(painter);
        viewer_bazaar::draw_list(painter, {screen.data(), recipes, header_y, question});
    }
    void draw_question(Rect window, int cursor) {
        viewer_bazaar::Painter painter{page, hits, &assets};
        viewer_bazaar::draw_question(painter, screen.data(), window, cursor);
    }
};

// Every letter is 6 columns wide and has a pattern of its own: the bits of its number, two rows high.
viewer_law::Font made_up_font() {
    constexpr uint32_t first_character = 32;
    constexpr uint32_t characters = 96;
    constexpr size_t offsets = 2;
    constexpr size_t bytes_of_glyph = 4 + 4 * 2;
    viewer_law::Font font;
    font.image.assign(offsets + characters * (4 + bytes_of_glyph), 0);
    const auto put32 = [&](size_t place, uint32_t value) {
        for (size_t i = 0; i < 4; ++i) {
            font.image[place + i] = static_cast<uint8_t>(value >> 8 * i);
        }
    };
    for (uint32_t i = 0; i < characters; ++i) {
        const size_t glyph = offsets + characters * 4 + i * bytes_of_glyph;
        put32(offsets + i * 4, static_cast<uint32_t>(glyph));
        font.image[glyph] = static_cast<uint8_t>(bytes_of_glyph);
        font.image[glyph + 1] = 4 << 4; // begins on row 4 of its cell
        for (unsigned bit = 0; bit < 7; ++bit) {
            const size_t row = glyph + 4 + 4 * (bit / 4);
            if (i >> bit & 1) {
                font.image[row] = static_cast<uint8_t>(font.image[row] | 3 << 2 * (bit % 4));
            }
        }
        font.chars.push_back(first_character + i);
        font.width.push_back(6);
    }
    return font;
}

std::vector<bool> letters_in(const Bazaar& bazaar, Rect part) {
    std::vector<bool> letters;
    for (int y = part.y; y < part.y + part.h; ++y) {
        for (int x = part.x; x < part.x + part.w; ++x) {
            letters.push_back(bazaar.dot(x, y) == heading_letter);
        }
    }
    return letters;
}

// The DS writes the page's own name over the recipes. The same word stands in our title, one row of text higher.
void test_heading_of_the_recipes_is_the_games_word() {
    const struct {
        Language language;
        const char* word;
    } cases[] = {
        {Language::english, "BAZAAR"},
        {Language::spanish, "Gangas"},
        {Language::french, "Atelier de synthese"},
    };
    constexpr Rect title{15, 12, 130, 16};
    constexpr Rect heading{16, 37, 130, 16};
    for (const auto& item : cases) {
        Bazaar bazaar;
        bazaar.assets.font = made_up_font();
        bazaar.assets.words.language = item.language;
        std::string(item.word).copy(bazaar.assets.words.text[viewer_words::bazaar], viewer_words::Store::cap - 1);
        bazaar.assets.words.known[viewer_words::bazaar] = true;
        bazaar.draw_list(true, viewer_bazaar::recipes_header_y);

        const std::vector<bool> letters = letters_in(bazaar, heading);
        CHECK(std::count(letters.begin(), letters.end(), true) > 10);
        CHECK(letters == letters_in(bazaar, title));
    }
}

// A window of the game with a question of one line and two answers, as large as "Clear selections and return to the
// shop?". Its words are one block of letters each, from the marks above the capitals down to the shadow of a p.
constexpr Rect question_window{34, 68, 190, 56};
constexpr int first_text_row = 2;
constexpr int last_text_row = 15;

void put_question(Bazaar& bazaar) {
    constexpr int first_line = 72;
    for (int y = question_window.y; y < question_window.y + question_window.h; ++y) {
        for (int x = question_window.x; x < question_window.x + question_window.w; ++x) {
            bazaar.put(x, y, window_background);
        }
    }
    for (int line = 0; line < 3; ++line) {
        const int left = question_window.x + (line == 0 ? 8 : 20);
        for (int row = first_text_row; row <= last_text_row; ++row) {
            for (int x = left; x < left + 30; ++x) {
                bazaar.put(x, first_line + 16 * line + row, letter);
            }
        }
    }
}

int first_row_with(const Bazaar& bazaar, int x, int from_y, uint32_t colour) {
    int y = from_y;
    while (y < page_height && bazaar.dot(x, y) != colour) {
        ++y;
    }
    return y;
}

int rows_with(const Bazaar& bazaar, int x, int from_y, uint32_t colour) {
    int y = from_y;
    while (y < page_height && bazaar.dot(x, y) == colour) {
        ++y;
    }
    return y - from_y;
}

// p, q, y and g keep their lower end, and nothing of it is left over the answer below.
void test_lines_of_the_question_are_whole() {
    constexpr int all_text_rows = last_text_row - first_text_row + 1;
    constexpr int question_column = 25;
    constexpr int answer_column = 40;
    Bazaar bazaar;
    put_question(bazaar);
    bazaar.draw_question(question_window, 1);

    const int question_y = first_row_with(bazaar, question_column, 104, letter);
    CHECK(rows_with(bazaar, question_column, question_y, letter) == all_text_rows);

    const int yes_y = first_row_with(bazaar, answer_column, question_y + all_text_rows, letter_on_page);
    CHECK(rows_with(bazaar, answer_column, yes_y, letter_on_page) == all_text_rows);
    CHECK(yes_y - question_y >= all_text_rows + 2);

    constexpr uint32_t marked_letter = 0xffcf6d;
    const int no_y = first_row_with(bazaar, answer_column, yes_y + all_text_rows, marked_letter);
    CHECK(rows_with(bazaar, answer_column, no_y, marked_letter) == all_text_rows);
    CHECK(no_y == yes_y + 18);
}

uint32_t square_colour(int x, int y) {
    const bool at_side = x == 0 || x == 5;
    const bool at_end = y == 0 || y == 5;
    return at_side && at_end ? square_corner : at_side || at_end ? square_edge : square_middle;
}

uint32_t dot_colour(int x, int y) {
    constexpr uint32_t rings[] = {dot_edge, dot_outer, dot_inner, dot_middle};
    return rings[std::min({x, y, 7 - x, 7 - y})];
}

struct MarkPixel {
    int x, y; // on the game's screen
    uint32_t colour;
};

// `row_y` is the first row of a line of the list, `middle` the first column of the square.
void put_square(std::vector<MarkPixel>& mark, int middle, int row_y) {
    for (int y = 0; y < 6; ++y) {
        for (int x = 0; x < 6; ++x) {
            mark.push_back({middle + x, row_y + 6 + y, square_colour(x, y)});
        }
    }
}

void put_dot(std::vector<MarkPixel>& mark, int middle, int row_y) {
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            mark.push_back({middle - 1 + x, row_y + 5 + y, dot_colour(x, y)});
        }
    }
}

// The ring is 3 columns wide, without its four corners, and leaves the dot free.
void put_ring(std::vector<MarkPixel>& mark, int row_y) {
    for (int y = 0; y < 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            const int to_side = std::min(x, 15 - x);
            const int to_end = std::min(y, 15 - y);
            if (std::min(to_side, to_end) < 3 && to_side + to_end >= 5) {
                mark.push_back({6 + x, row_y + 1 + y, ring});
            }
        }
    }
}

bool is_drawn(const Bazaar& bazaar, const std::vector<MarkPixel>& mark, int shift_x, int shift_y) {
    return std::all_of(mark.begin(), mark.end(), [&](const MarkPixel& pixel) {
        return bazaar.dot(pixel.x + shift_x, pixel.y + shift_y) == pixel.colour;
    });
}

// Every row of a list shows its mark whole, also the ring around a chosen material, and nothing of it in another row.
void test_marks_of_the_lists_are_whole() {
    constexpr int square_x = 11;
    constexpr int first_material = viewer_bazaar::materials_header_y + 12;
    Bazaar bazaar;
    std::vector<MarkPixel> chosen_with_cursor, chosen, usual;
    put_ring(chosen_with_cursor, first_material);
    put_dot(chosen_with_cursor, square_x, first_material);
    put_ring(chosen, first_material + 16);
    put_square(chosen, square_x, first_material + 16);
    put_square(usual, square_x, first_material + 32);
    for (int y = first_material; y < first_material + 16; ++y) {
        for (int x = 8; x < 236; ++x) {
            bazaar.put(x, y, marked_row);
        }
    }
    for (const auto* mark : {&chosen_with_cursor, &chosen, &usual}) {
        for (const MarkPixel& pixel : *mark) {
            bazaar.put(pixel.x, pixel.y, pixel.colour);
        }
    }
    bazaar.draw_list(false, viewer_bazaar::materials_header_y);

    constexpr int shift_x = 6;
    constexpr int first_row_y = 69, row_step = 18;
    const int shift_y = first_row_y - first_material;
    CHECK(is_drawn(bazaar, chosen_with_cursor, shift_x, shift_y));
    CHECK(is_drawn(bazaar, chosen, shift_x, shift_y + row_step - 16));
    CHECK(is_drawn(bazaar, usual, shift_x, shift_y + 2 * (row_step - 16)));

    CHECK(std::count(bazaar.page.begin(), bazaar.page.end(), ring) ==
          std::count(bazaar.screen.begin(), bazaar.screen.end(), 0xff000000 | ring));
}

// The answer with the cursor has the glowing dot, the other one the dark square, as on the DS.
void test_marks_of_the_answers_are_whole() {
    constexpr int square_x = question_window.x + 8;
    constexpr int first_answer = question_window.y + 20;
    Bazaar bazaar;
    put_question(bazaar);
    std::vector<MarkPixel> yes, no;
    put_square(yes, square_x, first_answer - 1);
    put_dot(no, square_x, first_answer + 16 - 1);
    for (const auto* mark : {&yes, &no}) {
        for (const MarkPixel& pixel : *mark) {
            bazaar.put(pixel.x, pixel.y, pixel.colour);
        }
    }
    bazaar.draw_question(question_window, 1);

    constexpr int shift_x = 23 - (question_window.x + 6);
    constexpr int shift_y = 129 - first_answer;
    CHECK(is_drawn(bazaar, yes, shift_x, shift_y));
    CHECK(is_drawn(bazaar, no, shift_x, shift_y + 2));
}

// How many blank columns there are between the words of a name on the page, from the left.
std::vector<int> gaps_on_page(const Bazaar& bazaar, int left, int right, int y) {
    std::vector<int> gaps;
    int last_letter = -1;
    for (int x = left; x < right; ++x) {
        if (bazaar.dot(x, y) != paper_letter) {
            continue;
        }
        if (last_letter >= 0 && x - last_letter > 1) {
            gaps.push_back(x - last_letter - 1);
        }
        last_letter = x;
    }
    return gaps;
}

// The longest Spanish recipe has 112 columns: four words and three spaces of 3 columns. Our row has 106.
void test_long_recipe_name_keeps_its_spaces() {
    constexpr int words[] = {26, 12, 29, 36};
    constexpr int space = 3;
    constexpr int first_recipe = viewer_bazaar::recipes_header_y + 25;
    constexpr int row_of_letters = 8;
    constexpr int first_row_y = 73, name_x = 37, grades_x = 144;
    constexpr uint32_t grades_background = 0x8e4534;
    constexpr int ds_grades_x = 164, ds_grades_end = 232;
    Bazaar bazaar;
    for (int y = first_recipe; y < first_recipe + 16; ++y) {
        for (int column = ds_grades_x; column < ds_grades_end; ++column) {
            bazaar.put(column, y, grades_background);
        }
    }
    int x = 36;
    for (const int width : words) {
        for (int column = 0; column < width; ++column) {
            bazaar.put(x + column, first_recipe + row_of_letters, letter);
        }
        x += width + space;
    }
    bazaar.draw_list(true, viewer_bazaar::recipes_header_y);

    CHECK(gaps_on_page(bazaar, name_x, grades_x, first_row_y + row_of_letters) == std::vector<int>({1, 1, 1}));
    int letters = 0;
    for (int column = name_x; column < grades_x; ++column) {
        letters += bazaar.dot(column, first_row_y + row_of_letters) == paper_letter;
    }
    CHECK(letters == 26 + 12 + 29 + 36);
    CHECK(bazaar.dot(grades_x - 1, first_row_y + row_of_letters) != paper_letter);
}

// A picture of a material ends on the first row of the next line. It is whole, and that row is not in the next row too.
void test_pictures_of_the_materials_are_whole() {
    constexpr uint32_t bottle = 0x4575ff;
    constexpr int first_material = viewer_bazaar::materials_header_y + 12;
    constexpr int ds_picture_x = 20, picture_x = 26, first_row_y = 69;
    Bazaar bazaar;
    for (int y = 1; y <= 16; ++y) {
        for (int x = 0; x < 16; ++x) {
            bazaar.put(ds_picture_x + x, first_material + y, bottle);
        }
    }
    bazaar.draw_list(false, viewer_bazaar::materials_header_y);

    CHECK(rows_with(bazaar, picture_x, first_row_y + 1, bottle) == 16);
    CHECK(std::count(bazaar.page.begin(), bazaar.page.end(), bottle) == 16 * 16);
}

// The English question covers two columns of the last screen row that belongs to the second picture.
void test_question_leaves_no_dots_under_a_picture() {
    constexpr uint32_t window_edge = 0x000000;
    constexpr int second_row_y = 69 + 18;
    constexpr int last_picture_row = second_row_y + 16;
    Bazaar bazaar;
    for (int x = question_window.x; x < question_window.x + question_window.w; ++x) {
        bazaar.put(x, question_window.y + 1, window_edge);
    }
    bazaar.draw_list(false, viewer_bazaar::materials_header_y, question_window);

    for (int x = 13; x < 142; ++x) {
        CHECK(bazaar.dot(x, last_picture_row) != window_edge);
    }
}

} // namespace

int main() {
    test_question_leaves_no_dots_under_a_picture();
    test_pictures_of_the_materials_are_whole();
    test_long_recipe_name_keeps_its_spaces();
    test_marks_of_the_lists_are_whole();
    test_marks_of_the_answers_are_whole();
    test_lines_of_the_question_are_whole();
    test_heading_of_the_recipes_is_the_games_word();
    std::puts("dev bazaar lists: all checks passed");
}
