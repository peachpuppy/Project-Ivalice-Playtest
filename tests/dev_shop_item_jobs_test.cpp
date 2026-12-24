// Shop, Item Info (R) with the jobs table (L): the table stands on our page, the panel beside it shows the item with its
// abilities, and the marked one follows Up and Down. Authored pixels only.
#include "dev_shop_card_state.hpp"
#include "item_info_picture.hpp"
#include "item_list_picture.hpp"
#include "new_item_sign_picture.hpp"

#include <cstdio>
#include <string>

using namespace item_info_picture;
using item_list_picture::item_page;
using item_list_picture::shop_list;
namespace panel = viewer_item_ability_panel;
namespace shop = viewer_shop_cards;

namespace {

constexpr int resting_x = shop::settled_info_left;

int failures = 0;

void check(bool passed, int line) {
    if (!passed) {
        ++failures;
        std::printf("check failed at line %d\n", line);
    }
}
#define CHECK(condition) check((condition), __LINE__)

struct Shop {
    viewer_shop_list_page::State state;
    viewer_shop::Tracker merchant;
    viewer_law::Assets assets;
    Canvas room = Canvas(342 * 192, 0x234567);

    Shop() {
        assets.font.chars = {0x2603};
        assets.font.width = {1};
        assets.font.image.assign(16, 0);
        merchant.visit = {1, viewer_shop::Mode::sell};
        merchant.detail_ready = true;
        merchant.stock_info_open = true;
        merchant.item.ok = true;
        merchant.item.ability_count = 2;
        show(item_page(), Canvas(256 * 192, 0xa24938));
        show(item_page(), shop_list());
    }

    const Canvas& show(const Canvas& upper, const Canvas& lower) {
        state.update(upper.data(), lower.data(), room.data(), 342, merchant, assets);
        return state.canvas;
    }

    // One page dissolves into the other.
    const Canvas& show_until_still(const Canvas& upper, const Canvas& lower) {
        for (int picture = 0; picture < item_list_picture::pictures_of_a_change; ++picture) {
            show(upper, lower);
        }
        return state.canvas;
    }
};

Canvas info_with_mark(int marked) {
    return item_info({{{40}, 30}, {{40}, 30}}, marked, shop_letter);
}

// The first row of the page's marked ability, or -1.
int marked_y(const Canvas& page) {
    const auto found = std::find(page.begin(), page.end(), panel::marked_brown);
    return found == page.end() ? -1 : static_cast<int>(found - page.begin()) / shop::width;
}

void test_jobs_open_beside_item_info() {
    Shop shop;
    const Canvas jobs = jobs_with_a_marked_one();
    const Canvas info = shop.show_until_still(item_page(), info_with_mark(0));
    CHECK(!has_jobs_table(info));
    const Canvas with_jobs = shop.show_until_still(jobs, info_with_mark(0));
    CHECK(has_jobs_table(with_jobs));
    CHECK(std::count(with_jobs.begin(), with_jobs.end(), panel::text_gold) > 0);
    CHECK(shop.state.hits.pieces.size() >= 2);

    const int first = marked_y(with_jobs);
    const int second = marked_y(shop.show(jobs, info_with_mark(1)));
    CHECK(first > 0 && second > first);
    CHECK(shop.show(jobs, info_with_mark(0)) == with_jobs);
    CHECK(shop.show_until_still(item_page(), info_with_mark(0)) == info);
}

// R changes only the panel on the left, the title and the buttons: the table and the description stay as they are.
void test_item_info_leaves_the_table_in_its_place() {
    namespace jobs_page = viewer_list_with_jobs;
    Shop shop;
    const Canvas jobs = jobs_with_a_marked_one();
    const Canvas list = shop.show_until_still(jobs, shop_list());
    const Canvas info = shop.show(jobs, info_with_mark(0));
    constexpr Rect panel_area = jobs_page::open.panel;
    constexpr int buttons_y = 195;
    for (int y = panel_area.y; y < buttons_y; ++y) {
        for (int x = 0; x < shop::width; ++x) {
            const bool is_in_panel = x < panel_area.x + panel_area.w && y < panel_area.y + panel_area.h;
            const size_t place = static_cast<size_t>(y * shop::width + x);
            if (!is_in_panel && list[place] != info[place]) {
                CHECK(!"something beside the panel changed");
                return;
            }
        }
    }
}

// R changes the panel beside the table over several pictures, there and back.
void test_the_panel_beside_the_jobs_changes_softly() {
    Shop shop;
    const Canvas jobs = jobs_with_a_marked_one();
    Canvas before = shop.show_until_still(jobs, shop_list());
    for (const Canvas& lower : {info_with_mark(0), shop_list()}) {
        for (int picture = 0; picture < item_list_picture::pictures_of_a_change; ++picture) {
            const Canvas after = shop.show(jobs, lower);
            CHECK(item_list_picture::is_soft_step(before, after));
            before = after;
        }
    }
}

// R brings the list back, and the game's strip of categories comes down once more over eleven pictures (recorded: run wb2,
// 4425 to 4435). The strip of our page is there all the time and does not move.
void test_the_strip_of_categories_stands_still_after_r() {
    const auto list_with_strip = [](int rows_above_its_place) {
        constexpr uint32_t strip_ground = 0x752c24;
        constexpr uint32_t strip_letter = 0xffffff;
        Canvas screen = shop_list();
        const int top = shop::category_top - rows_above_its_place;
        const auto paint_row = [&](int y, int x, int columns, uint32_t colour) {
            if (y >= 0) {
                paint_area(screen, {x, y, columns, 1}, colour);
            }
        };
        for (int row = 0; row < shop::category_rows; ++row) {
            paint_row(top + row, 0, 256, strip_ground);
        }
        for (int row = 4; row < 11; ++row) {
            paint_row(top + row, 30, 60, strip_letter);
        }
        paint_row(top - 1, 0, 256, 0);
        paint_row(top + shop::category_rows, 0, 256, 0);
        return screen;
    };
    Shop shop;
    Shop shop_with_strip_in_place;
    for (Shop* each : {&shop, &shop_with_strip_in_place}) {
        each->show_until_still(item_page(), list_with_strip(0));
        each->show_until_still(item_page(), info_with_mark(0));
    }
    for (int rows_above = 7; rows_above >= 0; --rows_above) {
        const Canvas page = shop.show(item_page(), list_with_strip(rows_above));
        CHECK(page == shop_with_strip_in_place.show(item_page(), list_with_strip(0)));
    }
}

// B takes the game's panel away before the list is back: our list comes softly all the same.
void test_the_list_comes_back_softly_after_b() {
    Shop shop;
    const Canvas jobs = jobs_with_a_marked_one();
    const Canvas empty_room(256 * 192, 0xa24938);
    const Canvas list = shop.show_until_still(jobs, shop_list());
    Canvas before = shop.show_until_still(jobs, info_with_mark(0));
    for (int picture = 0; picture < item_list_picture::pictures_of_a_change; ++picture) {
        const Canvas after = shop.show(jobs, empty_room);
        CHECK(item_list_picture::is_soft_step(before, after));
        before = after;
    }
    CHECK(before == list);
}

// The game's "!" before a row ends in the first column of the item's picture. That column is not the picture's.
void test_the_sign_before_a_row_is_no_part_of_the_picture() {
    constexpr uint32_t outline = 0x14140c;
    constexpr int row_y = viewer_shop::list_icon_y + viewer_shop::list_row_h;
    for (const bool has_sign : {false, true}) {
        Shop shop;
        shop.assets.icons.rgb = {0, outline, 0x9eefe7}; // the first colour of a palette is "nothing"
        Canvas list = shop_list();
        paint_area(list, {13, row_y, 1, 8}, outline);
        paint_area(list, {20, row_y, 1, 8}, 0x9eefe7);
        if (has_sign) {
            paint_area(list, {9, row_y + 3, 3, 3}, 0xffbe3c);
        }
        const Canvas jobs = jobs_with_a_marked_one();
        shop.show(item_page(), list);
        const Canvas page = shop.show_until_still(jobs, info_with_mark(0));
        const auto column = [&](int x) {
            return page[static_cast<size_t>((panel::on_tall_card.y + 6) * shop::width + panel::on_tall_card.icon_x() + x)];
        };
        CHECK((column(0) == panel::panel_brown) == has_sign);
        CHECK(column(7) != panel::panel_brown);

        Canvas row(viewer_clan::width * viewer_clan::height, 0);
        shop::stock_icon(list.data(), row, shop.assets, row_y, 40, 50);
        CHECK((row[50 * viewer_clan::width + 40] == 0) == has_sign);
        CHECK(row[50 * viewer_clan::width + 47] == 0x9eefe7);
    }
}

void test_the_sign_before_a_row_is_whole() {
    constexpr const auto& colours = shop::StockRows::colours;
    constexpr int row_y = viewer_shop::list_icon_y + viewer_shop::list_row_h;
    for (const int chosen : {0, 1}) {
        Canvas list = item_list_picture::shop_list(chosen);
        new_item_sign_picture::paint_full_name(list, row_y, shop_letter);
        Canvas list_with_sign = list;
        new_item_sign_picture::paint_sign(list_with_sign, row_y);
        for (const Canvas& upper : {item_page(), jobs_with_a_marked_one()}) {
            Shop shop;
            const Canvas without = shop.show_until_still(upper, list);
            const Canvas page = shop.show_until_still(upper, list_with_sign);
            const auto sign = new_item_sign_picture::whole_sign(page);
            CHECK(sign && new_item_sign_picture::stands_on_bare_panel(without, *sign, colours.panel, colours.mark));
        }
    }
}

// Help on Item Info keeps the whole text: the sign of an element, and letters up to the edges of the game's box.
void test_help_shows_all_that_stands_in_the_box() {
    constexpr uint32_t box_ground = 0x963c2c;
    constexpr uint32_t element_sign = 0x34a2ff;
    Canvas empty_box = info_with_mark(0);
    paint_area(empty_box, {5, 7, 247, 48}, box_ground);
    Canvas full_box = empty_box;
    paint_area(full_box, {120, 14, 9, 9}, element_sign);
    paint_area(full_box, {6, 14, 1, 8}, shop_letter);
    paint_area(full_box, {250, 14, 1, 8}, shop_letter);

    Shop shop;
    const Canvas without_text = shop.show_until_still(item_page(), empty_box);
    const Canvas page = shop.show_until_still(item_page(), full_box);
    CHECK(std::count(page.begin(), page.end(), element_sign) == 9 * 9);
    int changed = 0;
    for (size_t place = 0; place < page.size(); ++place) {
        changed += page[place] != without_text[place];
    }
    CHECK(changed == 9 * 9 + 2 * 8);
}

} // namespace

int main() {
    static_assert(resting_x == 113);
    test_jobs_open_beside_item_info();
    test_item_info_leaves_the_table_in_its_place();
    test_the_panel_beside_the_jobs_changes_softly();
    test_the_strip_of_categories_stands_still_after_r();
    test_the_list_comes_back_softly_after_b();
    test_the_sign_before_a_row_is_no_part_of_the_picture();
    test_the_sign_before_a_row_is_whole();
    test_help_shows_all_that_stands_in_the_box();
    if (failures > 0) {
        return 1;
    }
    std::puts("dev_shop_item_jobs: PASS");
    return 0;
}
