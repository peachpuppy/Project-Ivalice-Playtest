// The page of Buy and Sell has one form: L changes only the right part, R only the left one, and the list of four items
// stands still. Authored pixels only.
#include "dev_shop_card_state.hpp"
#include "item_info_picture.hpp"
#include "item_list_picture.hpp"
#include "message_window_memory.hpp"

#include <cstdio>

using namespace item_info_picture;
using item_list_picture::faded;
using item_list_picture::is_soft_step;
using item_list_picture::item_page;
using item_list_picture::shop_list;
namespace jobs_page = viewer_list_with_jobs;
namespace page = viewer_shop_list_page;

namespace {

constexpr int resting_x = viewer_shop_cards::settled_info_left;
constexpr int pictures_of_a_dissolve = 8;

int failures = 0;

void check(bool passed, int line) {
    if (!passed) {
        ++failures;
        std::printf("check failed at line %d\n", line);
    }
}
#define CHECK(condition) check((condition), __LINE__)

struct Shop {
    page::State state;
    viewer_shop::Tracker merchant;
    viewer_law::Assets assets;
    Canvas room = Canvas(342 * 192, 0x234567);

    explicit Shop(viewer_shop::Mode mode = viewer_shop::Mode::sell) {
        assets.font.chars = {0x2603};
        assets.font.width = {1};
        assets.font.image.assign(16, 0);
        merchant.visit = {1, mode};
        merchant.detail_ready = true;
        merchant.stock_info_open = true;
        merchant.item.ok = true;
        merchant.item.ability_count = 2;
        show(item_page(), Canvas(256 * 192, 0xa24938));
        show(item_page(), shop_list());
    }

    const Canvas& show(const Canvas& upper, const Canvas& lower, const uint8_t* ram = nullptr) {
        state.update(upper.data(), lower.data(), room.data(), 342, merchant, assets, ram);
        return state.canvas;
    }

    const Canvas& show_until_still(const Canvas& upper, const Canvas& lower) {
        for (int picture = 0; picture <= pictures_of_a_dissolve; ++picture) {
            show(upper, lower);
        }
        return state.canvas;
    }
};

Canvas info_with_mark(int marked) {
    return item_info({{{40}, 30}, {{40}, 30}}, marked, shop_letter);
}

Canvas dark() { return Canvas(256 * 192, 0); }

bool is_inside(Rect area, int x, int y) {
    return x >= area.x && x < area.x + area.w && y >= area.y && y < area.y + area.h;
}

// Where the two pages differ, at least one of `areas` has the place.
template <size_t count>
bool differs_only_in(const Canvas& before, const Canvas& after, const Rect (&areas)[count]) {
    for (int y = 0; y < viewer_clan::height; ++y) {
        for (int x = 0; x < viewer_clan::width; ++x) {
            const size_t place = static_cast<size_t>(y * viewer_clan::width + x);
            const bool may_differ =
                std::any_of(std::begin(areas), std::end(areas), [&](const Rect& area) { return is_inside(area, x, y); });
            if (before[place] != after[place] && !may_differ) {
                std::printf("changed at %d,%d\n", x, y);
                return false;
            }
        }
    }
    return true;
}

constexpr Rect right_part{120, 28, 257, 124};
constexpr Rect left_part = jobs_page::open.panel;

void test_l_changes_only_the_right_part() {
    Shop shop;
    const Canvas list = shop.show(item_page(), shop_list());
    const Canvas jobs = jobs_with_a_marked_one();
    CHECK(!has_jobs_table(list));
    for (const Canvas& upper : {faded(item_page(), 160), faded(item_page(), 60), dark(), faded(jobs, 60), jobs}) {
        CHECK(differs_only_in(list, shop.show(upper, shop_list()), {right_part}));
    }
    CHECK(has_jobs_table(shop.state.canvas));
    for (const Canvas& upper : {faded(jobs, 60), dark(), faded(item_page(), 60)}) {
        CHECK(differs_only_in(list, shop.show(upper, shop_list()), {right_part}));
    }
    CHECK(shop.show(item_page(), shop_list()) == list);
}

void test_r_changes_only_the_left_part() {
    constexpr Rect title = jobs_page::open.title_bar;
    constexpr Rect buttons{7, 192, 370, 22};
    for (const Canvas& upper : {item_page(), jobs_with_a_marked_one()}) {
        Shop shop;
        const Canvas list = shop.show_until_still(upper, shop_list());
        const Canvas info = shop.show_until_still(upper, info_with_mark(0));
        CHECK(info != list);
        CHECK(differs_only_in(list, info, {left_part, title, buttons}));
        CHECK(shop.show_until_still(upper, shop_list()) == list);
    }
}

// The game's Item Info slides over the list. Ours fades in once it can be read, and out as soon as it moves away.
void test_item_info_fades() {
    Shop shop;
    const Canvas list = shop.show(item_page(), shop_list());
    for (const int columns : {120, 60, 10}) {
        CHECK(shop.show(item_page(), moved_right(info_with_mark(0), columns)) == list);
        CHECK(shop.state.hits.pieces.empty());
    }
    Canvas before = list;
    for (int picture = 0; picture < pictures_of_a_dissolve; ++picture) {
        const Canvas now = shop.show(item_page(), info_with_mark(0));
        CHECK(is_soft_step(before, now));
        before = now;
    }
    CHECK(shop.show(item_page(), info_with_mark(0)) == before);
    CHECK(!shop.state.hits.pieces.empty());
    for (const int columns : {10, 40, 80, 100, 120, 125, 130, 134}) {
        const Canvas now = shop.show(item_page(), moved_right(info_with_mark(0), columns));
        CHECK(is_soft_step(before, now));
        before = now;
    }
    CHECK(shop.show(item_page(), shop_list()) == list);
}

// A fresh list has the live item rows but no room to put behind the card until the next picture.
void test_first_list_border() {
    const Canvas top = item_page();
    const Canvas lower = shop_list();
    constexpr uint64_t frame = 70;
    for (const auto mode : {viewer_shop::Mode::buy, viewer_shop::Mode::sell}) {
        Shop live(mode);
        live.merchant.item.id = 12;
        live.merchant.stock_info_open = false;
        live.show_until_still(top, lower);
        live.state.update(top.data(), lower.data(), live.room.data(), 342, live.merchant, live.assets,
                          nullptr, true, frame);
        auto& stock = shop_resume::stock;
        Canvas scene{1};
        stock.append(scene, frame);
        constexpr auto edges = sizeof(uint32_t);
        const auto bytes = scene.size() * edges;
        CHECK(scene.size() == 4 + shop_resume::border_pixels);
        for (const uint64_t first : {frame, frame + 1}) {
            Shop fresh(mode);
            fresh.state.reset();
            fresh.merchant = live.merchant;
            CHECK(stock.read(scene.data(), bytes, edges, frame) == edges);
            fresh.state.update(top.data(), lower.data(), nullptr, 0, fresh.merchant, fresh.assets,
                               nullptr, false, first);
            CHECK(fresh.state.canvas == live.state.canvas);
            CHECK(fresh.state.hits.pieces.size() == live.state.hits.pieces.size());
            CHECK(fresh.state.needs_bare_scene());
        }
        CHECK(stock.read(scene.data(), bytes - 1, edges, frame) == bytes - 1);
        CHECK(stock.read(scene.data(), bytes + 1, edges, frame) == bytes + 1);
    }
}

// The box that asks how many covers the third and fourth row of the game's list. Our page keeps them whole.
void test_list_under_the_box_is_whole_after_loading() {
    const Canvas top = item_page();
    Canvas with_box = shop_list();
    for (int y = 66; y <= 101; ++y) {
        std::fill_n(with_box.begin() + y * 256, 256, y == 101 ? 0xae652cu : 0xe7a655u);
    }
    CHECK(viewer_shop_cards::quantity(with_box.data()));
    Shop live(viewer_shop::Mode::buy);
    live.merchant.item.id = 12;
    live.merchant.stock_info_open = false;
    live.show_until_still(top, shop_list());
    constexpr uint64_t frame = 80;
    live.state.update(top.data(), with_box.data(), live.room.data(), 342, live.merchant, live.assets, nullptr, true,
                      frame);
    auto& stock = shop_resume::stock;
    Canvas scene{1};
    stock.append(scene, frame);
    constexpr auto edges = sizeof(uint32_t);
    for (const uint64_t first : {frame, frame + 1}) {
        Shop loaded(viewer_shop::Mode::buy);
        loaded.state.reset();
        loaded.merchant = live.merchant;
        CHECK(stock.read(scene.data(), scene.size() * edges, edges, frame) == edges);
        loaded.state.update(top.data(), with_box.data(), nullptr, 0, loaded.merchant, loaded.assets, nullptr, false,
                            first);
        CHECK(loaded.state.canvas == live.state.canvas);
    }
}

// Loading directly on Item Info has no stock list on either screen.
void test_item_info_restores_its_list() {
    Shop shop;
    shop.merchant.item.id = 12;
    const Canvas top = item_page();
    const Canvas lower = info_with_mark(0);
    shop.show_until_still(top, lower);
    auto draw = [&](Shop& view, uint64_t frame) {
        view.state.update(top.data(), lower.data(), view.room.data(), 342, view.merchant, view.assets,
                          nullptr, true, frame);
    };
    constexpr uint64_t frame = 60;
    draw(shop, frame);
    Canvas sides{1};
    auto& stock = shop_resume::stock;
    stock.append(sides, frame);
    CHECK(sides.size() == 4 + shop_resume::pixels + shop_resume::border_pixels);
    constexpr auto edges = sizeof(uint32_t);
    const auto size = sides.size() * edges;
    for (uint64_t first : {frame, frame + 1}) {
        Shop loaded;
        loaded.state.reset();
        loaded.merchant.item.id = shop.merchant.item.id;
        CHECK(stock.read(sides.data(), size, edges, frame) == edges);
        loaded.state.update(top.data(), lower.data(), nullptr, 0, loaded.merchant, loaded.assets,
                            nullptr, false, first);
        CHECK(loaded.state.canvas == shop.state.canvas);
        CHECK(loaded.state.hits.pieces.size() == shop.state.hits.pieces.size());
    }
    for (int mismatch : {0, 1, 2}) {
        CHECK(stock.read(sides.data(), size, edges, frame) == edges);
        Canvas rejected;
        stock.take(rejected, shop.room, mismatch == 0 ? 13 : 12,
                   static_cast<uint32_t>(mismatch == 1 ? viewer_shop::Mode::buy : viewer_shop::Mode::sell),
                   mismatch == 2 ? frame + 2 : frame);
        CHECK(rejected.empty() && !stock.loaded);
    }
    CHECK(stock.read(sides.data(), size - 1, edges, frame) == size - 1);
}

// Whatever the order of L and R, the list that comes back is the page of now.
void test_the_list_comes_back_as_it_is_now() {
    const Canvas jobs = jobs_with_a_marked_one();
    Shop shop;
    Shop with_jobs;
    const Canvas list = shop.show(item_page(), shop_list());
    const Canvas list_with_jobs = with_jobs.show(jobs, shop_list());
    shop.show_until_still(jobs, info_with_mark(0));
    CHECK(shop.show_until_still(jobs, shop_list()) == list_with_jobs);
    shop.show_until_still(jobs, info_with_mark(0));
    shop.show_until_still(item_page(), info_with_mark(0));
    CHECK(shop.show_until_still(item_page(), shop_list()) == list);
}

// While the game darkens the screen or draws its next page nothing of ours goes away, and nothing can be touched.
void test_the_page_stays_while_the_game_shows_none() {
    Shop shop;
    const Canvas list = shop.show(item_page(), shop_list());
    CHECK(shop.show(item_page(), dark()) == list);
    CHECK(shop.state.hits.pieces.empty());
    shop.merchant.stock_info_open = false;
    CHECK(shop.show(dark(), dark()) == list);
    CHECK(!shop.state.is_room_only);
}

void test_the_chosen_row_is_marked() {
    constexpr uint32_t mark = viewer_shop_cards::StockRows::colours.mark;
    Shop shop;
    int last_y = -1;
    for (int row = 0; row < jobs_page::list_rows; ++row) {
        const Canvas& now = shop.show(item_page(), shop_list(row));
        const auto found = std::find(now.begin(), now.end(), mark);
        CHECK(found != now.end());
        const int y = static_cast<int>(found - now.begin()) / viewer_clan::width;
        CHECK(y == jobs_page::open.row_y + jobs_page::open.row_step * row);
        CHECK(y > last_y);
        last_y = y;
    }
}

int letters_in(const Canvas& canvas, Rect area) {
    constexpr uint32_t dark_ink = 0x492923;
    int found = 0;
    for (int y = area.y; y < area.y + area.h; ++y) {
        for (int x = area.x; x < area.x + area.w; ++x) {
            found += canvas[static_cast<size_t>(y * viewer_clan::width + x)] == dark_ink;
        }
    }
    return found;
}

// "Broadsword (2-H) / * Lightning" is wider than the list: its last word goes to a second line, still under the list.
void test_the_kind_of_an_item_has_two_lines() {
    constexpr uint32_t text_colour = 0xdfd7cf;
    constexpr int word_width = 60;
    constexpr Rect first_line{jobs_page::kind_x, jobs_page::description_y, 112, jobs_page::description_step};
    constexpr Rect second_line{first_line.x, first_line.y + first_line.h, first_line.w, first_line.h};
    constexpr Rect beside{jobs_page::description_x, first_line.y, 240, 2 * first_line.h};
    Canvas list = shop_list();
    paint_area(list, {6, 121, word_width, 8}, text_colour);
    Shop with_one_word;
    const Canvas one_word = with_one_word.show(item_page(), list);
    CHECK(letters_in(one_word, first_line) == word_width * 8);
    CHECK(letters_in(one_word, second_line) == 0);
    paint_area(list, {6 + word_width + 4, 121, word_width, 8}, text_colour);
    Shop with_two_words;
    const Canvas two_words = with_two_words.show(item_page(), list);
    CHECK(letters_in(two_words, first_line) == word_width * 8);
    CHECK(letters_in(two_words, second_line) == word_width * 8);
    CHECK(letters_in(two_words, beside) == 0);
}

void test_the_money_stands_before_the_buttons() {
    constexpr uint32_t digit_colour = 0xffe7a6;
    constexpr uint32_t coin_outline = 0x652c0c;
    constexpr uint32_t word_outline = 0x551400;
    constexpr int strip_y = 107; // as in shop_list()
    constexpr Rect digits{190, strip_y + 1, 30, 7};
    constexpr Rect before_the_buttons{150, page::buttons_y, page::money_end_x - 150, 16};
    Canvas list = shop_list();
    paint_area(list, {155, strip_y - 1, 101, 1}, viewer_money::strip_edge);
    paint_area(list, {155, strip_y, 101, viewer_money::text_rows}, viewer_money::strip_red);
    for (const int x : {164, 171}) {
        paint_area(list, {x, strip_y + 4, 1, 1}, coin_outline);
    }
    paint_area(list, {166, strip_y + 4, 2, 1}, 0xffcf55);
    paint_area(list, digits, digit_colour);
    paint_area(list, {251, strip_y + 2, 1, 6}, word_outline);
    Shop shop;
    CHECK(letters_in(shop.state.canvas, before_the_buttons) == 0);
    CHECK(letters_in(shop.show(item_page(), list), before_the_buttons) == digits.w * digits.h);
}

// The strip with the money comes after the list. Until it stands, a click would hit a page that is still moving.
void test_nothing_can_be_touched_before_the_list_is_complete() {
    Canvas without_money = shop_list();
    paint_area(without_money, {201, 106, 55, 2}, 0xa24938);
    Shop shop;
    const Canvas list = shop.show(item_page(), shop_list());
    CHECK(!shop.state.hits.pieces.empty());
    CHECK(shop.show(item_page(), without_money) == list);
    CHECK(shop.state.hits.pieces.empty());
}

// Help on Item Info: our box grows and shrinks with the game's window, and the page names that window from the picture
// in which it opens to the last one. Otherwise the layer of messages would show the game's box beside ours.
void test_help_grows_with_the_games_window() {
    constexpr uint32_t box_ground = 0x963c2c;
    constexpr Rect ds_window{3, 5, 251, 52};
    constexpr int full = viewer_prompt::full;
    GameMemory memory;
    const auto with_size = [&](int size) {
        memory.open({{ds_window, size, false}});
        return memory.view().p;
    };
    const auto brown_of = [&](const Canvas& canvas) { return std::count(canvas.begin(), canvas.end(), box_ground); };
    const uint32_t window = GameMemory::address(0);
    const Canvas without_help = info_with_mark(0);
    Canvas with_help = without_help;
    paint_area(with_help, {5, 7, 247, 48}, box_ground);

    Shop shop;
    const Canvas before = shop.show_until_still(item_page(), without_help);
    CHECK(shop.show(item_page(), without_help, with_size(full / 2)) == before); // the screen follows one picture later
    CHECK(shop.state.messages.has(window));
    const Canvas half_open = shop.show(item_page(), without_help, with_size(full));
    const Canvas open = shop.show(item_page(), with_help, with_size(full));
    CHECK(brown_of(half_open) > brown_of(before) && brown_of(open) > brown_of(half_open));
    CHECK(shop.state.messages.has(window));
    shop.show(item_page(), with_help, with_size(0));
    CHECK(shop.state.messages.has(window));
    CHECK(shop.show(item_page(), without_help, with_size(0)) == before);
    CHECK(!shop.state.messages.has(window));
}

// The card comes up with the list alone. The rest of the page comes in softly when the list stands.
void test_the_rest_comes_in_softly() {
    constexpr int ds_list_y = 24;
    constexpr uint32_t moving_edge = 0xb66141;
    Shop shop;
    shop.merchant.visit = {2, viewer_shop::Mode::buy};
    shop.merchant.stock_info_open = false;
    const Canvas blank(256 * 192, 0xa24938);
    shop.show(dark(), blank);
    for (const int distance : {60, 12}) {
        Canvas moving = blank;
        const Canvas list = shop_list();
        std::copy(list.begin() + ds_list_y * 256, list.begin() + 100 * 256,
                  moving.begin() + (ds_list_y + distance) * 256);
        paint_area(moving, {245, ds_list_y + distance, 1, 1}, moving_edge);
        shop.show(dark(), moving);
    }
    CHECK(!shop.state.is_room_only);
    const Canvas first = shop.show(item_page(), shop_list());
    Canvas before = first;
    int changes = 0;
    for (int picture = 0; picture < 12; ++picture) {
        const Canvas now = shop.show(item_page(), shop_list());
        changes += now != before;
        before = now;
    }
    CHECK(changes == 7);
    Shop at_rest(viewer_shop::Mode::buy);
    CHECK(before == at_rest.show(item_page(), shop_list()));
}

// A letter of a long name can cover a whole column of the chosen row's light ground.
void test_a_long_name_does_not_hide_the_chosen_row() {
    constexpr uint32_t light_ground = 0xff7d4d;
    constexpr int row_y = 54; // row 1, as in shop_list()
    Canvas list = shop_list();
    paint_area(list, {90, row_y + 2, 60, 12}, light_ground);
    paint_area(list, {110, row_y + 2, 1, 12}, item_info_picture::shop_letter);
    CHECK(viewer_shop_cards::row_selected(list.data(), row_y));
    CHECK(!viewer_shop_cards::row_selected(list.data(), row_y - viewer_shop::list_row_h));
    CHECK(!viewer_shop_cards::row_selected(list.data(), row_y + viewer_shop::list_row_h));
}

void test_every_combination_of_values_has_room() {
    struct Combination {
        int stats;
        int abilities;
    };
    // The most the game has: up to two rows of values with three abilities, three rows with two, four rows with one.
    for (const Combination& item : {Combination{4, 3}, Combination{6, 2}, Combination{7, 1}}) {
        constexpr int row_height = 16;
        const int end_y =
            page::values::heading_y(item.stats) + page::values::ability_step * item.abilities + row_height;
        CHECK(end_y <= jobs_page::description_line_y);
    }
}

} // namespace

int main() {
    static_assert(resting_x == 113);
    test_l_changes_only_the_right_part();
    test_r_changes_only_the_left_part();
    test_item_info_fades();
    test_first_list_border();
    test_list_under_the_box_is_whole_after_loading();
    test_item_info_restores_its_list();
    test_the_list_comes_back_as_it_is_now();
    test_the_page_stays_while_the_game_shows_none();
    test_the_chosen_row_is_marked();
    test_the_kind_of_an_item_has_two_lines();
    test_the_money_stands_before_the_buttons();
    test_nothing_can_be_touched_before_the_list_is_complete();
    test_help_grows_with_the_games_window();
    test_the_rest_comes_in_softly();
    test_a_long_name_does_not_hide_the_chosen_row();
    test_every_combination_of_values_has_room();
    if (failures == 0) {
        std::printf("dev_shop_one_form: PASS\n");
    }
    return failures == 0 ? 0 : 1;
}
