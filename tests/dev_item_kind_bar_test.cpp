// The bar with the kinds of items: every icon and both arrows are whole on our pages, and nothing behind them is.
#include "dev_party_equipment_cards.hpp"
#include "kind_bar_picture.hpp"
#include <cstdio>

using kind_bar_picture::Bar;
using kind_bar_picture::Picture;

namespace {

constexpr uint32_t paper = 0x123456;
constexpr size_t card_pixels = static_cast<size_t>(viewer_clan::width * viewer_clan::height);

int failures = 0;

void check(bool passed, int line, const Bar& bar) {
    if (passed) {
        return;
    }
    if (++failures <= 10) {
        std::printf("line %d: %d icons, icon %d chosen\n", line, bar.icon_count, bar.chosen_icon);
    }
}

uint32_t card_at(const viewer_item_cards::Canvas& card, int x, int y) {
    return card[static_cast<size_t>(y * viewer_clan::width + x)];
}

void test_first_icon_is_found(const Bar& bar) {
    const Picture picture(bar);
    const viewer_kind_bar::KindBar found(picture.pixels.data());
    check(found.has_icons() && found.first_icon() == bar.first_icon, __LINE__, bar);
}

// Also covers the grey middle of the arrows' cross and their shadow, which used to be left out.
void test_item_list_header(const Bar& bar) {
    const Picture picture(bar);
    viewer_item_cards::Canvas card(card_pixels, paper);
    viewer_clan::Layout touch_places;
    viewer_item_cards::Painter{card, touch_places, nullptr}.draw_header(picture.pixels.data());

    for (int y = 0; y <= 20; ++y) {
        for (int x = 0; x < 256; ++x) {
            const bool is_name = x >= 21 && x < bar.first_icon;
            if (is_name) {
                continue;
            }
            const uint32_t pixel = picture.at(x, y);
            const uint32_t expected = kind_bar_picture::is_background(pixel) ? paper : pixel;
            const int card_x = x < 21 ? x + 18 : x + 105;
            check(card_at(card, card_x, y + 19) == expected, __LINE__, bar);
        }
    }

    const auto touch = viewer_clan::touch(touch_places, viewer_clan::width, viewer_clan::height, bar.first_icon + 107, 30);
    check(touch.x == bar.first_icon + 2 && touch.y >= 192 + 4 && touch.y < 192 + 18, __LINE__, bar);
}

void test_change_equipment_header(const Bar& bar) {
    const Picture picture(bar);
    viewer_item_cards::Canvas card(card_pixels, paper);
    viewer_clan::Layout touch_places;
    viewer_party_equipment::inventory_header(card, touch_places, picture.pixels.data(), false);

    for (int y = 0; y <= 20; ++y) {
        for (int x = 0; x < 256; ++x) {
            const uint32_t pixel = picture.at(x, y);
            if (kind_bar_picture::is_background(pixel)) {
                continue;
            }
            const int card_x = x <= bar.last_name_column ? x + 137 : x + 122;
            check(card_at(card, card_x, y + 2) == pixel, __LINE__, bar);
        }
    }

    const auto touch = viewer_clan::touch(touch_places, viewer_clan::width, viewer_clan::height, bar.first_icon + 124, 12);
    check(touch.x == bar.first_icon + 2, __LINE__, bar);
}

void test_screen_without_a_bar() {
    const std::vector<uint32_t> list_ground(256 * 192, 0x3865ba);
    check(!viewer_kind_bar::KindBar(list_ground.data()).has_icons(), __LINE__, Bar{});
}

int first_icon_for(int icon_count) {
    if (icon_count == 8) {
        return 115;
    }
    if (icon_count == 7) {
        return 129;
    }
    return 232 - 15 * icon_count;
}

} // namespace

int main() {
    for (int icon_count = 1; icon_count <= 8; ++icon_count) {
        for (int chosen_icon = 0; chosen_icon < icon_count; ++chosen_icon) {
            for (const bool arrows_swung_out : {false, true}) {
                Bar bar;
                bar.icon_count = icon_count;
                bar.first_icon = first_icon_for(icon_count);
                bar.chosen_icon = chosen_icon;
                bar.arrows_swung_out = arrows_swung_out;

                test_first_icon_is_found(bar);
                test_item_list_header(bar);
                // Change Equipment has no eighth kind: nobody can wear an item of the last one.
                if (icon_count < 8) {
                    test_change_equipment_header(bar);
                }
            }
        }
    }
    test_screen_without_a_bar();

    if (failures > 0) {
        std::printf("dev_item_kind_bar: %d checks failed\n", failures);
        return 1;
    }
    std::puts("dev_item_kind_bar: PASS");
    return 0;
}
