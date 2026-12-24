#include "dev_item_text_wait.hpp"
#include <cstdio>
#include <cstdlib>
#include <vector>

#define CHECK(condition) do { if (!(condition)) { std::printf("line %d: %s\n", __LINE__, #condition); std::exit(1); } } while (0)

namespace {
using viewer_item_text::letters_key;
using viewer_item_text::TextWait;
constexpr int rod = 121;
constexpr int white_staff = 131;
constexpr uint32_t rod_text = 1;
constexpr uint32_t staff_text = 2;

// Recorded in the Shop: the item in memory changes, then the cursor, then the text.
void test_page_waits_for_the_text() {
    TextWait wait;
    CHECK(!wait.is_text_behind(rod, rod_text));
    CHECK(!wait.is_text_behind(rod, rod_text));
    CHECK(wait.is_text_behind(white_staff, rod_text));
    CHECK(wait.is_text_behind(white_staff, rod_text));
    CHECK(!wait.is_text_behind(white_staff, staff_text));
    CHECK(!wait.is_text_behind(white_staff, staff_text));
}

void test_items_with_the_same_text_do_not_stop_the_page() {
    TextWait wait;
    CHECK(!wait.is_text_behind(rod, rod_text));
    for (int picture = 0; picture < TextWait::most_pictures; ++picture) {
        CHECK(wait.is_text_behind(white_staff, rod_text));
    }
    CHECK(!wait.is_text_behind(white_staff, rod_text));
    CHECK(!wait.is_text_behind(white_staff, rod_text));
}

// Down is held: the cursor runs through the list, and the screen writes each text two pictures after the item changed.
// `step`: pictures from item to item. The page never stands still longer than the wait allows.
void test_page_follows_a_held_button(int step, bool have_items_one_text) {
    constexpr int pictures = 120;
    constexpr int pictures_until_text = 2;
    TextWait wait;
    int shown_item = 0;
    int pictures_without_new_page = 0;
    for (int picture = pictures_until_text; picture < pictures; ++picture) {
        const int item = rod + picture / step;
        const int item_of_text = rod + (picture - pictures_until_text) / step;
        const uint32_t text = have_items_one_text ? rod_text : static_cast<uint32_t>(item_of_text);
        if (wait.is_text_behind(item, text)) {
            ++pictures_without_new_page;
            CHECK(pictures_without_new_page <= TextWait::most_pictures);
            continue;
        }
        pictures_without_new_page = 0;
        CHECK(item >= shown_item);
        shown_item = item;
    }
    CHECK(shown_item >= rod + (pictures - 1 - TextWait::most_pictures) / step);
}

void test_first_item_is_shown_at_once() {
    TextWait wait;
    CHECK(!wait.is_text_behind(rod, rod_text));
    wait.forget();
    CHECK(!wait.is_text_behind(white_staff, rod_text));
}

void test_only_letters_count() {
    std::vector<uint32_t> screen(256 * 192, 0x503020);
    const auto key_from = [&](int first_row) {
        return letters_key(screen.data(), first_row, viewer_item_text::shop_letter);
    };
    const uint32_t empty = key_from(120);
    screen[150 * 256 + 100] = 0x604030; // the room behind the panel moves
    CHECK(key_from(120) == empty);
    screen[150 * 256 + 100] = viewer_item_text::shop_letter;
    CHECK(key_from(120) != empty);
    CHECK(key_from(151) == empty);
}
} // namespace

int main() {
    test_page_waits_for_the_text();
    test_items_with_the_same_text_do_not_stop_the_page();
    for (int step = 1; step <= 10; ++step) {
        test_page_follows_a_held_button(step, false);
        test_page_follows_a_held_button(step, true);
    }
    test_first_item_is_shown_at_once();
    test_only_letters_count();
    std::puts("dev_item_text_wait: PASS");
}
