// A page of ours that jumps from one picture to the next (dev_card_jump.hpp). Authored pictures only, no game data.
#include "dev_card_jump.hpp"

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

using viewer_card_jump::Jump;
using viewer_card_jump::Kind;
using viewer_card_jump::Picture;
using viewer_card_jump::Watch;
using viewer_last_step::Page;

constexpr int width = 384;
constexpr int height = 216;
constexpr uint32_t paper = 0xe7cf92;
constexpr uint32_t panel = 0xa65d41;

// A page with one panel; `x` and `rows` are its place and its height.
Picture page_with_panel(int x, int rows) {
    Picture picture(static_cast<size_t>(width * height), paper);
    for (int y = 40; y < 40 + rows; ++y) {
        for (int i = 0; i < 180; ++i) {
            const int column = x + i;
            if (column >= 0 && column < width) {
                picture[static_cast<size_t>(y * width + column)] = panel;
            }
        }
    }
    return picture;
}

// `percent` of the light is left.
Picture dimmed(Picture picture, int percent) {
    for (uint32_t& pixel : picture) {
        uint32_t result = 0;
        for (int shift = 0; shift <= 16; shift += 8) {
            result |= (pixel >> shift & 0xff) * static_cast<uint32_t>(percent) / 100 << shift;
        }
        pixel = result;
    }
    return picture;
}

void test_a_page_stands_and_then_has_another_form() {
    Watch watch;
    const Picture tall = page_with_panel(10, 150);
    const Picture low = page_with_panel(10, 60);
    for (int i = 0; i < 26; ++i) {
        CHECK(watch.see(Page::fitting, &tall).kind == Kind::none);
    }
    CHECK(watch.see(Page::fitting, &low).kind == Kind::none); // not known before the next picture
    const Jump jump = watch.see(Page::fitting, &low);
    CHECK(jump.kind == Kind::content && jump.stood == 25);
    CHECK(jump.from == Page::fitting && jump.to == Page::fitting);
    CHECK(jump.percent == 90 * 180 * 100 / (width * height));
    CHECK(watch.see(Page::fitting, &low).kind == Kind::none); // told once
}

void test_one_page_after_another_without_a_change_over() {
    Watch watch;
    const Picture shop = page_with_panel(10, 150);
    const Picture items = page_with_panel(200, 150);
    watch.see(Page::shop, &shop);
    watch.see(Page::items, &items);
    const Jump jump = watch.see(Page::items, &items);
    CHECK(jump.kind == Kind::content && jump.from == Page::shop && jump.to == Page::items);
}

void test_a_slide_is_no_jump() {
    Watch watch;
    for (int x = -180; x <= 40; x += 44) {
        const Picture picture = page_with_panel(x, 150);
        CHECK(watch.see(Page::shop, &picture).kind == Kind::none);
    }
    const Picture at_rest = page_with_panel(40, 150);
    for (int i = 0; i < 3; ++i) {
        CHECK(watch.see(Page::shop, &at_rest).kind == Kind::none);
    }
}

void test_a_dissolve_is_no_jump() {
    Watch watch;
    const Picture from(static_cast<size_t>(width * height), 0xffffff);
    watch.see(Page::shop, &from);
    for (uint32_t step = 1; step <= 8; ++step) {
        const uint32_t grey = 255 - step * 255 / 8;
        const Picture picture(from.size(), grey << 16 | grey << 8 | grey);
        CHECK(watch.see(Page::shop, &picture).kind == Kind::none);
    }
}

void test_another_item_is_no_jump() {
    Watch watch;
    const Picture one = page_with_panel(10, 150);
    Picture other = one;
    std::fill(other.begin() + width * 60, other.begin() + width * 88, 0x000000u); // 13 % of the page, as in the Shop
    watch.see(Page::shop, &one);
    watch.see(Page::shop, &other);
    CHECK(watch.see(Page::shop, &other).kind == Kind::none);
}

void test_the_light_goes_down_behind_a_message() {
    Watch watch;
    const Picture page = page_with_panel(10, 150);
    const Picture dark = dimmed(page, 50);
    watch.see(Page::items, &page);
    watch.see(Page::items, &dark);
    CHECK(watch.see(Page::items, &dark).kind == Kind::light);
    watch.see(Page::items, &page);
    CHECK(watch.see(Page::items, &page).kind == Kind::light);
}

void test_a_page_that_comes_or_goes_is_no_question_here() {
    Watch watch;
    const Picture page = page_with_panel(10, 150);
    const Picture low = page_with_panel(10, 60);
    watch.see(Page::shop, &page);
    CHECK(watch.see(Page::none, nullptr).kind == Kind::none);
    CHECK(watch.see(Page::shop, &low).kind == Kind::none);
    CHECK(watch.see(Page::shop, &low).kind == Kind::none);
}

} // namespace

int main() {
    test_a_page_stands_and_then_has_another_form();
    test_one_page_after_another_without_a_change_over();
    test_a_slide_is_no_jump();
    test_a_dissolve_is_no_jump();
    test_another_item_is_no_jump();
    test_the_light_goes_down_behind_a_message();
    test_a_page_that_comes_or_goes_is_no_question_here();
    std::puts("dev_card_jump: PASS");
    return 0;
}
