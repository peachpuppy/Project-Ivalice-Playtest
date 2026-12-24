// Parts that the game brings in after the page fade in at their own place (runtime/dev_late_parts.hpp).
#include "dev_late_parts.hpp"
#include <cstdio>

using viewer_pages::Dissolve;
using viewer_pages::LateParts;
using Canvas = LateParts::Canvas;
using Rect = LateParts::Rect;

namespace {

constexpr int width = Dissolve::canvas_width, height = Dissolve::canvas_height;
constexpr Rect button{332, 182, 41, 19}, panel{5, 22, 240, 43};
constexpr uint32_t paper = 0x000000, ink = 0x808080;

uint32_t at(const Canvas& canvas, int x, int y) { return canvas[size_t(y) * width + x]; }

Canvas page_with(std::initializer_list<Rect> parts, uint32_t elsewhere = paper) {
    Canvas page(size_t(width) * height, elsewhere);
    for (const Rect& part : parts) {
        for (int y = part.y; y < part.y + part.h; ++y) {
            for (int x = part.x; x < part.x + part.w; ++x) page[size_t(y) * width + x] = ink;
        }
    }
    return page;
}

// One picture, as the page draws it: the finished page first, then what is still fading in.
void next(LateParts& late, Canvas& shown, const Canvas& page, std::vector<Rect> complete, bool is_same_page = true) {
    late.next_picture(is_same_page, shown, std::move(complete));
    shown = page;
    late.draw(shown);
}

bool test_a_late_part_fades_in_at_its_place_only() {
    LateParts late;
    Canvas shown = page_with({});
    next(late, shown, page_with({}), {}, false);
    for (int picture = 1; picture <= Dissolve::pictures; ++picture) {
        const uint32_t elsewhere = 0x010101u * uint32_t(picture); // a unit that walks beside the button
        next(late, shown, page_with({button}, elsewhere), {button});
        const uint32_t expected = 0x101010u * uint32_t(picture);
        if (at(shown, 350, 190) != expected || at(shown, 100, 100) != elsewhere) return false;
    }
    return true;
}

bool test_a_second_late_part_does_not_make_the_first_one_jump() {
    LateParts late;
    Canvas shown = page_with({});
    next(late, shown, page_with({}), {}, false);
    next(late, shown, page_with({button}), {button});
    uint32_t previous = at(shown, 350, 190) & 255;
    for (int picture = 1; picture <= Dissolve::pictures; ++picture) {
        next(late, shown, page_with({button, panel}), {button, panel});
        const uint32_t now = at(shown, 350, 190) & 255;
        if (now < previous || now > previous + 16) return false;
        previous = now;
    }
    return previous == (ink & 255) && at(shown, 100, 40) == ink;
}

bool test_a_part_that_leaves_fades_out_at_its_place_only() {
    LateParts late;
    Canvas shown = page_with({});
    next(late, shown, page_with({button}), {button}, false);
    for (int picture = 1; picture <= Dissolve::pictures; ++picture) {
        const uint32_t elsewhere = 0x010101u * uint32_t(picture);
        next(late, shown, page_with({}, elsewhere), {});
        const int ink_left = 0x80 - 0x10 * picture, new_ground = picture * picture / Dissolve::pictures;
        const int in_button = int(at(shown, 350, 190) & 255), expected = ink_left + new_ground;
        if (in_button + 1 < expected || in_button > expected + 1 || at(shown, 100, 100) != elsewhere) return false;
    }
    return true;
}

bool test_nothing_is_late_on_another_page() {
    LateParts late;
    Canvas shown = page_with({});
    next(late, shown, page_with({}), {}, false);
    next(late, shown, page_with({button}), {button}, false);
    return at(shown, 350, 190) == ink;
}

} // namespace

int main() {
    const bool passed = test_a_late_part_fades_in_at_its_place_only() &&
                        test_a_second_late_part_does_not_make_the_first_one_jump() &&
                        test_a_part_that_leaves_fades_out_at_its_place_only() && test_nothing_is_late_on_another_page();
    std::printf("dev_late_parts: %s\n", passed ? "PASS" : "FAIL");
    return passed ? 0 : 1;
}
