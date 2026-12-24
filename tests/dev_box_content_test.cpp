// Help on Set Abilities and Ability Info keeps everything that stands in the game's box: letters and element signs.
// The pictures here are made up; the box has the place and colours of the DS one.
#include "dev_ability_card_state.hpp"
#include "dev_box_content.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

#define CHECK(condition)                                                         \
    do {                                                                         \
        if (!(condition)) {                                                      \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);         \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

namespace {

namespace abilities = viewer_ability_cards;
using viewer_layout::Rect;
using Picture = std::vector<uint32_t>;

constexpr int screen_width = 256;
constexpr int screen_height = 192;
constexpr uint32_t scene = 0x5a6b4c;
constexpr uint32_t ground = 0x247d86, light_line = 0x75dfd7, corner = 0x000102;
constexpr uint32_t letter = 0xcfe7df, outline = 0x1c243c;
// The sign of water has these colours, none of them is a letter's.
constexpr uint32_t sign_colours[] = {0x1c343c, 0x0075ff, 0x1c45be, 0x24bee7, 0x86efdf, 0x14140c};
constexpr int sign_size = 12;

constexpr Rect found_box{4, 6, 248, 52}; // as message_box() finds it, with the light line and the corners
constexpr Rect sign{36, 25, sign_size, sign_size};
constexpr Rect word_place{8, 10, 40, 9};

void fill(Picture& screen, Rect area, uint32_t colour) {
    for (int y = area.y; y < area.y + area.h; ++y) {
        std::fill_n(screen.begin() + y * screen_width + area.x, area.w, colour);
    }
}

Picture screen_with_help() {
    Picture screen(screen_width * screen_height, scene);
    fill(screen, found_box, ground);
    fill(screen, {found_box.x, found_box.y, found_box.w, 1}, light_line);
    fill(screen, {found_box.x, found_box.y, 1, found_box.h}, light_line);
    fill(screen, {found_box.x + found_box.w - 1, found_box.y + found_box.h - 1, 1, 1}, corner);
    fill(screen, word_place, outline);
    fill(screen, {word_place.x + 1, word_place.y + 1, word_place.w - 2, word_place.h - 2}, letter);
    for (int row = 0; row < sign_size; ++row) {
        fill(screen, {sign.x, sign.y + row, sign.w, 1}, sign_colours[row % 6]);
    }
    return screen;
}

int count(const Picture& page, uint32_t colour) {
    return static_cast<int>(std::count(page.begin(), page.end(), colour));
}

void check_page(const Picture& page) {
    for (uint32_t colour : sign_colours) {
        CHECK(count(page, colour) == sign_size * sign_size / 6);
    }
    CHECK(count(page, letter) == (word_place.w - 2) * (word_place.h - 2));
    CHECK(count(page, corner) == 0);
    CHECK(count(page, scene) == 0);
}

} // namespace

int main() {
    const Picture screen = screen_with_help();

    Picture set_abilities(viewer_clan::width * viewer_clan::height);
    abilities::draw_help(set_abilities, screen.data(), found_box, true);
    check_page(set_abilities);

    Picture ability_info(viewer_clan::width * viewer_clan::height);
    abilities::pages::Places places;
    places.gear = {119, 27, 133, 86};
    abilities::pages::help(ability_info, screen.data(), found_box, places);
    check_page(ability_info);

    // The Shop's Help box has another ground.
    CHECK(!viewer_box_content::is_in_red_box(0xff963c2c));
    CHECK(viewer_box_content::is_in_red_box(sign_colours[0]));

    std::puts("dev box content: all checks passed");
}
