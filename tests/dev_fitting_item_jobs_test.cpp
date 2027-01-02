// Fitting Room: the stock list and Item Info (R) with the jobs table (L) beside them, the marked ability and its meter.
// Authored pixels only.
#include "dev_fitting_cards.hpp"
#include "item_info_picture.hpp"
#include "item_list_picture.hpp"
#include "message_window_memory.hpp"
#include "new_item_sign_picture.hpp"

#include <cstdio>
#include <cstring>

using namespace item_info_picture;
namespace panel = viewer_item_ability_panel;
namespace fitting = viewer_fitting_cards;

namespace {

int failures = 0;

void check(bool passed, int line) {
    if (!passed) {
        ++failures;
        std::printf("check failed at line %d\n", line);
    }
}
#define CHECK(condition) check((condition), __LINE__)

const Canvas no_page(256 * 192, 0x102030);

constexpr uint32_t digit = 0xffffe7;
constexpr uint32_t brown = viewer_item_cards::Painter::brown; // letters on the page's paper
constexpr uint32_t dimmed_letter = 0x65716d;
constexpr int rows_in_list = 4;
constexpr int pixels_of_a_number = 8 * 7;

// The upper screen with the unit. `is_dimmed`: the last picture before it has all its light.
Canvas unit_page(bool is_dimmed = false) {
    Canvas screen(256 * 192, 0x0d2f45);
    paint_area(screen, {60, 0, 1, 1}, is_dimmed ? 0x007998 : 0x0082a2);
    paint_area(screen, {200, 4, 1, 1}, is_dimmed ? 0x005381 : 0x00598a);
    paint_area(screen, {128, 20, 1, 1}, is_dimmed ? 0x00252d : 0x002830);
    return screen;
}

// The lower screen with the stock list at rest: four items with their numbers and the chosen one's description.
Canvas stock_list(int chosen = 1) {
    constexpr int total_y = 107;
    Canvas screen(256 * 192, 0x424d54);
    for (const int x : {60, 128, 201}) {
        paint_area(screen, {x, 25, 1, 6}, 0x4d1c1c);
    }
    paint_area(screen, {240, total_y, 1, 1}, 0xc75d24);
    paint_area(screen, {251, total_y + 2, 1, 1}, 0x551400);
    paint_area(screen, {251, total_y + 7, 1, 1}, 0x551400);
    paint_area(screen, {4, total_y + 6, 1, 1}, 0x24241c);
    paint_area(screen, {4, total_y + 8, 1, 1}, 0x000000);
    paint_area(screen, {4, total_y + 9, 1, 1}, 0x965134);
    for (int row = 0; row < rows_in_list; ++row) {
        const int y = viewer_shop::list_icon_y + viewer_shop::list_row_h * row;
        if (row == chosen) {
            paint_area(screen, {28, y + 1, 200, 14}, 0xff7d4d);
        }
        paint_area(screen, {29, y + 3, 50, 9}, dimmed_letter);
        for (const int end_x : {170, 200, 230}) { // price, equipped, held
            paint_area(screen, {end_x - 8, y + 4, 8, 7}, digit);
        }
    }
    paint_area(screen, {6, total_y + 15, 60, 7}, letter);
    paint_area(screen, {9, total_y + 32, 160, 7}, letter);
    paint_area(screen, {9, total_y + 45, 100, 7}, letter);
    return screen;
}

struct FittingRoom {
    fitting::State state;
    viewer_fitting_room::Tracker unit;
    viewer_law::Assets assets;
    viewer_shop::IconMemory icons;

    FittingRoom() {
        assets.font.chars = {0x2603};
        assets.font.width = {1};
        assets.font.image.assign(16, 0);
        unit.active = true;
        unit.shown.ok = true;
        unit.shown.ability_count = 2;
        show(unit_page(), stock_list());
    }

    const Canvas& show(const Canvas& upper, const Canvas& lower, const uint8_t* ram = nullptr) {
        state.update(upper.data(), lower.data(), nullptr, 0, unit, assets, icons, true, ram);
        return state.canvas;
    }

    // The card grows or shrinks for a while when the jobs table opens or closes.
    const Canvas& show_until_still(const Canvas& upper, const Canvas& lower) {
        for (int picture = 0; picture < item_list_picture::pictures_of_a_change; ++picture) {
            show(upper, lower);
        }
        return state.canvas;
    }
};

Canvas info_with_mark(int marked) {
    return item_info({{{40}, 30}, {{40}, 30}}, marked);
}

int marked_y(const Canvas& page) {
    const auto found = std::find(page.begin(), page.end(), panel::marked_brown);
    return found == page.end() ? -1 : static_cast<int>(found - page.begin()) / fitting::width;
}

void test_item_info_shows_meters_and_the_marked_ability() {
    FittingRoom room;
    const Canvas page = room.show_until_still(no_page, info_with_mark(0));
    CHECK(room.state.page == fitting::Page::info);
    CHECK(std::count(page.begin(), page.end(), gauge_rim) == 2 * (2 * 62 + 2 * 6));
    const int first = marked_y(page);
    const int second = marked_y(room.show(no_page, info_with_mark(1)));
    CHECK(first > 0 && second > first);
}

void test_an_ability_without_points_has_no_line_in_the_meters_place() {
    FittingRoom room;
    Canvas info = info_with_mark(0);
    const int second_y = panel::ds::first_row_y + panel::ds::row_step;
    constexpr uint32_t plate_rim = 0x0c2455;
    paint_area(info, {138, second_y + 12, 48, 9}, 0x2496a6);
    paint_area(info, {186, second_y + 12, 42, 8}, 0x2496a6);
    paint_area(info, {190, second_y + 20, 40, 1}, plate_rim);
    const Canvas page = room.show_until_still(no_page, info);
    CHECK(std::count(page.begin(), page.end(), gauge_rim) == 2 * 62 + 2 * 6);
    CHECK(std::count(page.begin(), page.end(), plate_rim) == 0);
}

int count_in(const Canvas& page, Rect area, uint32_t colour) {
    int count = 0;
    for (int y = area.y; y < area.y + area.h; ++y) {
        const auto row = page.begin() + y * fitting::width + area.x;
        count += static_cast<int>(std::count(row, row + area.w, colour));
    }
    return count;
}

// Nothing of the DS list is missing beside the table: four rows with all numbers, and the description under both.
void test_the_list_keeps_everything_beside_the_jobs() {
    namespace jobs_page = viewer_list_with_jobs;
    FittingRoom room;
    const Canvas list = room.state.canvas;
    const Canvas jobs = jobs_with_a_marked_one();
    const Canvas page = room.show_until_still(jobs, stock_list());
    CHECK(room.state.page == fitting::Page::jobs && has_jobs_table(page));
    CHECK(count_in(page, jobs_page::open.panel, digit) == rows_in_list * 3 * pixels_of_a_number);
    CHECK(count_in(page, jobs_page::open.panel, dimmed_letter) == rows_in_list * 50 * 9);
    constexpr int lines_height = 3 * jobs_page::description_step;
    const Rect kind{jobs_page::kind_x, jobs_page::description_y, 112, lines_height};
    const Rect text{jobs_page::description_x, jobs_page::description_y, 240, lines_height};
    CHECK(count_in(page, kind, brown) == 60 * 7);
    CHECK(count_in(page, text, brown) == (160 + 100) * 7);
    CHECK(room.show_until_still(unit_page(), stock_list()) == list);
    CHECK(room.state.page == fitting::Page::compare);
}

// The buttons are drawn eleven rows lower beside the table, and so are the places that answer to a click.
void test_the_buttons_answer_where_they_stand() {
    FittingRoom room;
    CHECK(room.state.key_at(340, 186) == DEV_BUTTON_B && room.state.key_at(340, 208) == 0);
    room.show_until_still(jobs_with_a_marked_one(), stock_list());
    CHECK(room.state.key_at(340, 208) == DEV_BUTTON_B && room.state.key_at(340, 186) == 0);
    CHECK(room.state.key_at(260, 208) == DEV_BUTTON_A && room.state.key_at(170, 208) == DEV_BUTTON_L);
}

bool has_same_list(const Canvas& one, const Canvas& other) {
    constexpr Rect inside_the_panel{16, 51, 203, 124};
    for (int y = inside_the_panel.y; y < inside_the_panel.y + inside_the_panel.h; ++y) {
        const auto row = y * fitting::width + inside_the_panel.x;
        if (!std::equal(one.begin() + row, one.begin() + row + inside_the_panel.w, other.begin() + row)) {
            return false;
        }
    }
    return true;
}

// The card is back at its size a little before the unit's page has all its light: the list is whole by then.
void test_the_list_does_not_change_when_the_card_comes_to_rest() {
    FittingRoom room;
    const Canvas list = room.state.canvas;
    room.show_until_still(jobs_with_a_marked_one(), stock_list());
    const Canvas before = room.show_until_still(unit_page(true), stock_list());
    CHECK(room.state.page == fitting::Page::jobs);
    CHECK(has_same_list(list, before));
}

// The bar behind the chosen row goes to its new place in small steps.
void test_the_card_grows_without_a_jump() {
    FittingRoom room;
    const auto mark_y = [](const Canvas& page) {
        const auto found = std::find(page.begin(), page.end(), fitting::FittingRows::colours.mark);
        return static_cast<int>(found - page.begin()) / fitting::width;
    };
    const Canvas jobs = jobs_with_a_marked_one();
    for (const Canvas& upper : {jobs, unit_page()}) {
        int last_y = mark_y(room.state.canvas);
        int moved = 0;
        for (int picture = 0; picture < item_list_picture::pictures_of_a_change; ++picture) {
            const int y = mark_y(room.show(upper, stock_list()));
            CHECK(std::abs(y - last_y) <= 3);
            moved += std::abs(y - last_y);
            last_y = y;
        }
        CHECK(moved >= 20);
    }
}

// With the jobs open the game has no unit, and the list can go to an item that the unit's page never showed.
void test_jobs_stand_beside_an_item_chosen_with_the_jobs_open() {
    FittingRoom room;
    std::vector<uint8_t> memory(viewer_shop::ram_size);
    const auto write = [&](uint32_t address, uint32_t value) {
        std::memcpy(memory.data() + (address - viewer_shop::ram_base), &value, sizeof(value));
    };
    write(viewer_fitting_room::fitting_room_step_addr, 1);
    write(viewer_shop::selected_item_addr, 15);
    const Canvas jobs = jobs_with_a_marked_one();
    const auto show = [&](const Canvas& lower) {
        room.unit.active = false;
        for (int picture = 0; picture < item_list_picture::pictures_of_a_change; ++picture) {
            room.state.update(jobs.data(), lower.data(), nullptr, 0, room.unit, room.assets, room.icons, true,
                              memory.data());
        }
    };
    show(stock_list());
    CHECK(room.state.page == fitting::Page::jobs);
    show(info_with_mark(0));
    CHECK(room.state.page == fitting::Page::info && has_jobs_table(room.state.canvas));
}

void test_jobs_stand_beside_item_info() {
    FittingRoom room;
    const Canvas jobs = jobs_with_a_marked_one();
    const Canvas list = room.show_until_still(jobs, stock_list());
    CHECK(marked_y(list) < 0);
    CHECK(room.show(jobs, moved_right(info_with_mark(0), 60)) == list);

    const Canvas page = room.show_until_still(jobs, info_with_mark(0));
    CHECK(room.state.page == fitting::Page::info && has_jobs_table(page));
    const int first = marked_y(page);
    CHECK(first > 0 && marked_y(room.show(jobs, info_with_mark(1))) > first);
    CHECK(room.show(jobs, info_with_mark(0)) == page);

    CHECK(room.show(jobs, moved_right(info_with_mark(0), 60)) == page);
    CHECK(room.show_until_still(jobs, stock_list()) == list);
}

// R changes the page over several pictures, there and back, with the jobs table and without it.
void test_item_info_comes_and_goes_softly() {
    for (const Canvas& upper : {unit_page(), jobs_with_a_marked_one()}) {
        FittingRoom room;
        Canvas before = room.show_until_still(upper, stock_list());
        for (const Canvas& lower : {info_with_mark(0), stock_list()}) {
            for (int picture = 0; picture < item_list_picture::pictures_of_a_change; ++picture) {
                const Canvas after = room.show(upper, lower);
                CHECK(item_list_picture::is_soft_step(before, after));
                before = after;
            }
        }
    }
}

// The words come from the list that the DS showed before, so they are there on every visit.
void test_item_info_has_the_description_of_the_list() {
    FittingRoom room;
    const Canvas page = room.show_until_still(unit_page(), info_with_mark(0));
    CHECK(count_in(page, {190, 60, 194, 116}, brown) == (160 + 100) * 7);
}

void test_jobs_open_and_close_beside_item_info() {
    FittingRoom room;
    const Canvas jobs = jobs_with_a_marked_one();
    const Canvas info = room.show_until_still(unit_page(), info_with_mark(0));
    CHECK(!has_jobs_table(info));
    CHECK(!has_jobs_table(room.show(jobs, info_with_mark(0)))); // the card has to grow first
    CHECK(has_jobs_table(room.show_until_still(jobs, info_with_mark(0))));
    CHECK(room.show_until_still(unit_page(), info_with_mark(0)) == info);
}

// Between the two pages the upper screen is black. The first trace of the jobs table (recorded: run mf-2, picture 5264)
// looks like a very dark unit's page. It must not turn the change round.
void test_the_first_trace_of_the_table_changes_nothing() {
    const Canvas black(256 * 192, 0x000000);
    Canvas trace(256 * 192, 0x000408);
    paint_area(trace, {200, 4, 1, 1}, 0x040c0c);
    paint_area(trace, {128, 20, 1, 1}, 0x040c0c);
    const Canvas jobs = jobs_with_a_marked_one();
    constexpr int black_pictures = 5;
    for (const Canvas& lower : {info_with_mark(0), stock_list()}) {
        for (const bool is_opening : {true, false}) {
            const Canvas from = is_opening ? unit_page(true) : jobs;
            const Canvas to = is_opening ? jobs : unit_page();
            FittingRoom with_trace;
            FittingRoom without;
            for (FittingRoom* room : {&with_trace, &without}) {
                room->show_until_still(is_opening ? unit_page() : jobs, lower);
                room->show(from, lower);
            }
            for (int picture = 0; picture < black_pictures; ++picture) {
                const bool has_trace = picture == black_pictures / 2;
                CHECK(with_trace.show(has_trace ? trace : black, lower) == without.show(black, lower));
            }
            for (int picture = 0; picture < item_list_picture::pictures_of_a_change; ++picture) {
                CHECK(with_trace.show(to, lower) == without.show(to, lower));
            }
        }
    }
}

// L closes the jobs table. While the game loads the unit's page again, its step is the one of "choose a unit" (recorded: run
// mg-1, 5210 to 5234). The card must go down all the same: every picture is the one of a game that keeps its step.
void test_the_card_goes_back_while_the_unit_loads_again() {
    constexpr uint32_t unit_record = 0x0212b120;
    constexpr uint32_t shop_list_record = 0x021ee500;
    constexpr uint32_t list_part = 0x02180000;
    constexpr uint32_t part_at_rest = 7;
    constexpr uint32_t item = 1;
    constexpr int first_black_picture = 10;
    constexpr int first_loading_picture = 13;
    constexpr int unit_page_comes = 26;
    constexpr int loaded = 38;
    constexpr int last_picture = 60;
    GameMemory memory;
    memory.write(viewer_fitting_room::unit_ptr_addr, unit_record);
    memory.write(viewer_shop::selected_item_addr, item);
    memory.write(viewer_shop::list_ptr_addr, shop_list_record);
    memory.write(viewer_parts::list_count, 1);
    memory.write(viewer_parts::list, list_part);
    memory.write(list_part, viewer_shop::list_widget_class);
    memory.write(list_part + 0x78, part_at_rest);
    const auto with_step = [&](uint32_t step) {
        memory.write(viewer_fitting_room::fitting_room_step_addr, step);
        return memory.view().p;
    };
    const Canvas jobs = jobs_with_a_marked_one();
    const auto upper_at = [&](int picture) {
        if (picture < first_black_picture) {
            return item_list_picture::faded(jobs, 256 - 256 * picture / first_black_picture);
        }
        if (picture < unit_page_comes) {
            return Canvas(256 * 192, 0);
        }
        return item_list_picture::faded(unit_page(), std::min(256, 256 * (picture - unit_page_comes) / 10));
    };

    for (const Canvas& lower : {stock_list(), info_with_mark(0)}) {
        FittingRoom loading;
        FittingRoom steady;
        for (FittingRoom* room : {&loading, &steady}) {
            room->unit.unit.ok = true;
            room->unit.unit.record = unit_record;
            room->unit.shown.id = static_cast<int>(item);
            for (int picture = 0; picture < item_list_picture::pictures_of_a_change; ++picture) {
                room->show(jobs, stock_list(), with_step(1));
            }
            for (int picture = 0; picture < item_list_picture::pictures_of_a_change; ++picture) {
                room->show(jobs, lower, with_step(1));
            }
        }
        for (int picture = 0; picture < last_picture; ++picture) {
            const bool is_loading = picture >= first_loading_picture && picture < loaded;
            const Canvas upper = upper_at(picture);
            const Canvas page = loading.show(upper, lower, with_step(is_loading ? 0 : 1));
            CHECK(page == steady.show(upper, lower, with_step(1)));
        }
        CHECK(loading.state.page != fitting::Page::roster && !has_jobs_table(loading.state.canvas));
    }

    // Without the list the same step is the choice of a unit.
    CHECK(viewer_fitting_room::is_choosing_an_item({with_step(0)}));
    memory.write(list_part + 0x78, part_at_rest | 0x120);
    CHECK(!viewer_fitting_room::is_choosing_an_item({with_step(0)}));
    memory.write(viewer_shop::list_ptr_addr, 0);
    CHECK(!viewer_fitting_room::is_choosing_an_item({with_step(0)}));
}

// B with the jobs table open leads to the unit's items (recorded: run mj-1). The game closes the list, has the step of
// "choose a unit" for a while and then the one of the items. The card goes back to its size in between, evenly.
void test_the_card_goes_back_after_b() {
    constexpr uint32_t unit_record = 0x0212b120;
    constexpr uint32_t list_part = 0x02180000;
    constexpr uint32_t item = 1;
    constexpr int pictures_until_the_items_come = 48;
    GameMemory memory;
    memory.write(viewer_fitting_room::unit_ptr_addr, unit_record);
    memory.write(viewer_shop::selected_item_addr, item);
    memory.write(viewer_shop::list_ptr_addr, 0x021ee500);
    memory.write(viewer_parts::list_count, 1);
    memory.write(viewer_parts::list, list_part);
    memory.write(list_part, viewer_shop::list_widget_class);
    memory.write(list_part + 0x78, 7);
    memory.write(viewer_fitting_room::fitting_room_step_addr, 1);
    FittingRoom room;
    room.unit.unit.ok = true;
    room.unit.unit.record = unit_record;
    room.unit.shown.id = static_cast<int>(item);
    const uint8_t* ram = memory.view().p;
    const Canvas list = room.show(unit_page(), stock_list(), ram);
    const Canvas jobs = jobs_with_a_marked_one();
    for (int picture = 0; picture < item_list_picture::pictures_of_a_change; ++picture) {
        room.show(jobs, stock_list(), ram);
    }
    CHECK(room.state.page == fitting::Page::jobs);

    memory.write(viewer_fitting_room::fitting_room_step_addr, 0);
    constexpr int list_is_closed = 5; // the picture of the list goes two or three pictures before
    const Canvas dark(256 * 192, 0);
    const Canvas empty_room(256 * 192, 0x424d54);
    Canvas before = room.state.canvas;
    int pictures_that_moved = 0;
    for (int picture = 0; picture < pictures_until_the_items_come; ++picture) {
        if (picture == list_is_closed) {
            memory.write(list_part + 0x78, 0x127);
        }
        const Canvas upper = picture < 10   ? item_list_picture::faded(jobs, 230 - 23 * picture)
                             : picture < 24 ? dark
                                            : unit_page();
        const Canvas page = room.show(upper, empty_room, ram);
        pictures_that_moved += page != before;
        before = page;
    }
    CHECK(pictures_that_moved >= 30);
    CHECK(has_same_list(before, list));
    CHECK(room.state.page != fitting::Page::roster);

    // The unit is chosen where the game has the page with its numbers.
    CHECK(!viewer_fitting_room::has_unit_page(memory.view()));
    memory.write(list_part, viewer_fitting_room::unit_numbers_part);
    CHECK(!viewer_fitting_room::has_unit_page(memory.view()));
    memory.write(list_part + 0x78, 7);
    CHECK(viewer_fitting_room::has_unit_page(memory.view()));
}

// The purchase window covers the lower rows of the list on the DS screen. Beside the jobs its own box stands there.
void test_purchase_window_stands_beside_the_jobs() {
    constexpr uint32_t box_brown = 0xa6623e;
    constexpr uint32_t window_brown = 0xe7a655;
    FittingRoom room;
    const Canvas jobs = jobs_with_a_marked_one();
    const Canvas list = room.show_until_still(jobs, stock_list(2));
    Canvas purchase = stock_list(2);
    paint_area(purchase, {0, 66, 251, 35}, window_brown);
    paint_area(purchase, {250, 101, 1, 1}, 0xae652c);
    paint_area(purchase, {157, 68, 17, 33}, 0xffffef);
    const Canvas page = room.show(jobs, purchase);
    CHECK(room.state.page == fitting::Page::jobs && has_jobs_table(page));
    CHECK(std::count(page.begin(), page.end(), box_brown) > std::count(list.begin(), list.end(), box_brown) + 1000);
    CHECK(std::count(page.begin(), page.end(), window_brown) == 0);
    // Two of the four rows stand above it, whole, and the chosen one is among them.
    const auto count = [](const Canvas& canvas, uint32_t colour) { return std::count(canvas.begin(), canvas.end(), colour); };
    CHECK(count(list, digit) > 0 && 2 * count(page, digit) == count(list, digit));
    CHECK(count(page, fitting::FittingRows::colours.mark) > 1000);
    CHECK(room.show(jobs, stock_list(2)) == list);
}

// With the jobs table open the game's memory does not name the unit. Loading there must find the room all the same, and
// the card at its size.
void test_a_state_with_the_jobs_table_open() {
    constexpr uint64_t saved_frame = 5450;
    GameMemory memory;
    memory.write(viewer_fitting_room::fitting_room_flag_addr, 1);
    memory.write(viewer_fitting_room::fitting_room_step_addr, 1);
    const uint8_t* ram = memory.view().p;
    const Canvas jobs = jobs_with_a_marked_one();
    const Canvas fading_in(256 * 192, 0);
    const auto update = [&](FittingRoom& shown, uint64_t frame) {
        shown.state.update(jobs.data(), stock_list().data(), nullptr, 0, shown.unit, shown.assets, shown.icons, true, ram,
                           nullptr, frame);
        return shown.state.canvas;
    };
    FittingRoom room;
    room.show_until_still(jobs, stock_list());
    const Canvas page = update(room, saved_frame);
    CHECK(room.state.page == fitting::Page::jobs);
    page_resume::Words saved;
    page_resume::record.append(saved, saved_frame);

    FittingRoom loaded;
    loaded.state = {};
    CHECK(loaded.state.is_in_room(ram, jobs.data(), stock_list().data(), saved_frame)); // an older state: seen
    page_resume::record = {};
    CHECK(!loaded.state.is_in_room(ram, fading_in.data(), stock_list().data(), saved_frame));
    page_resume::record.read(saved.data(), saved.size() * sizeof(uint32_t), saved_frame);
    CHECK(loaded.state.is_in_room(ram, fading_in.data(), stock_list().data(), saved_frame + 1));
    CHECK(!loaded.state.is_in_room(ram, fading_in.data(), stock_list().data(), saved_frame + 2));
    CHECK(update(loaded, saved_frame + 1) == page);
    page_resume::record = {};
}

// Between two pages the last one stays until the next is ready. A state saved then starts with that page too, in a
// program that never drew it, and not with an empty card.
void test_a_state_between_two_pages() {
    constexpr uint64_t saved_frame = 3700;
    const Canvas no_list(256 * 192, 0x424d54);
    const Canvas upper = unit_page();
    const auto update = [&](FittingRoom& shown, uint64_t frame) {
        shown.state.update(upper.data(), no_list.data(), nullptr, 0, shown.unit, shown.assets, shown.icons, true, nullptr,
                           nullptr, frame);
        return shown.state.canvas;
    };
    FittingRoom room;
    const Canvas list = room.show_until_still(upper, stock_list());
    CHECK(update(room, saved_frame) == list);
    page_resume::Words saved;
    page_resume::record.append(saved, saved_frame);
    for (const uint64_t pictures_later : {0u, 1u}) { // in a running game, in a new one
        page_resume::record.read(saved.data(), saved.size() * sizeof(uint32_t), saved_frame);
        FittingRoom loaded;
        loaded.state = {};
        CHECK(update(loaded, saved_frame + pictures_later) == list);
        CHECK(loaded.state.page == fitting::Page::compare);
        CHECK(update(loaded, saved_frame + pictures_later + 1) == list);
    }
    // Load that old plain page with the new Setup file. The card and its words must stay untouched.
    const Canvas wood(256 * 192, 0x17334a);
    const auto draw_with_wood = [&](FittingRoom& shown, const Canvas& lower, uint64_t frame) {
        shown.state.update(upper.data(), lower.data(), nullptr, 0, shown.unit, shown.assets, shown.icons,
                           true, nullptr, wood.data(), frame);
    };
    FittingRoom fresh;
    fresh.state = {};
    const auto stock = stock_list();
    for (int i = 0; i <= item_list_picture::pictures_of_a_change; ++i) {
        draw_with_wood(fresh, stock, saved_frame - 1);
    }
    draw_with_wood(fresh, no_list, saved_frame);
    CHECK(fresh.state.canvas != list);
    CHECK(fresh.state.canvas.front() == wood.front());
    for (const uint64_t frame : {saved_frame, saved_frame + 1}) {
        page_resume::record.read(saved.data(), saved.size() * sizeof(uint32_t), saved_frame);
        FittingRoom upgraded;
        upgraded.state = {};
        draw_with_wood(upgraded, no_list, frame);
        CHECK(upgraded.state.canvas == fresh.state.canvas);
    }
    page_resume::record = {};
}

// A state saved under the message: the rows behind it are whole in a program that never saw them.
void check_loaded_message(FittingRoom room, const Canvas& upper, const Canvas& lower, const uint8_t* ram) {
    constexpr uint64_t saved_frame = 5300;
    const auto update = [&](FittingRoom& shown, uint64_t frame) {
        shown.state.update(upper.data(), lower.data(), nullptr, 0, shown.unit, shown.assets, shown.icons, true, ram,
                           nullptr, frame);
        return shown.state.canvas;
    };
    const Canvas page = update(room, saved_frame);
    page_resume::Words saved;
    page_resume::record.append(saved, saved_frame);
    page_resume::under_message.append(saved, saved_frame);
    for (const uint64_t pictures_later : {0u, 1u}) { // in a running game, in a new one
        size_t size = saved.size() * sizeof(uint32_t);
        size = page_resume::under_message.read(saved.data(), size, saved_frame);
        CHECK(page_resume::record.read(saved.data(), size, saved_frame) == 0);
        FittingRoom loaded;
        loaded.state = {};
        CHECK(update(loaded, saved_frame + pictures_later) == page);
        CHECK(loaded.state.page == fitting::Page::help);
    }
    page_resume::record = {};
    page_resume::under_message = {};
}

// "Only one of these items is available for purchase." stands over the rows of the list and not at the top of the screen.
void test_message_over_the_rows_leaves_them_whole() {
    constexpr viewer_layout::Rect ds_window{31, 68, 194, 56};
    constexpr uint32_t window_teal = 0x247d86;
    GameMemory memory;
    const auto with_size = [&](int size) {
        memory.open({{ds_window, size, false}});
        return memory.view().p;
    };
    memory.write(viewer_fitting_room::fitting_room_step_addr, 1); // a list is open
    Canvas with_message = stock_list();
    paint_area(with_message, ds_window, window_teal);
    paint_area(with_message, {ds_window.x + 8, ds_window.y + 8, 160, 8}, letter);

    FittingRoom room;
    const Canvas jobs = jobs_with_a_marked_one();
    Canvas before;
    for (int picture = 0; picture < item_list_picture::pictures_of_a_change; ++picture) {
        before = room.show(jobs, stock_list(), with_size(0));
    }
    CHECK(room.state.page == fitting::Page::jobs);
    room.show(jobs, stock_list(), with_size(viewer_prompt::full));
    const Canvas page = room.show(jobs, with_message, with_size(viewer_prompt::full));
    CHECK(room.state.page == fitting::Page::help && room.state.messages.has(GameMemory::address(0)));
    constexpr int box_y = 72;
    constexpr int box_end_y = 144;
    CHECK(std::equal(page.begin(), page.begin() + box_y * fitting::width, before.begin()));
    CHECK(std::equal(page.begin() + box_end_y * fitting::width, page.end(), before.begin() + box_end_y * fitting::width));
    CHECK(page != before);
    check_loaded_message(room, jobs, with_message, with_size(viewer_prompt::full));
    room.show(jobs, with_message, with_size(0));
    CHECK(room.show(jobs, stock_list(), with_size(0)) == before);
}

// The shop's "!": new from the bazaar.
void test_the_sign_before_a_row_is_whole() {
    constexpr const auto& colours = fitting::FittingRows::colours;
    constexpr int row_y = viewer_shop::list_icon_y + viewer_shop::list_row_h;
    for (const int chosen : {0, 1}) {
        Canvas list = stock_list(chosen);
        new_item_sign_picture::paint_full_name(list, row_y, dimmed_letter);
        Canvas list_with_sign = list;
        new_item_sign_picture::paint_sign(list_with_sign, row_y);
        for (const Canvas& upper : {unit_page(), jobs_with_a_marked_one()}) {
            FittingRoom room;
            const Canvas without = room.show_until_still(upper, list);
            const Canvas page = room.show_until_still(upper, list_with_sign);
            const auto sign = new_item_sign_picture::whole_sign(page);
            CHECK(sign && new_item_sign_picture::stands_on_bare_panel(without, *sign, colours.panel, colours.mark));
        }
    }
}

} // namespace

int main() {
    test_the_sign_before_a_row_is_whole();
    test_item_info_shows_meters_and_the_marked_ability();
    test_an_ability_without_points_has_no_line_in_the_meters_place();
    test_the_list_keeps_everything_beside_the_jobs();
    test_the_buttons_answer_where_they_stand();
    test_the_card_grows_without_a_jump();
    test_the_card_goes_back_while_the_unit_loads_again();
    test_the_card_goes_back_after_b();
    test_the_list_does_not_change_when_the_card_comes_to_rest();
    test_jobs_stand_beside_item_info();
    test_item_info_comes_and_goes_softly();
    test_item_info_has_the_description_of_the_list();
    test_jobs_open_and_close_beside_item_info();
    test_the_first_trace_of_the_table_changes_nothing();
    test_jobs_stand_beside_an_item_chosen_with_the_jobs_open();
    test_purchase_window_stands_beside_the_jobs();
    test_a_state_with_the_jobs_table_open();
    test_a_state_between_two_pages();
    test_message_over_the_rows_leaves_them_whole();
    if (failures > 0) {
        return 1;
    }
    std::puts("dev_fitting_item_jobs: PASS");
    return 0;
}
