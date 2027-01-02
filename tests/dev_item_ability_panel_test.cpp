// Item List, Item Info (R) with the jobs table (L): the left panel shows the chosen item and its abilities, and nothing of
// Item Info lies over the table. Authored pixels only: places and colours are the game's, the words are bars.
#include "dev_item_cards.hpp"
#include "item_info_picture.hpp"
#include "item_list_picture.hpp"
#include "kind_bar_picture.hpp"

#include <cstdio>

namespace panel = viewer_item_ability_panel;
using viewer_clan::Rect;
using viewer_item_cards::Canvas;
using namespace item_info_picture;

namespace {

constexpr uint32_t untouched = 0x123456;

constexpr panel::Place frame = panel::on_tall_card;
constexpr panel::Place narrow_place{12, 47, 101, 134};

int failures = 0;

void check(bool passed, int line) {
    if (!passed) {
        ++failures;
        std::printf("check failed at line %d\n", line);
    }
}
#define CHECK(condition) check((condition), __LINE__)

// W is 12 columns wide, the letters of ABILITIES 9. They end as low as the game's own (row 12).
viewer_law::Assets wide_letters() {
    viewer_law::Assets assets;
    assets.font.chars = {'W', 'A', 'B', 'I', 'L', 'T', 'E', 'S'};
    const auto count = static_cast<uint8_t>(assets.font.chars.size());
    assets.font.width.assign(count, 9);
    assets.font.width.front() = 12;
    // All of them share one picture. Its place follows the list of places, four bytes for each letter.
    const auto picture = static_cast<uint8_t>(2 + 4 * count);
    assets.font.image = {count, 0};
    for (int i = 0; i < count; ++i) {
        assets.font.image.insert(assets.font.image.end(), {picture, 0, 0, 0});
    }
    assets.font.image.insert(assets.font.image.end(), {24, 0x80, 0, 0});
    assets.font.image.resize(picture + 24u, 0xff);
    return assets;
}

Canvas draw_panel(const std::string& item_name, const Canvas& screen, viewer_clan::Layout& hits,
                  panel::Place place = panel::on_tall_card) {
    static const viewer_law::Assets assets = wide_letters();
    Canvas card(static_cast<size_t>(viewer_clan::width * viewer_clan::height), untouched);
    panel::Panel(card, hits, &assets, place).draw(item_name, screen.data(), [](int, int) {});
    return card;
}

bool is_only_inside_panel(const Canvas& card, panel::Place place) {
    for (int y = 0; y < viewer_clan::height; ++y) {
        for (int x = 0; x < viewer_clan::width; ++x) {
            const bool is_inside = x >= place.x && x < place.x + place.width &&
                                   y >= place.y && y < place.y + place.height;
            if (!is_inside && card[static_cast<size_t>(y * viewer_clan::width + x)] != untouched) {
                return false;
            }
        }
    }
    return true;
}

int count_colour(const Canvas& card, uint32_t colour) {
    return static_cast<int>(std::count(card.begin(), card.end(), colour));
}

void test_reads_the_abilities_and_the_marked_one() {
    const Canvas screen = item_info({{{40}, 30}, {{40}, 30}}, 1);
    const std::vector<panel::Ability> abilities = panel::read_abilities(screen.data(), narrow_place);
    CHECK(abilities.size() == 2);
    CHECK(!abilities[0].is_marked && abilities[1].is_marked);
    CHECK(abilities[0].job.x == 190 && abilities[0].job.width == 30);
    CHECK(panel::read_abilities(item_info({}, -1).data(), narrow_place).empty());
}

void test_long_name_takes_two_lines_and_job_moves_beside_it() {
    const Canvas screen = item_info({{{45, 45}, 30}, {{45, 40}, 30}}, 0);
    const std::vector<panel::Ability> abilities = panel::read_abilities(screen.data(), narrow_place);
    CHECK(abilities[0].name.size() == 2 && abilities[0].has_job_beside_name);
    CHECK(abilities[1].name.size() == 1 && !abilities[1].has_job_beside_name);
}

void test_item_name_breaks_at_space_and_hyphen() {
    const viewer_law::Assets assets = wide_letters();
    const viewer_clan::DrawData data{&assets};
    CHECK(panel::item_name_lines(data, "WWW WW", narrow_place) == std::vector<std::string>{"WWW WW"});
    CHECK((panel::item_name_lines(data, "WWWW WWWW", narrow_place) == std::vector<std::string>{"WWWW", "WWWW"}));
    CHECK((panel::item_name_lines(data, "WWWW-WWWW", narrow_place) == std::vector<std::string>{"WWWW-", "WWWW"}));
}

// The two fullest panels: three abilities under a long item name, or under a short one with a long ability. On the tall
// card the first one fits only with jobs beside the names of their abilities.
void test_nothing_leaves_the_panel() {
    const AbilityPicture short_name{{45}, 30};
    const AbilityPicture long_name{{90}, 60};
    const AbilityPicture name_of_two_lines{{60, 50}, 30};
    struct FullPanel {
        std::string item_name;
        std::vector<AbilityPicture> abilities;
    };
    const std::vector<FullPanel> full_panels{
        {"WWWW WWWW", {long_name, short_name, short_name}},
        {"W", {long_name, name_of_two_lines, long_name}},
    };
    for (const FullPanel& full : full_panels) {
        const Canvas screen = item_info(full.abilities, 2);
        for (const panel::Place place : {narrow_place, panel::on_tall_card}) {
            viewer_clan::Layout hits;
            const Canvas card = draw_panel(full.item_name, screen, hits, place);
            CHECK(is_only_inside_panel(card, place));
            const int rim_y = place.y + place.height - 3;
            for (int x = place.x + 7; x < place.x + place.width - 7; ++x) {
                const uint32_t below = card[static_cast<size_t>(rim_y * viewer_clan::width + x)];
                CHECK(below != panel::tag_brown && below != panel::text_gold && below != panel::marked_brown);
            }
            CHECK(count_colour(card, gauge_rim) == 3 * (2 * 62 + 2 * 6));
        }
    }
}

// On the DS the plate of the job covers the lower right part of the gauge. Ours is whole, with a fill of one length, on
// the panel and on the page of Item Info alone.
void test_gauges_are_whole() {
    const viewer_law::Assets assets = wide_letters();
    for (const int fill : {0, 1, 2, 24, 25, 26, 45, 61, 62}) {
        const Canvas screen = item_info({{{45}, 30, fill}}, 0);
        const int fill_pixels = 5 * fill + std::max(fill - 2, 0);
        viewer_clan::Layout hits;
        const auto check_gauge = [&](const Canvas& card) {
            CHECK(count_colour(card, gauge_rim) == 2 * 62 + 2 * 6);
            CHECK(count_colour(card, gauge_fill) == fill_pixels);
            CHECK(count_colour(card, gauge_ground) == 62 * 6 - fill_pixels);
            CHECK(count_colour(card, plate_rim) == 0 && count_colour(card, job_plate) == 0);
        };
        check_gauge(draw_panel("W", screen, hits));
        Canvas page(static_cast<size_t>(viewer_clan::width * viewer_clan::height), untouched);
        viewer_item_cards::Painter(page, hits, &assets).draw_abilities(screen.data(), {});
        check_gauge(page);
        CHECK(count_colour(page, 0x2496a6) == 0 && count_colour(page, 0x2cefb6) == 0);
    }
}

// Three abilities leave little room under the word ABILITIES. It stays whole when the first one is the marked one.
void test_mark_of_the_first_ability_leaves_the_word_whole() {
    viewer_clan::Layout hits;
    const std::vector<AbilityPicture> abilities(3, AbilityPicture{{45}, 30});
    const Canvas first_marked = draw_panel("W", item_info(abilities, 0), hits);
    const Canvas last_marked = draw_panel("W", item_info(abilities, 2), hits);
    CHECK(count_colour(first_marked, panel::text_gold) == count_colour(last_marked, panel::text_gold));
}

// A click on an ability reaches the same ability on the DS, whatever its height here.
void test_click_reaches_the_row() {
    viewer_clan::Layout hits;
    draw_panel("W", item_info({{{45, 45}}, {{40}}, {{40}}}, 0), hits);
    CHECK(hits.pieces.size() == 3);
    for (int i = 0; i < 3; ++i) {
        const auto& row = hits.pieces[static_cast<size_t>(i)];
        const int middle_y = row.y + row.source.h / 2;
        const auto touched = viewer_clan::touch(hits, viewer_clan::width, viewer_clan::height, 60, middle_y);
        const int ds_row_y = 192 + panel::ds::first_row_y + panel::ds::row_step * i;
        CHECK(touched.y >= ds_row_y && touched.y < ds_row_y + 34 && touched.x >= 113);
    }
}

// The whole page, in the order in which the player opens it: the list, R, L, R.
void test_page_has_no_item_info_over_the_jobs() {
    using namespace viewer_item_cards;
    const Canvas list = item_list_picture::item_list();
    const Canvas info = item_info({{{40}}, {{40}}}, 0);
    const Canvas table = jobs_table();
    const Canvas other_upper = item_list_picture::item_page();

    viewer_shop::Tracker shop;
    shop.unit_list = true;
    State state;
    const auto show = [&](const Canvas& upper, const Canvas& lower) {
        state.update(upper.data(), lower.data(), shop, nullptr);
    };
    const auto show_until_still = [&](const Canvas& upper, const Canvas& lower) {
        for (int picture = 0; picture < item_list_picture::pictures_of_a_change; ++picture) {
            show(upper, lower);
        }
    };
    const auto arrow_columns = [&] {
        int coloured = 0;
        for (int y = 3; y < 40; ++y) {
            for (const int left : {18, 341}) {
                for (int x = left; x < left + 18; ++x) {
                    const uint32_t pixel = state.canvas[static_cast<size_t>(y * width + x)];
                    coloured += pixel == kind_bar_picture::arrow_gold || pixel == kind_bar_picture::arrow_grey;
                }
            }
        }
        return coloured;
    };

    show(other_upper, list);
    CHECK(state.page == Page::list && arrow_columns() > 0);
    show_until_still(table, list);
    CHECK(state.page == Page::jobs && arrow_columns() > 0);
    const Canvas jobs_beside_list = state.canvas;
    show_until_still(other_upper, info);
    CHECK(state.page == Page::abilities && arrow_columns() == 0);
    show_until_still(table, info);
    CHECK(state.page == Page::abilities && arrow_columns() == 0);
    const int panel_end_x = frame.x + frame.width;
    for (int y = frame.y; y < frame.y + frame.height; ++y) {
        for (int x = panel_end_x; x < width; ++x) {
            const size_t place = static_cast<size_t>(y * width + x);
            if (state.canvas[place] != jobs_beside_list[place]) {
                CHECK(!"the jobs table differs from the one beside the list");
                return;
            }
        }
    }
    show_until_still(table, list);
    CHECK(state.page == Page::jobs && state.canvas == jobs_beside_list);
}

} // namespace

int main() {
    test_reads_the_abilities_and_the_marked_one();
    test_long_name_takes_two_lines_and_job_moves_beside_it();
    test_item_name_breaks_at_space_and_hyphen();
    test_gauges_are_whole();
    test_nothing_leaves_the_panel();
    test_mark_of_the_first_ability_leaves_the_word_whole();
    test_click_reaches_the_row();
    test_page_has_no_item_info_over_the_jobs();
    if (failures > 0) {
        return 1;
    }
    std::puts("dev_item_ability_panel: PASS");
    return 0;
}
