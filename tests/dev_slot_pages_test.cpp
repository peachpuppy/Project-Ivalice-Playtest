// The Save and Load pages as game memory has them (dev_slot_pages.hpp). The numbers are the game's own, from recordings
// in English, French and Spanish.
#include "slot_page_memory.hpp"

#include <cstdio>
#include <cstdlib>

namespace {

#define CHECK(condition)                                                              \
    do {                                                                              \
        if (!(condition)) {                                                           \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);      \
            std::exit(1);                                                             \
        }                                                                             \
    } while (0)

namespace pages = viewer_slot_pages;
using pages::Kind;

constexpr int whole = viewer_prompt::full;
constexpr viewer_clan::Rect overwrite_question{64, 64, 127, 56};

void test_other_pages_are_not_taken_for_a_slot_page() {
    CHECK(pages::read_page({nullptr}).kind == Kind::none);
    CHECK(pages::read_page(GameMemory{}.view()).kind == Kind::none);

    SlotPageMemory memory;
    memory.leave(); // the record and the line are still there
    CHECK(pages::read_page(memory.view()).kind == Kind::none);

    SlotPageMemory mixed;
    mixed.write(SlotPageMemory::second_piece + 0x18, 0x3534);
    CHECK(pages::read_page(mixed.view()).kind == Kind::none);

    SlotPageMemory broken_table;
    broken_table.write(SlotPageMemory::page_part + 0x2c, 2);
    CHECK(pages::read_page(broken_table.view()).kind == Kind::none);
    broken_table.write(SlotPageMemory::page_part + 0x2c, 17);
    broken_table.write(SlotPageMemory::pieces + 4, 0xfffffffc);
    CHECK(pages::read_page(broken_table.view()).kind == Kind::none);
    broken_table.write(SlotPageMemory::page_part + 0x28, SlotPageMemory::pieces + 1);
    CHECK(pages::read_page(broken_table.view()).kind == Kind::none);

    SlotPageMemory other_record;
    other_record.write(SlotPageMemory::record + pages::record_part_offset, SlotPageMemory::line_part);
    CHECK(pages::read_page(other_record.view()).kind == Kind::none);
}

void test_entering_at_different_times() {
    for (const auto kind : {Kind::save, Kind::load}) {
        SlotPageMemory memory(kind);
        for (const uint32_t value : {2011u, 2046u, 2241u, 2341u}) {
            memory.write(SlotPageMemory::line_part + 0x5c, value);
            CHECK(pages::read_page(memory.view()).kind == kind);
        }
    }
}

void test_page_slot_and_light() {
    for (const Kind kind : {Kind::save, Kind::load}) {
        for (const int slot : {0, 1}) {
            const SlotPageMemory memory(kind, slot);
            const pages::Page page = pages::read_page(memory.view());
            CHECK(page.kind == kind && page.chosen == slot && page.is_fully_lit() && !page.window.is_open());
        }
    }
    SlotPageMemory memory;
    for (int light = 0; light <= pages::full_light; ++light) {
        memory.set_light(light);
        const pages::Page page = pages::read_page(memory.view());
        CHECK(page.light == light && page.is_fully_lit() == (light == pages::full_light));
    }
}

void test_empty_slots() {
    SlotPageMemory memory;
    for (const bool first : {false, true}) {
        for (const bool second : {false, true}) {
            memory.set_games(first, second);
            const auto has_game = pages::read_page(memory.view()).has_game;
            CHECK(has_game[0] == first && has_game[1] == second);
        }
    }
}

// The steps of "Overwrite data in Slot 2?", one memory picture before the screen shows each.
void test_question_over_the_page() {
    struct Step {
        int size;
        uint32_t phase;
        bool shows_words;
        bool takes_an_answer;
    };
    constexpr Step steps[] = {{768, 0, false, false},  {whole, 0, false, false}, {whole, 1, true, false},
                              {whole, 2, true, false}, {whole, 7, true, true},   {whole, 4, true, false},
                              {3328, 4, false, false}, {256, 4, false, false}};
    SlotPageMemory memory;
    for (const Step& step : steps) {
        memory.open({{overwrite_question, step.size, true, step.phase}});
        const auto window = pages::read_page(memory.view()).window;
        CHECK(window.is_open() && window.box.w == overwrite_question.w);
        CHECK(window.shows_words() == step.shows_words && window.takes_an_answer() == step.takes_an_answer);
    }
}

} // namespace

int main() {
    test_other_pages_are_not_taken_for_a_slot_page();
    test_entering_at_different_times();
    test_page_slot_and_light();
    test_empty_slots();
    test_question_over_the_page();
    std::puts("slot pages ok");
}
