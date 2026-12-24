// A click with the mouse is the stylus of the DS. Where a click means nothing, holding the button must not make it one.
#include "dev_window_touch.hpp"

#include <cstdio>

namespace {

int failures = 0;

void check(bool passed, int line) {
    if (!passed) {
        ++failures;
        std::printf("check failed at line %d\n", line);
    }
}
#define CHECK(condition) check((condition), __LINE__)

constexpr int nowhere = -1; // what a page answers for a place without a target, and always while two pages mix
constexpr int row_x = 40, row_y = 192 + 60;

void test_a_click_on_nothing_stays_nothing() {
    ViewerTouch touch;
    touch.press(nowhere, nowhere, 100);
    CHECK(!touch.held && !touch.sample(100).down);
    touch.move(row_x, row_y); // the new page has come under the pointer, the button is still held
    CHECK(!touch.held && !touch.sample(101).down && !touch.sample(110).down);
    touch.release();
    CHECK(!touch.sample(111).down);
}

void test_a_held_click_ends_when_the_page_goes() {
    ViewerTouch touch;
    touch.press(row_x, row_y, 100);
    CHECK(touch.held && touch.sample(101).down);
    touch.move(nowhere, nowhere);
    CHECK(!touch.held && !touch.sample(102).down);
    touch.move(row_x, row_y);
    CHECK(!touch.sample(103).down);
}

void test_a_short_click_lasts_three_pictures() {
    ViewerTouch touch;
    touch.press(row_x, row_y, 100);
    touch.release();
    CHECK(touch.sample(102).down && touch.sample(102).x == row_x && touch.sample(102).y == row_y - 192);
    CHECK(!touch.sample(103).down);
}

} // namespace

int main() {
    test_a_click_on_nothing_stays_nothing();
    test_a_held_click_ends_when_the_page_goes();
    test_a_short_click_lasts_three_pictures();
    if (failures > 0) {
        return 1;
    }
    std::puts("dev_window_touch: PASS");
    return 0;
}
