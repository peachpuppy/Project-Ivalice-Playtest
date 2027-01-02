// R in the Item List: the words of the item go, its abilities come, and the way back. Nothing changes in one picture
// (runtime/dev_item_cards.hpp, State::update).
#include "dev_item_cards.hpp"
#include "item_list_picture.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using item_info_picture::Canvas;
namespace pages = viewer_unit_pages;

static void check(bool passed, int line) {
    if (!passed) {
        std::fprintf(stderr, "dev_item_page_change: failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)

// States of a part in game memory (+0x78).
constexpr uint32_t rests = 7, moves = 0x107, is_away = 3;

// Game memory with the Unit Menu, the Item List and Item Info open. As recorded (4513 to 4601 in the unit test of whose
// list it is).
struct GameMemory {
    static constexpr uint32_t first_object = 0x02030000, object_size = 0x400, record = 0x02050000;
    static constexpr uint32_t menu_parts = 5, line_below = 5, item_list = 6, line_above = 7, item_info = 8;
    static constexpr uint32_t item_heading = 9, item_text = 10;
    std::vector<uint8_t> bytes = std::vector<uint8_t>(viewer_shop::ram_size);

    static constexpr uint32_t object(uint32_t place) { return first_object + object_size * place; }
    void write(uint32_t address, uint32_t value) {
        std::memcpy(bytes.data() + address - viewer_shop::ram_base, &value, sizeof value);
    }
    void add_part(uint32_t place, uint32_t kind) {
        write(viewer_parts::list + 4 * place, object(place));
        write(object(place), kind);
        write(object(place) + 0x78, rests);
    }
    GameMemory() {
        write(viewer_parts::list_count, item_text + 1);
        for (uint32_t i = 0; i < menu_parts; ++i) {
            add_part(i, pages::menu[i]);
        }
        add_part(line_below, pages::button_line);
        add_part(item_list, pages::places[pages::item_list].type);
        add_part(line_above, pages::button_line);
        add_part(item_info, pages::places[pages::item_info].type);
        add_part(item_heading, pages::places[pages::item_heading].type);
        add_part(item_text, pages::places[pages::item_text].type);
        write(object(3) + 0x7c, record);
        write(record + 0xc4, object(3));
        write(record + pages::places[pages::item_list].at, object(item_list));
        write(record + pages::places[pages::item_info].at, object(item_info));
        write(record + pages::places[pages::item_heading].at, object(item_heading));
        write(record + pages::places[pages::item_text].at, object(item_text));
        write(object(2) + pages::first_line + 4 * pages::page_line, object(line_below));
        write(object(2) + pages::first_line + 4 * pages::info_line, object(line_above));
        write(object(line_above) + 0x7c, 0x49);
        write(pages::item_use, 2); // the item was opened for the Item List
        set(rests, is_away);
    }
    void set(uint32_t list_state, uint32_t info_state) {
        for (const uint32_t part : {item_list, item_heading, item_text}) {
            write(object(part) + 0x78, list_state);
        }
        write(object(item_info) + 0x78, info_state);
    }
};

struct ItemPage {
    GameMemory memory;
    viewer_shop::Tracker shop;
    viewer_item_cards::State state;
    Canvas upper = item_list_picture::item_page();

    ItemPage() {
        shop.item.ok = true;
        std::snprintf(shop.item.name, sizeof shop.item.name, "Sword");
    }
    void show(const Canvas& lower) {
        state.update(upper.data(), lower.data(), shop, nullptr, nullptr, false, memory.bytes.data());
    }
};

static int largest_step(const Canvas& before, const Canvas& after) {
    int largest = 0;
    for (size_t i = 0; i < after.size(); ++i) {
        for (const int channel : {0, 8, 16}) {
            const int old_value = before[i] >> channel & 255, new_value = after[i] >> channel & 255;
            largest = std::max(largest, std::abs(new_value - old_value));
        }
    }
    return largest;
}

constexpr int dissolve = viewer_pages::Dissolve::pictures;
constexpr int softest_step = 256 / dissolve;

// Shows the same DS picture until the page stands. Each picture is one small step from the one before.
static void show_softly(ItemPage& page, const Canvas& lower) {
    for (int picture = 0; picture <= dissolve; ++picture) {
        const Canvas before = page.state.canvas;
        page.show(lower);
        CHECK(page.state.visible && largest_step(before, page.state.canvas) <= softest_step);
    }
}

static const Canvas item_list = item_list_picture::item_list();
static const Canvas item_info = item_info_picture::item_info({{{30, 20}}, {{40}}}, 0);
static const Canvas bare_floor(256 * 192, 0xa29a6d);

static void test_words_and_abilities_change_softly() {
    ItemPage page;
    page.show(item_list);
    page.show(item_list);
    CHECK(page.state.page == viewer_item_cards::Page::list && !page.state.hits.pieces.empty());
    const Canvas words = page.state.canvas;

    page.memory.set(moves, is_away);
    show_softly(page, bare_floor);
    const Canvas empty_half = page.state.canvas;
    CHECK(empty_half != words && page.state.hits.pieces.empty());

    page.memory.set(is_away, rests);
    show_softly(page, item_info);
    CHECK(page.state.page == viewer_item_cards::Page::abilities && !page.state.hits.pieces.empty());
    CHECK(page.state.canvas != empty_half);

    page.memory.set(is_away, moves);
    show_softly(page, bare_floor);
    page.memory.set(rests, is_away);
    show_softly(page, item_list);
    CHECK(page.state.canvas == words && !page.state.hits.pieces.empty());
}

// With the jobs table open R changes the panel beside it, and neither half is ever empty.
static void test_the_panel_beside_the_jobs_changes_softly() {
    ItemPage page;
    page.upper = item_info_picture::jobs_with_a_marked_one();
    page.memory.write(viewer_item_pages::jobs_table_asked, 1);
    page.memory.write(viewer_item_pages::jobs_table_shown, 1);
    for (int picture = 0; picture < item_list_picture::pictures_of_a_change; ++picture) {
        page.show(item_list);
    }
    const Canvas list = page.state.canvas;
    page.memory.set(is_away, rests);
    show_softly(page, item_info);
    CHECK(page.state.page == viewer_item_cards::Page::abilities && page.state.canvas != list);
    page.memory.set(rests, is_away);
    show_softly(page, item_list);
    CHECK(page.state.canvas == list);
}

// A picture of the list that cannot be read, while the game stands still, keeps the page as it is.
static void test_unreadable_picture_does_not_empty_the_page() {
    ItemPage page;
    page.show(item_list);
    page.show(item_list);
    const Canvas words = page.state.canvas;
    page.show(bare_floor);
    CHECK(page.state.canvas == words);
}

// A picture that has the list's colours while the game changes to Item Info is not the list: the memory decides.
static void test_colours_of_the_list_do_not_open_it() {
    ItemPage page;
    page.show(item_list);
    page.show(item_list);
    const Canvas words = page.state.canvas;
    page.memory.set(moves, is_away);
    for (int picture = 0; picture <= dissolve; ++picture) {
        page.show(item_list);
    }
    CHECK(page.state.canvas != words && page.state.hits.pieces.empty());
}

static Canvas under_help(Canvas screen) {
    item_info_picture::paint_area(screen, {4, 6, 248, 50}, viewer_item_cards::message_ground);
    item_info_picture::paint_area(screen, {10, 12, 60, 6}, viewer_item_cards::light_letter);
    return screen;
}

// Item Info with `marked` as its chosen ability before Help was opened.
static ItemPage page_with_abilities(int marked) {
    ItemPage page;
    page.show(item_list);
    page.show(item_list);
    page.memory.set(is_away, rests);
    show_softly(page, item_info_picture::item_info({{{30, 20}}, {{40}}}, marked));
    CHECK(page.state.page == viewer_item_cards::Page::abilities);
    return page;
}

// Up and Down choose another ability while Help is open: the mark on our page goes with the cursor.
static void test_mark_follows_the_cursor_under_help() {
    const Canvas first_marked = under_help(item_info_picture::item_info({{{30, 20}}, {{40}}}, 0));
    const Canvas second_marked = under_help(item_info_picture::item_info({{{30, 20}}, {{40}}}, 1));
    ItemPage page = page_with_abilities(0);
    page.show(first_marked);
    CHECK(page.state.page == viewer_item_cards::Page::help);
    const Canvas before = page.state.canvas;
    page.show(second_marked);
    CHECK(page.state.page == viewer_item_cards::Page::help && page.state.canvas != before);

    ItemPage opened_on_second = page_with_abilities(1);
    opened_on_second.show(second_marked);
    CHECK(page.state.canvas == opened_on_second.state.canvas);

    page.show(first_marked);
    CHECK(page.state.canvas == before);
}

int main() {
    test_words_and_abilities_change_softly();
    test_the_panel_beside_the_jobs_changes_softly();
    test_unreadable_picture_does_not_empty_the_page();
    test_colours_of_the_list_do_not_open_it();
    test_mark_follows_the_cursor_under_help();
    std::puts("dev_item_page_change: PASS");
}
