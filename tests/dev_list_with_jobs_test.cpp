// The list with the jobs table beside it (L), in the shop and in the Item List: the card grows and shrinks evenly while
// the game changes its upper screen, all four rows are whole, and a click lands where it was aimed. Authored pixels only.
#include "dev_item_cards.hpp"
#include "dev_shop_card_state.hpp"
#include "item_list_picture.hpp"
#include "message_window_memory.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace item_info_picture;
using namespace item_list_picture;
namespace jobs_page = viewer_list_with_jobs;

namespace {

constexpr int width = viewer_clan::width;
constexpr uint32_t title_bar_brown = 0x813e2c;
constexpr uint32_t picture_colour = 0x9eefe7;

int failures = 0;

void check(bool passed, int line) {
    if (!passed) {
        ++failures;
        std::printf("check failed at line %d\n", line);
    }
}
#define CHECK(condition) check((condition), __LINE__)

uint32_t at(const Canvas& page, int x, int y) {
    return page[static_cast<size_t>(y * width + x)];
}

// What the DS shows on its upper screen after L: the item's page goes, the screen is dark, the jobs table comes.
std::vector<Canvas> upper_screens_after_l(const Canvas& from, const Canvas& to) {
    constexpr int fading_pictures = 10;
    std::vector<Canvas> screens;
    for (int picture = 1; picture <= fading_pictures; ++picture) {
        screens.push_back(faded(from, 256 - 256 * picture / fading_pictures));
    }
    screens.insert(screens.end(), fading_pictures, Canvas(256 * 192, 0));
    for (int picture = 1; picture <= fading_pictures; ++picture) {
        screens.push_back(faded(to, 256 * picture / fading_pictures));
    }
    screens.insert(screens.end(), pictures_of_a_change - fading_pictures, to);
    return screens;
}

// A DS list whose rows have a picture and numbers, with a scroll bar.
struct DsList {
    Canvas screen;
    int row_y;
    int row_step;
    Rect scroll_bar; // of the track with the thumb, without the arrows
};

void add_rows_and_scroll_bar(DsList& list, int picture_x, std::initializer_list<int> number_columns,
                             uint32_t number_colour, const jobs_page::Colours& colours) {
    for (int row = 0; row < jobs_page::list_rows; ++row) {
        const int y = list.row_y + row * list.row_step;
        paint_area(list.screen, {picture_x, y, 16, 16}, picture_colour);
        for (const int x : number_columns) {
            paint_area(list.screen, {x, y + 5, 6, 8}, number_colour);
        }
    }
    const Rect& track = list.scroll_bar;
    paint_area(list.screen, track, colours.scroll_track);
    paint_area(list.screen, {track.x, track.y, track.w, track.h / 3}, colours.scroll_thumb);
    constexpr int arrow_rows = viewer_scroll_bar::arrow_rows;
    for (int row = 0; row < arrow_rows; ++row) {
        const int half_width = std::min(row + 1, 6); // as in the game: from 2 to 12 columns
        const Rect upper_line{track.x + 4 - half_width, track.y - arrow_rows - 1 + row, 2 * half_width, 1};
        const Rect lower_line{upper_line.x, track.y + track.h + arrow_rows - row, upper_line.w, 1};
        paint_area(list.screen, upper_line, viewer_scroll_bar::arrow_colour);
        paint_area(list.screen, lower_line, viewer_scroll_bar::arrow_colour);
    }
}

struct Shop {
    static constexpr const char* name = "shop";
    viewer_shop_list_page::State state;
    viewer_shop::Tracker merchant;
    viewer_law::Assets assets;
    Canvas room = Canvas(342 * 192, 0x234567);

    Shop() {
        assets.font.chars = {0x2603};
        assets.font.width = {1};
        assets.font.image.assign(16, 0);
        assets.icons.rgb = {0, picture_colour, 0x14140c}; // the first colour of a palette is "nothing"
        merchant.visit = {1, viewer_shop::Mode::sell};
        merchant.detail_ready = true;
        merchant.stock_info_open = true;
        merchant.item.ok = true;
        merchant.item.ability_count = 2;
        show(item_page(), Canvas(256 * 192, 0xa24938));
        show(item_page(), list(1).screen);
    }

    static DsList list(int chosen_row) {
        DsList list{shop_list(chosen_row), viewer_shop::list_icon_y, viewer_shop::list_row_h, {240, 45, 8, 52}};
        add_rows_and_scroll_bar(list, viewer_shop::list_icon_x, {150, 190, 220}, 0xffffe7,
                                viewer_shop_cards::StockRows::colours);
        return list;
    }

    static Canvas item_info() { return item_info_picture::item_info({{{40}}, {{40}}}, 0, shop_letter); }

    const Canvas& show(const Canvas& upper, const Canvas& lower, const uint8_t* ram = nullptr) {
        state.update(upper.data(), lower.data(), room.data(), 342, merchant, assets, ram);
        return state.canvas;
    }
    const viewer_clan::Layout& touch_areas() const { return state.hits; }
};

struct ItemList {
    static constexpr const char* name = "Item List";
    viewer_item_cards::State state;
    viewer_shop::Tracker tracker;

    ItemList() {
        tracker.unit_list = true;
        show(item_page(), list(1).screen);
    }

    static DsList list(int chosen_row) {
        DsList list{item_list(chosen_row), 39, 18, {231, 45, 8, 57}};
        for (int row = 0; row < jobs_page::list_rows; ++row) {
            paint_area(list.screen, {50, list.row_y + 5 + row * list.row_step, 40, 6}, letter);
        }
        add_rows_and_scroll_bar(list, 30, {170, 206}, letter, viewer_item_cards::ItemRows::colours);
        return list;
    }

    static Canvas item_info() { return item_info_picture::item_info({{{40}}, {{40}}}, 0); }

    const Canvas& show(const Canvas& upper, const Canvas& lower) {
        state.update(upper.data(), lower.data(), tracker, nullptr);
        return state.canvas;
    }
    const viewer_clan::Layout& touch_areas() const { return state.hits; }
};

// The first row of the title bar, near the middle of the page where nothing stands on it.
int title_bar_y(const Canvas& page) {
    for (int y = 0; y < viewer_clan::height; ++y) {
        if (at(page, 40, y) == title_bar_brown) {
            return y;
        }
    }
    return -1;
}

// One way only, and never more than `largest_step` from one picture to the next.
bool is_even(int from, const std::vector<int>& places, int to, int largest_step) {
    int before = from;
    for (const int place : places) {
        const int step = place - before;
        if (std::abs(step) > largest_step || (step != 0 && (step > 0) != (to > from))) {
            return false;
        }
        before = place;
    }
    return before == to;
}

template <class Page>
void test_card_grows_and_shrinks_evenly(const Canvas& lower) {
    Page page;
    for (int picture = 0; picture < pictures_of_a_change; ++picture) {
        page.show(item_page(), lower); // Item Info dissolves into the page that the list was on
    }
    const Canvas closed = page.show(item_page(), lower);
    const int closed_title_y = title_bar_y(closed);
    constexpr int largest_step = 3;

    std::vector<int> title_places;
    for (const Canvas& upper : upper_screens_after_l(item_page(), jobs_with_a_marked_one())) {
        title_places.push_back(title_bar_y(page.show(upper, lower)));
    }
    CHECK(closed_title_y > jobs_page::open.title_bar.y);
    CHECK(is_even(closed_title_y, title_places, jobs_page::open.title_bar.y, largest_step));
    const Canvas open = page.show(jobs_with_a_marked_one(), lower);
    CHECK(has_jobs_table(open));

    title_places.clear();
    for (const Canvas& upper : upper_screens_after_l(jobs_with_a_marked_one(), item_page())) {
        title_places.push_back(title_bar_y(page.show(upper, lower)));
    }
    CHECK(is_even(jobs_page::open.title_bar.y, title_places, closed_title_y, largest_step));
    CHECK(page.show(item_page(), lower) == closed);
}

// The panel with the list first gets its height, then it makes room for the table.
void test_panel_makes_room_evenly() {
    constexpr int largest_step = 6;
    const jobs_page::Places& closed = viewer_item_cards::ItemRows::places;
    jobs_page::Motion motion;
    std::vector<int> widths;
    std::vector<int> heights;
    for (const Canvas& upper : upper_screens_after_l(item_page(), jobs_with_a_marked_one())) {
        motion.follow(upper.data());
        const jobs_page::Places now = jobs_page::between(closed, motion);
        widths.push_back(now.panel.w);
        heights.push_back(now.panel.y);
        CHECK(now.panel.w == closed.panel.w || now.panel.y == jobs_page::open.panel.y);
        CHECK(motion.has_full_height() == (now.panel.y == jobs_page::open.panel.y));
    }
    CHECK(is_even(closed.panel.w, widths, jobs_page::open.panel.w, largest_step));
    CHECK(is_even(closed.panel.y, heights, jobs_page::open.panel.y, largest_step));
}

// L again before the table has come: the card turns round where it is.
template <class Page>
void test_card_turns_round_on_the_way() {
    Page page;
    const Canvas list = Page::list(1).screen;
    const Canvas closed = page.show(item_page(), list);
    const std::vector<Canvas> going = upper_screens_after_l(item_page(), jobs_with_a_marked_one());
    int lowest = title_bar_y(closed);
    for (int picture = 0; picture < 8; ++picture) {
        const int y = title_bar_y(page.show(going[static_cast<size_t>(picture)], list));
        CHECK(y <= lowest);
        lowest = y;
    }
    for (int picture = 0; picture < pictures_of_a_change; ++picture) {
        const int light = std::min(256, 80 + 20 * picture);
        const int y = title_bar_y(page.show(faded(item_page(), light), list));
        CHECK(y >= lowest);
        lowest = y;
    }
    CHECK(page.show(item_page(), list) == closed);
}

template <class Page>
Page with_jobs_open(const Canvas& list) {
    Page page;
    for (int picture = 0; picture < pictures_of_a_change; ++picture) {
        page.show(jobs_with_a_marked_one(), list);
    }
    return page;
}

template <class Page>
void test_all_rows_are_whole(uint32_t panel_colour) {
    const Page page = with_jobs_open<Page>(Page::list(1).screen);
    const Canvas& canvas = page.state.canvas;
    constexpr const jobs_page::Places& open = jobs_page::open;
    for (int row = 0; row < jobs_page::list_rows; ++row) {
        const int y = open.row_y + row * open.row_step + open.picture_y;
        for (int picture_row = 0; picture_row < 16; ++picture_row) {
            CHECK(at(canvas, open.picture_x + 2, y + picture_row) == picture_colour);
        }
    }
    const int last_picture_y = open.row_y + 3 * open.row_step + open.picture_y + 15;
    CHECK(last_picture_y + 1 < open.panel.y + open.panel.h - 2); // the panel's frame is two rows high
    CHECK(at(canvas, open.picture_x + 2, last_picture_y + 1) == panel_colour);
}

// The first and the last item of a list are chosen whole: the mark stays inside the panel.
template <class Page>
void test_mark_stays_in_the_panel(uint32_t mark_colour) {
    constexpr const jobs_page::Places& open = jobs_page::open;
    for (int row = 0; row < jobs_page::list_rows; ++row) {
        const Page page = with_jobs_open<Page>(Page::list(row).screen);
        for (int y = 0; y < viewer_clan::height; ++y) {
            for (int x = 0; x < width; ++x) {
                if (at(page.state.canvas, x, y) != mark_colour) {
                    continue;
                }
                CHECK(x >= open.panel.x + 3 && x < open.scroll_bar.x);
                CHECK(y >= open.row_y + row * open.row_step && y < open.row_y + (row + 1) * open.row_step);
            }
        }
    }
}

constexpr int ds_arrow_height = viewer_scroll_bar::arrow_rows + 1; // with the free row before the track

// The narrow bar has a small arrow at each end, with a whole tip.
template <class Page>
void test_narrow_bar_has_its_arrows() {
    constexpr std::array<int, 5> arrow_widths{2, 4, 6, 8, 8};
    constexpr const Rect& bar = jobs_page::open.scroll_bar;
    const Page page = with_jobs_open<Page>(Page::list(0).screen);
    for (int row = 0; row < bar.h; ++row) {
        const size_t from_end = static_cast<size_t>(std::min(row, bar.h - 1 - row));
        int found = 0;
        for (int x = 0; x < width; ++x) {
            if (at(page.state.canvas, x, bar.y + row) == viewer_scroll_bar::arrow_colour) {
                CHECK(x >= bar.x && x < bar.x + bar.w);
                ++found;
            }
        }
        CHECK(found == (from_end < arrow_widths.size() ? arrow_widths[from_end] : 0));
    }
}

template <class Page>
void test_click_lands_where_it_was_aimed() {
    const DsList list = Page::list(1);
    const Page page = with_jobs_open<Page>(list.screen);
    const auto touch = [&](int x, int y) {
        return viewer_clan::touch(page.touch_areas(), width, viewer_clan::height, x, y);
    };
    constexpr const jobs_page::Places& open = jobs_page::open;
    for (int row = 0; row < jobs_page::list_rows; ++row) {
        for (int y = open.row_y + row * open.row_step; y < open.row_y + (row + 1) * open.row_step; ++y) {
            const int ds_y = 192 + list.row_y + row * list.row_step;
            const auto touched = touch(open.mark_x + 20, y);
            CHECK(touched.y >= ds_y && touched.y < ds_y + 16);
            CHECK(touched.x >= 13 && touched.x < 225);
        }
    }
    const Rect& bar = open.scroll_bar;
    const int ds_bar_y = 192 + list.scroll_bar.y - ds_arrow_height;
    const int ds_bar_end = ds_bar_y + list.scroll_bar.h + 2 * ds_arrow_height;
    int before = 0;
    for (int y = bar.y; y < bar.y + bar.h; ++y) {
        const auto touched = touch(bar.x + 1, y);
        CHECK(touched.x >= list.scroll_bar.x && touched.x < list.scroll_bar.x + list.scroll_bar.w);
        CHECK(touched.y >= ds_bar_y && touched.y < ds_bar_end);
        CHECK(touched.y >= before);
        before = touched.y;
    }
    CHECK(touch(jobs_page::table_x + 100, jobs_page::table_y + 60).x < 0);
}

// While the card moves the rows are not where a click would be aimed.
template <class Page>
void test_no_click_reaches_a_moving_row() {
    Page page;
    const Canvas list = Page::list(1).screen;
    const std::vector<Canvas> uppers = upper_screens_after_l(item_page(), jobs_with_a_marked_one());
    for (int picture = 0; picture < 20; ++picture) {
        page.show(uppers[static_cast<size_t>(picture)], list);
        CHECK(viewer_clan::touch(page.touch_areas(), width, viewer_clan::height, 40, 100).x < 0);
    }
}

// The box that asks how many covers two rows. The chosen item is one of the others, and the box's arrows can be clicked.
void test_quantity_box_leaves_the_chosen_row_free() {
    constexpr uint32_t box_brown = 0xa6623e;
    constexpr Rect ds_arrows{157, 68, 17, 33};
    for (int row = 0; row < jobs_page::list_rows; ++row) {
        const Canvas list = Shop::list(row).screen;
        Canvas with_box = list;
        paint_area(with_box, {0, 66, 251, 35}, 0xe7a655);
        paint_area(with_box, {250, 101, 1, 1}, 0xae652c);
        paint_area(with_box, ds_arrows, 0xffffef);
        Shop shop = with_jobs_open<Shop>(list);
        const Canvas& page = shop.show(jobs_with_a_marked_one(), with_box);
        const auto box_begin = std::find(page.begin(), page.end(), box_brown);
        const auto mark_begin = std::find(page.begin(), page.end(), viewer_shop_cards::StockRows::colours.mark);
        CHECK(box_begin != page.end());
        CHECK(box_begin - mark_begin > (jobs_page::open.row_step - 1) * width);
        // The row before the first one is gone with the last line of its picture.
        const Rect& heading = jobs_page::open.heading_band;
        for (int y = heading.y + heading.h; y < jobs_page::open.row_y; ++y) {
            for (int x = heading.x; x < jobs_page::open.scroll_bar.x; ++x) {
                CHECK(at(page, x, y) == viewer_shop_cards::StockRows::colours.panel);
            }
        }

        const auto arrows_begin = std::find(box_begin, page.end(), 0xffffef);
        const int place = static_cast<int>(arrows_begin - page.begin());
        const auto touched = viewer_clan::touch(shop.touch_areas(), width, viewer_clan::height, place % width, place / width);
        CHECK(touched.x == ds_arrows.x && touched.y == 192 + ds_arrows.y);
    }
}

// The game's "=" stands where our box has the word for the total. It is not copied, and the total is whole.
void test_quantity_box_has_no_equals_sign_on_its_word() {
    constexpr uint32_t digit = 0xffefae;
    constexpr uint32_t ds_sign = 0x5d1c14;
    constexpr Rect widest_total{180, 81, 56, 8}; // seven digits
    const Canvas list = Shop::list(1).screen;
    Canvas with_box = list;
    paint_area(with_box, {0, 66, 251, 35}, 0xe7a655);
    paint_area(with_box, {250, 101, 1, 1}, 0xae652c);
    paint_area(with_box, widest_total, digit);
    Canvas with_sign = with_box;
    paint_area(with_sign, {viewer_shop_cards::quantity_equals_x, 83, 4, 5}, ds_sign);

    const Canvas page = with_jobs_open<Shop>(list).show(jobs_with_a_marked_one(), with_box);
    CHECK(with_jobs_open<Shop>(list).show(jobs_with_a_marked_one(), with_sign) == page);
    CHECK(std::count(page.begin(), page.end(), digit) == widest_total.w * widest_total.h);
}

// "I'm sorry, but you haven't enough gil." covers the fourth row on the DS screen. Our page shows the message in the middle
// of the card, and the row stays whole.
void test_message_leaves_the_rows_whole() {
    constexpr Rect ds_window{37, 82, 181, 24};
    constexpr uint32_t window_brown = 0x963c2c;
    constexpr uint32_t word_colour = 0xdfd7cf;
    constexpr int full = viewer_prompt::full;
    GameMemory memory;
    const auto with_size = [&](int size) {
        memory.open({{ds_window, size, false}});
        return memory.view().p;
    };
    Canvas list = Shop::list(1).screen;
    paint_area(list, {40, viewer_shop::list_icon_y + 3 * viewer_shop::list_row_h + 4, 40, 8}, word_colour); // a name
    Canvas with_message = list;
    paint_area(with_message, ds_window, window_brown);
    paint_area(with_message, {ds_window.x + 8, ds_window.y + 8, 160, 8}, word_colour);

    for (const Canvas& upper : {item_page(), jobs_with_a_marked_one()}) {
        Shop shop;
        Canvas before;
        for (int picture = 0; picture < pictures_of_a_change; ++picture) {
            before = shop.show(upper, list);
        }
        CHECK(shop.show(upper, list, with_size(full / 2)) == before); // the screen follows one picture later
        CHECK(shop.state.messages.has(GameMemory::address(0)));
        const auto has_whole_page = [&](const Canvas& page) {
            const Rect box{(width - ds_window.w) / 2 - 4, 125 - ds_window.h / 2 - 4, ds_window.w + 8, ds_window.h + 8};
            for (int y = 0; y < viewer_clan::height; ++y) {
                for (int x = 0; x < width; ++x) {
                    if (!box.contains(x, y) && at(page, x, y) != at(before, x, y)) {
                        return false;
                    }
                }
            }
            return true;
        };
        const auto brown_of = [&](const Canvas& page) { return std::count(page.begin(), page.end(), window_brown); };
        const Canvas half_open = shop.show(upper, with_message, with_size(full));
        const Canvas open = shop.show(upper, with_message, with_size(full));
        CHECK(has_whole_page(half_open) && has_whole_page(open));
        CHECK(brown_of(half_open) > brown_of(before) && brown_of(open) > brown_of(half_open));
        CHECK(std::count(open.begin(), open.end(), word_colour) >= 160 * 8);
        CHECK(shop.touch_areas().pieces.size() == 1);
        shop.show(upper, with_message, with_size(0));
        CHECK(shop.state.messages.has(GameMemory::address(0))); // on the screen for the last time
        CHECK(shop.show(upper, list, with_size(0)) == before);
        CHECK(!shop.state.messages.has(GameMemory::address(0)));
    }
}

// An item with many values leaves the description only the width of the list. Its two DS lines are too long for that:
// the rest of the first stands before the words of the second, not on a line of its own.
void test_long_description_leaves_no_short_rest() {
    constexpr uint32_t rule_colour = 0xc39f66;
    constexpr int rule_x = 13;
    constexpr int rule_above_three_lines = 192 - 3 * 13 - 1;
    DsList list = Shop::list(1);
    int y = 124;
    for (const std::vector<int>& words : {std::vector<int>{60}, {100, 80, 40}, {60, 50}}) {
        int x = 6;
        for (const int word_width : words) {
            paint_area(list.screen, {x, y, word_width, 8}, shop_letter);
            x += word_width + 3;
        }
        y += 13;
    }
    Shop shop;
    shop.merchant.item.ability_count = 3;
    shop.merchant.item.stat.fill(1);
    const Canvas& page = shop.show(item_page(), list.screen);
    CHECK(at(page, rule_x, rule_above_three_lines) == rule_colour);
}

void test_kind_of_an_item_breaks_before_its_element() {
    constexpr Rect line{4, 113, 161, 15};
    const auto is_letter = [](uint32_t pixel) { return pixel == letter; };
    const auto columns = [&](std::initializer_list<int> word_ends) {
        Canvas screen(256 * 192, 0);
        int x = line.x;
        for (const int end : word_ends) {
            paint_area(screen, {x, line.y + 3, line.x + end - x, 8}, letter);
            x = line.x + end + 4;
        }
        return jobs_page::columns_of_kind(screen.data(), line, is_letter);
    };
    CHECK(columns({50, 100}) == line.w);
    CHECK(columns({50, 100, 130}) == 100);
    CHECK(columns({140}) == line.w); // one word cannot be broken
}

// The page of an item keeps its light signs and colours for all of the fade, so the abilities do not blink.
void test_item_page_is_read_while_it_fades() {
    const Canvas page = item_page();
    for (const int light : {60, 120, 200, 256}) {
        const Canvas bright = viewer_shop::item_top_at_full_light(faded(page, light).data(), light);
        for (const auto& [x, y] : {std::pair{60, 4}, {200, 4}, {20, 68}, {44, 70}}) {
            const size_t place = static_cast<size_t>(y * 256 + x);
            CHECK(bright[place] == page[place]);
        }
    }
}

// The page with the narrow list. The Shop has it all the time, the Item List beside the jobs table.
template <class Page>
void test_narrow_list(const jobs_page::Colours& colours) {
    const int failures_before = failures;
    test_all_rows_are_whole<Page>(colours.panel);
    test_mark_stays_in_the_panel<Page>(colours.mark);
    test_narrow_bar_has_its_arrows<Page>();
    test_click_lands_where_it_was_aimed<Page>();
    if (failures > failures_before) {
        std::printf("on the page of the %s\n", Page::name);
    }
}

} // namespace

int main() {
    test_narrow_list<Shop>(viewer_shop_cards::StockRows::colours);
    test_narrow_list<ItemList>(viewer_item_cards::ItemRows::colours);
    test_card_grows_and_shrinks_evenly<ItemList>(ItemList::list(1).screen);
    test_card_grows_and_shrinks_evenly<ItemList>(ItemList::item_info());
    test_card_turns_round_on_the_way<ItemList>();
    test_no_click_reaches_a_moving_row<ItemList>();
    test_quantity_box_leaves_the_chosen_row_free();
    test_quantity_box_has_no_equals_sign_on_its_word();
    test_panel_makes_room_evenly();
    test_message_leaves_the_rows_whole();
    test_long_description_leaves_no_short_rest();
    test_kind_of_an_item_breaks_before_its_element();
    test_item_page_is_read_while_it_fades();
    if (failures > 0) {
        return 1;
    }
    std::puts("dev_list_with_jobs: PASS");
    return 0;
}
