// Tests for the dissolve from one wide page to the next (runtime/dev_page_dissolve.hpp).
#include "dev_page_dissolve.hpp"
#include <cstdio>
#include <cstdlib>

using viewer_pages::Dissolve;
using Canvas = Dissolve::Canvas;

static void check(bool passed, int line) {
    if (!passed) {
        std::fprintf(stderr, "dev_page_dissolve: failed at line %d\n", line);
        std::exit(1);
    }
}
#define CHECK(condition) check((condition), __LINE__)

constexpr uint32_t old_colour = 0x000000, new_colour = 0x808080;
constexpr size_t pixels = static_cast<size_t>(Dissolve::canvas_width) * Dissolve::canvas_height;

static size_t at(int x, int y) { return static_cast<size_t>(y) * Dissolve::canvas_width + x; }

// The new page comes up a little with every picture and stands complete after the eighth.
static void test_page_changes_in_equal_steps() {
    const Canvas old_page(pixels, old_colour), new_page(pixels, new_colour);
    Canvas shown = old_page;
    Dissolve change;

    CHECK(!change.draw(old_page, shown));
    change.start(shown);
    for (uint32_t picture = 1; picture < Dissolve::pictures; ++picture) {
        CHECK(change.draw(new_page, shown));
        CHECK(shown[0] == picture * 0x101010 && shown[pixels - 1] == shown[0]);
    }
    CHECK(!change.draw(new_page, shown) && shown == new_page);
}

// A unit walks beside the part that changes: it is always the unit of the newest picture, in one pose.
static void test_living_things_beside_the_change_are_never_mixed() {
    const Canvas old_page(pixels, old_colour);
    Canvas shown = old_page;
    Dissolve change;

    change.start(shown, {{100, 180, 200, 20}});
    for (int picture = 1; picture <= Dissolve::pictures; ++picture) {
        const uint32_t mixed = static_cast<uint32_t>(picture) * 0x101010;
        Canvas live(pixels, new_colour);
        for (int x = 0; x < 16; ++x) {
            live[at(40 + picture + x, 90)] = 0xff0000u + static_cast<uint32_t>(picture);
        }
        change.draw(live, shown);
        for (int y = 0; y < Dissolve::canvas_height; ++y) {
            for (int x = 0; x < Dissolve::canvas_width; ++x) {
                const bool is_changing = x >= 100 && x < 300 && y >= 180 && y < 200;
                CHECK(shown[at(x, y)] == (is_changing ? mixed : live[at(x, y)]));
            }
        }
    }
}

// A quick second change goes on from the mixed picture, without a jump, and is complete eight pictures later.
static void test_second_change_starts_from_the_mixed_picture() {
    const Canvas first(pixels, old_colour), second(pixels, new_colour);
    Canvas shown = first;
    Dissolve change;

    change.start(shown);
    for (int picture = 0; picture < 4; ++picture) {
        change.draw(second, shown);
    }
    CHECK(shown[0] == 0x404040);
    change.start(shown);
    CHECK(change.draw(first, shown) && shown[0] == 0x383838);
    for (int picture = 1; picture < Dissolve::pictures; ++picture) {
        change.draw(first, shown);
    }
    CHECK(shown == first && !change.is_running());
}

// The second change is smaller than the first: what the first one had not finished does not appear at once.
static void test_smaller_second_change_lets_the_first_one_finish() {
    const Canvas first(pixels, old_colour), second(pixels, new_colour);
    Canvas shown = first;
    Dissolve change;

    change.start(shown);
    change.draw(second, shown);
    change.start(shown, {{100, 180, 200, 20}});
    CHECK(change.draw(second, shown) && shown[0] == 0x1e1e1e && shown[at(100, 180)] == shown[0]);
}

// A page that has to go at once leaves nothing of itself behind.
static void test_stopped_change_shows_the_new_page_alone() {
    const Canvas old_page(pixels, old_colour), new_page(pixels, new_colour);
    Canvas shown = old_page;
    Dissolve change;

    change.start(shown);
    change.draw(new_page, shown);
    change.stop();
    CHECK(!change.draw(new_page, shown) && shown == new_page);
}

int main() {
    test_page_changes_in_equal_steps();
    test_living_things_beside_the_change_are_never_mixed();
    test_second_change_starts_from_the_mixed_picture();
    test_smaller_second_change_lets_the_first_one_finish();
    test_stopped_change_shows_the_new_page_alone();
    std::puts("dev_page_dissolve: PASS");
}
