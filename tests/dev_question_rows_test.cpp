// The question before a job change shows all its words, however long the translation is, in a box that has its final
// height before the words appear. All data here is made up.
#include "../runtime/dev_jobs_cards.hpp"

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

namespace cards = viewer_jobs_cards;
using viewer_layout::Rect;
using Picture = std::vector<uint32_t>;

constexpr int page_width = 384;
constexpr int screen_width = 256;
constexpr uint32_t ground = 0x445566;
constexpr uint32_t box_colour = 0x247d86;
constexpr uint32_t letter = 0xcfe7df;

// Inside the page: right of the units' HP card, left of the page's end, and the rows of the two answers.
constexpr int left_end = 156;
constexpr int right_end = 375;
constexpr int answers_y = 175;
constexpr int right_part_of_box = 368; // a column in the box, also while it is still small

struct Question {
    Rect inside;                         // of the game's own box on the lower screen
    std::vector<std::vector<int>> lines; // how wide each word above the two answers is
    int rows = 0;                        // that the words need on the page
};

// The widths are those of the question "The unit will not be able to change back to this job ...".
const Question english{{10, 18, 235, 68},
                       {{17, 17, 13, 15, 11, 18, 10, 30, 20, 10, 16, 14}, {19, 7, 25, 15, 57, 39}},
                       2};
const Question spanish{{14, 18, 227, 68},
                       {{12, 25, 29, 6, 31, 10, 23, 26, 24}, {16, 28, 12, 47, 47, 51}},
                       3};
const Question french{{15, 18, 225, 84},
                      {{71, 3}, {29, 11, 29, 17, 32, 6, 8, 25, 33}, {19, 27, 27, 15, 25, 14, 42}},
                      3};

void put_words(Picture& screen, int x, int y, const std::vector<int>& widths) {
    for (const int word_width : widths) {
        for (int column = 0; column < word_width; ++column) {
            screen[static_cast<size_t>((y + 7) * screen_width + x + column)] = letter;
        }
        // Every word has a p: it goes down to the last row of its line.
        screen[static_cast<size_t>((y + 15) * screen_width + x)] = letter;
        x += word_width + viewer_question::word_space;
    }
}

// As the window hands it over: with the highest byte of every pixel set.
Picture game_screen(const Question& question, bool with_words) {
    Picture screen(screen_width * 192, box_colour);
    int y = question.inside.y + 2;
    for (const std::vector<int>& line : question.lines) {
        if (with_words) {
            put_words(screen, question.inside.x + 6, y, line);
        }
        y += 16;
    }
    for (uint32_t& pixel : screen) {
        pixel |= 0xff000000;
    }
    return screen;
}

int letters_in(const Picture& picture, int width, Rect part) {
    int count = 0;
    for (int y = part.y; y < part.y + part.h; ++y) {
        for (int x = part.x; x < part.x + part.w; ++x) {
            count += (picture[static_cast<size_t>(y * width + x)] & 0xffffff) == letter;
        }
    }
    return count;
}

int top_of_box(const Picture& page) {
    int y = 0;
    while (y < 216 && page[static_cast<size_t>(y * page_width + right_part_of_box)] == ground) {
        ++y;
    }
    return y;
}

Picture draw(const Picture& screen, Rect inside, const cards::Dialog& message, viewer_clan::Layout& hits) {
    Picture page(page_width * 216, ground);
    hits.pieces.clear();
    cards::draw_dialog(page, hits, screen.data(), inside, message);
    return page;
}

cards::Dialog question_state(const Question& question) {
    cards::Dialog message;
    message.kind = cards::Overlay::confirm;
    message.ready = true;
    message.rows = question.rows;
    message.whole_height = question.inside.h;
    return message;
}

void test_every_word_is_in_the_box() {
    for (const Question& question : {english, spanish, french}) {
        const Picture screen = game_screen(question, true);
        viewer_clan::Layout hits;
        const Picture page = draw(screen, question.inside, question_state(question), hits);

        const int all_letters = letters_in(screen, screen_width, {0, 0, screen_width, 192});
        const int top = top_of_box(page);
        CHECK(letters_in(page, page_width, {left_end, top, right_end - left_end, answers_y - top}) == all_letters);

        // The answers stay where they are for a question of two rows.
        for (int answer = 0; answer < 2; ++answer) {
            const auto point = viewer_clan::touch(hits, page_width, 216, left_end + 10, answers_y + 8 + 16 * answer);
            CHECK(point.y == 192 + question.inside.y + question.inside.h - 34 + 8 + 16 * answer);
        }
    }
}

void test_box_covers_a_slot_of_equipment_whole() {
    viewer_clan::Layout hits;
    const Picture page = draw(game_screen(spanish, true), spanish.inside, question_state(spanish), hits);
    constexpr int slots = viewer_fitting_room::equipment_slots;
    const auto slot_y = [](int slot) {
        return cards::unit_page::slot_at(cards::accept::gear_box, slot, slots, 1).y;
    };
    const int last_slot = slot_y(slots - 1);
    CHECK(top_of_box(page) == last_slot);
    CHECK(cards::first_slot_top == slot_y(0));

    const Picture usual = draw(game_screen(english, true), english.inside, question_state(english), hits);
    CHECK(top_of_box(usual) == cards::question_top);
    CHECK(top_of_box(usual) >= last_slot + 16);
}

void test_box_has_its_height_before_the_words() {
    for (const Question& question : {english, spanish, french}) {
        viewer_clan::Layout hits;
        const auto state = question_state(question);
        const int with_words = top_of_box(draw(game_screen(question, true), question.inside, state, hits));
        const Picture no_words = game_screen(question, false);
        CHECK(top_of_box(draw(no_words, question.inside, state, hits)) == with_words);

        // On its way there it only grows, by about as much in each picture as the game's own box.
        int top_before = 209;
        for (int sixteenths = 3; sixteenths <= 15; sixteenths += 3) {
            const Rect whole = question.inside;
            const Rect small{whole.x, whole.y, whole.w * sixteenths / 16, whole.h * sixteenths / 16};
            const int top = top_of_box(draw(no_words, small, state, hits));
            CHECK(top < top_before && top_before - top < 24);
            top_before = top;
        }
        CHECK(with_words < top_before && top_before - with_words < 10);
    }
}

// The rows are known from the number of the game's message, in the picture in which its window appears.
void test_question_is_recognised_by_its_number() {
    constexpr uint32_t base = viewer_shop::ram_base;
    constexpr uint32_t manager = 0x02033000, window = 0x02034000, line = 0x02036000, text = 0x02036400;
    constexpr uint32_t group = 0x02037000, group_place = 0x0212e4e8, first_line = 0x021299d0;
    std::vector<uint8_t> memory(viewer_shop::ram_size, 0);
    const auto put8 = [&](uint32_t address, unsigned value) { memory[address - base] = static_cast<uint8_t>(value); };
    const auto put16 = [&](uint32_t address, unsigned value) {
        put8(address, value & 255);
        put8(address + 1, value >> 8 & 255);
    };
    const auto put32 = [&](uint32_t address, uint32_t value) {
        put16(address, value & 0xffff);
        put16(address + 2, value >> 16);
    };
    put32(0x021299ec, manager);
    put32(manager, window);
    put32(window + 0x274, window);
    put32(window + 0x270, 0x66);
    put16(window + 0x16, 72);
    put8(window + 0x318, 2);
    put16(window + 0x320, 16);
    put16(window + 0x322, 17);
    put16(window + 0x354, 12);
    put32(first_line, line);
    put16(line + 8, 12);
    put32(line + 0x11c, text);

    constexpr uint32_t messages = 16, message_length = 9, texts = 2 + 10 * messages;
    put16(group_place + 4, 52000);
    put32(group_place + 0x10, group);
    put16(group, messages);
    for (uint32_t i = 0; i < messages; ++i) {
        put32(group + 2 + 10 * i, message_length);
        put32(group + 6 + 10 * i, texts + message_length * i);
        for (uint32_t k = 0; k + 1 < message_length; ++k) {
            put8(group + texts + message_length * i + k, 10 + i);
        }
    }
    const auto say = [&](unsigned number) {
        for (uint32_t k = 0; k + 1 < message_length; ++k) {
            put8(text + k, 10 + number);
        }
    };

    const auto rows_now = [&] { return cards::dialog({memory.data()}).rows; };
    say(15);
    CHECK(rows_now() == 0);
    say(9);
    CHECK(rows_now() == english.rows);
    put8(dev_game_language::language_addr, 2);
    CHECK(rows_now() == spanish.rows);
    put8(dev_game_language::language_addr, 3);
    CHECK(rows_now() == french.rows);
    CHECK(cards::dialog({memory.data()}).whole_height == 68);
}

int main() {
    test_every_word_is_in_the_box();
    test_box_covers_a_slot_of_equipment_whole();
    test_box_has_its_height_before_the_words();
    test_question_is_recognised_by_its_number();
    std::puts("dev question rows: all checks passed");
}
