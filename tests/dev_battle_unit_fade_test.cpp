// Unit Info in a battle: how its pages come, go and follow one another (dev_battle_unit_fade.hpp).
#include "dev_battle_unit_fade.hpp"

#include <cstdio>
#include <cstdlib>

#define CHECK(x)                                                    \
    do {                                                            \
        if (!(x)) {                                                 \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); \
            std::exit(1);                                           \
        }                                                           \
    } while (0)

namespace {

using namespace viewer_battle_unit;

constexpr int pictures = 8; // as many as the map's pages take
constexpr uint32_t red = 0x800000;
constexpr uint32_t green = 0x008000;
constexpr uint32_t letters = 0xffffff;

constexpr size_t place(int x, int y) {
    return static_cast<size_t>(y) * viewer_unit_info::width + static_cast<size_t>(x);
}

// The first page covers the columns 10 to 99, the second 60 to 199, so they share 60 to 99.
constexpr size_t only_first = place(20, 50);
constexpr size_t both = place(80, 50);
constexpr size_t only_second = place(150, 50);
constexpr size_t field = place(300, 50);

Canvas panel(int from, int to, uint32_t colour) {
    Canvas canvas = empty_canvas();
    for (int y = 20; y < 120; ++y) {
        for (int x = from; x < to; ++x) {
            canvas[place(x, y)] = colour;
        }
    }
    return canvas;
}

const Canvas first = panel(10, 100, red);
const Canvas second = panel(60, 200, green);

// How much of the field a pixel hides, and that no two layers draw it.
int cover(const PageFade& fade, size_t pixel) {
    int opacity = 0;
    int layers = 0;
    for (const Layer& layer : fade.layers()) {
        if (!layer.pixels.empty() && layer.pixels[pixel] != clear) {
            opacity = layer.opacity;
            ++layers;
        }
    }
    CHECK(layers <= 1);
    return opacity;
}

uint32_t colour(const PageFade& fade, size_t pixel) {
    for (const Layer& layer : fade.layers()) {
        if (!layer.pixels.empty() && layer.pixels[pixel] != clear) {
            return layer.pixels[pixel];
        }
    }
    return clear;
}

void comes_and_goes_step_by_step() {
    PageFade fade;
    CHECK(!fade.is_visible());
    fade.show(1, first);
    int before = 0;
    for (int i = 0; i < pictures; ++i) {
        fade.step();
        const int now = cover(fade, both);
        CHECK(fade.is_visible() && fade.is_moving() && now > before && now < solid);
        CHECK(cover(fade, field) == 0);
        before = now;
    }
    fade.step();
    CHECK(!fade.is_moving() && cover(fade, both) == solid && colour(fade, both) == red);

    fade.leave();
    before = solid;
    for (int i = 0; i < pictures; ++i) {
        fade.step();
        const int now = cover(fade, both);
        CHECK(fade.is_visible() && now < before && now > 0);
        before = now;
    }
    fade.step();
    CHECK(!fade.is_visible() && cover(fade, both) == 0);
}

PageFade standing_first_page() {
    PageFade fade;
    fade.show(1, first);
    for (int i = 0; i <= pictures; ++i) {
        fade.step();
    }
    CHECK(!fade.is_moving());
    return fade;
}

// Where both pages have a panel, the field never shows through.
void one_page_turns_into_the_other(PageFade::Kind kind) {
    PageFade fade = standing_first_page();
    fade.show(2, second, kind);
    int first_before = solid;
    int second_before = 0;
    for (int i = 0; i < pictures; ++i) {
        fade.step();
        CHECK(cover(fade, both) == solid);
        CHECK(cover(fade, only_first) <= first_before && cover(fade, only_second) >= second_before);
        first_before = cover(fade, only_first);
        second_before = cover(fade, only_second);
    }
    fade.step();
    CHECK(colour(fade, both) == green && cover(fade, only_first) == 0 && cover(fade, only_second) == solid);
}

// Words of two pages never lie on each other.
void words_do_not_mix() {
    Canvas with_words = first;
    with_words[both] = letters;
    PageFade fade;
    fade.show(1, with_words);
    for (int i = 0; i <= pictures; ++i) {
        fade.step();
    }
    Canvas next = second;
    next[place(82, 50)] = letters;
    fade.show(2, next, PageFade::Kind::through_blue);
    for (int i = 0; i < pictures; ++i) {
        fade.step();
        const bool is_first_half = i < pictures / 2;
        const uint32_t old_word = colour(fade, both);
        const uint32_t new_word = colour(fade, place(82, 50));
        // A letter is brighter than its panel: only the old one in the first half, only the new one in the second.
        CHECK(is_first_half ? old_word > new_word : (new_word & 0xff0000) > (old_word & 0xff0000));
    }
}

void a_second_change_waits() {
    PageFade fade = standing_first_page();
    fade.show(2, second);
    fade.step();
    fade.leave();
    for (int i = 1; i < pictures; ++i) {
        fade.step();
        CHECK(cover(fade, both) == solid);
    }
    fade.step();
    CHECK(fade.is_visible() && cover(fade, both) < solid && cover(fade, both) > solid / 2);
}

// A new row in a list, or the next unit: at once, as on the map.
void the_same_page_changes_at_once() {
    PageFade fade = standing_first_page();
    fade.show(1, second);
    fade.step();
    CHECK(!fade.is_moving() && colour(fade, both) == green && cover(fade, only_first) == 0);
}

// The page of a loaded state: no way in, also not from a page that was up before.
void a_loaded_page_stands_at_once() {
    PageFade fade = standing_first_page();
    fade.show_at_once(2, second);
    fade.step();
    CHECK(!fade.is_moving() && fade.number() == 2);
    CHECK(cover(fade, only_second) == solid && cover(fade, only_first) == 0);
}

} // namespace

int main() {
    comes_and_goes_step_by_step();
    for (const auto kind :
         {PageFade::Kind::together, PageFade::Kind::through_empty_panels, PageFade::Kind::through_blue}) {
        one_page_turns_into_the_other(kind);
    }
    words_do_not_mix();
    a_second_change_waits();
    the_same_page_changes_at_once();
    a_loaded_page_stands_at_once();
    std::puts("dev_battle_unit_fade: PASS");
}
