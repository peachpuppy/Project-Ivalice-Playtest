// The page of a quest shows everything the DS shows on it, not only its letters. The colours, sizes and places are those of
// recorded pages; the pictures themselves are drawn here with plain shapes.
#include "dev_pub_cards.hpp"

#include <cstdio>
#include <cstdint>
#include <vector>

using namespace viewer_pub_cards;

namespace {

int failures = 0;

void check(bool is_true, const char* what) {
    if (is_true) return;
    std::printf("Quest page content: %s\n", what);
    ++failures;
}

constexpr uint32_t letter_ink = 0xdfd7cf, letter_edge = 0x3c1c1c;
constexpr uint32_t icon_outline = 0x002445, icon_blue = 0x34dff7, icon_brown = 0xa6553c; // the last is a ground colour too
constexpr uint32_t reward_bar = 0x96342c, greyed_name = 0xdf7d4d;
constexpr uint32_t card_dark = 0x963c2c, card_light = 0xd77d41, card_outline = 0x1c0c0c;

struct DsScreen {
    std::vector<uint32_t> pixels = std::vector<uint32_t>(256 * 192, 0xc79655); // the paper behind the page

    void fill(int x, int y, int w, int h, uint32_t colour) {
        for (int row = y; row < std::min(y + h, 192); ++row) {
            for (int column = x; column < std::min(x + w, 256); ++column) {
                pixels[static_cast<size_t>(row * 256 + column)] = colour;
            }
        }
    }
};

// The empty page, `down_by` rows below its place. The picture behind shines through: its ground has many colours.
DsScreen empty_page(int down_by = 0) {
    constexpr uint32_t ground[]{0x9e4934, 0xa65138, 0xae5538, 0xba5d38, 0xc36955};
    DsScreen screen;
    for (int y = 33 + down_by; y < std::min(172 + down_by, 192); ++y) {
        for (int x = 5; x < 252; ++x) screen.fill(x, y, 1, 1, ground[(x / 7 + y / 5) % 5]);
    }
    return screen;
}

Canvas draw(const DsScreen& screen, int down_by = 0) {
    Canvas canvas;
    Layout touches;
    draw_notice(DsPicture{screen.pixels.data()}, canvas, touches, {true, 0, 0}, {true, 0, down_by});
    return canvas;
}

uint32_t pixel_at(const Canvas& canvas, int x, int y) { return canvas[static_cast<size_t>(y * width + x)]; }

void test_talents_and_rewards_are_copied() {
    DsScreen screen = empty_page();
    screen.fill(118, 110, 16, 16, icon_outline);
    screen.fill(120, 112, 12, 12, icon_blue);
    screen.fill(123, 115, 4, 4, icon_brown);
    screen.fill(136, 114, 40, 7, greyed_name);
    screen.fill(71, 60, 136, 11, reward_bar);
    const Canvas canvas = draw(screen);
    check(pixel_at(canvas, 118, 110 + notice_shift) == icon_outline, "the picture of a talent has its outline");
    check(pixel_at(canvas, 121, 113 + notice_shift) == icon_blue, "the picture of a talent is there");
    check(pixel_at(canvas, 124, 116 + notice_shift) == icon_brown, "no hole where a picture has a colour of the ground");
    check(pixel_at(canvas, 150, 117 + notice_shift) == greyed_name, "a talent that is not required stands there in grey");
    check(pixel_at(canvas, 100, 65 + notice_shift) == reward_bar, "the bar behind a reward is there");
}

void test_ground_is_not_copied() {
    DsScreen screen = empty_page();
    screen.fill(20, 40, 8, 9, letter_edge); // an "o": ground inside a letter
    screen.fill(21, 41, 6, 7, letter_ink);
    screen.fill(22, 42, 4, 5, letter_edge);
    screen.fill(23, 43, 2, 3, 0xae5538);
    const Canvas canvas = draw(screen);
    check(pixel_at(canvas, 21, 43 + notice_shift) == letter_ink, "the letter is there");
    check(pixel_at(canvas, 23, 44 + notice_shift) == panel_colour, "inside a letter is our own ground");
    int copied = 0;
    for (int y = 60; y < 160; ++y) {
        for (int x = 8; x < 240; ++x) copied += pixel_at(canvas, x, y) != panel_colour;
    }
    check(copied == 0, "the ground of the DS page stays away");
}

void draw_destination(DsScreen& screen, int down_by) {
    screen.fill(17, 37 + down_by, 228, 32, card_outline);
    screen.fill(18, 38 + down_by, 226, 30, card_dark);
    screen.fill(48, 53 + down_by, 196, 15, card_light);
}

void test_destination_is_whole_and_slides_with_the_page() {
    for (const int down_by : {0, 11, 64}) {
        DsScreen screen = empty_page(down_by);
        draw_destination(screen, down_by);
        const Canvas canvas = draw(screen, down_by);
        const int row = 37 + notice_shift + Offset{true, 0, down_by}.card_rise();
        check(pixel_at(canvas, 17, row) == card_outline, "the card of the destination has its outline");
        check(pixel_at(canvas, 244, row + 5) == card_outline, "the card of the destination is whole up to its right edge");
        check(pixel_at(canvas, 30, row + 5) == card_dark, "the card keeps its dark colour while it slides");
        check(pixel_at(canvas, 200, row + 20) == card_light, "the card keeps its light colour while it slides");
    }
}

void test_scroll_bar_stands_only_at_the_right() {
    DsScreen screen = empty_page();
    screen.fill(241, 52, 8, 80, viewer_scroll_bar::brown.thumb);
    screen.fill(241, 132, 8, 14, viewer_scroll_bar::brown.track);
    const Canvas canvas = draw(screen);
    check(pixel_at(canvas, 242, 80 + notice_shift) == panel_colour, "no second scroll bar at its place on the DS");
    check(pixel_at(canvas, 242 + added_columns - 1, 80 + notice_shift) == viewer_scroll_bar::brown.thumb,
          "the scroll bar stands at the right");
}

} // namespace

int main() {
    test_talents_and_rewards_are_copied();
    test_ground_is_not_copied();
    test_destination_is_whole_and_slides_with_the_page();
    test_scroll_bar_stands_only_at_the_right();
    if (failures) return 1;
    std::puts("Quest page content passed");
    return 0;
}
