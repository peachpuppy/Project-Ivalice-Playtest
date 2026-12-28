// The Bazaar's page as a whole: the chart beside the list, the name of the marked recipe in the title, and the
// messages that the page cannot show. All pictures and memory here are made up; places and colours are the game's.
#include "dev_bazaar_cards.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <vector>

#define CHECK(condition)                                                         \
    do {                                                                         \
        if (!(condition)) {                                                      \
            std::fprintf(stderr, "line %d: %s\n", __LINE__, #condition);         \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

using viewer_layout::Rect;

namespace {

constexpr int page_width = viewer_clan::width;
constexpr int page_height = viewer_clan::height;
constexpr int screen_width = 256;
constexpr int screen_height = 192;

constexpr uint32_t panel_background = 0x176870; // behind the chart, on our page
constexpr uint32_t loot_background = 0x69cb9a;
constexpr uint32_t chosen_loot_background = 0xfbba41;
constexpr uint32_t item_background = 0x924138;
constexpr uint32_t letter = 0xdfd7cf;
constexpr uint32_t paper_letter = 0x573023;
constexpr int full_light = 16;

struct Screen {
    std::vector<uint32_t> pixels = std::vector<uint32_t>(screen_width * screen_height);

    void fill(Rect part, uint32_t colour) {
        for (int y = part.y; y < part.y + part.h; ++y) {
            for (int x = part.x; x < part.x + part.w; ++x) {
                pixels[static_cast<size_t>(y * screen_width + x)] = 0xff000000 | colour;
            }
        }
    }
    // The game darkens a screen in 16 steps, and the DS shows 6 bits of each colour.
    void darken(int light) {
        if (light == full_light) {
            return;
        }
        for (uint32_t& pixel : pixels) {
            uint32_t dark = 0;
            for (int shift = 0; shift < 24; shift += 8) {
                const uint32_t part = (pixel >> shift & 255) * static_cast<uint32_t>(light) / full_light;
                dark |= (part & ~3u) << shift;
            }
            pixel = 0xff000000 | dark;
        }
    }
};

// The chart on the upper screen: a row for each kind of loot, 32 pixels under each other, and the item under them.
// Every part of it is a bar in a colour of its own, so that each can be found again on our page.
constexpr int ds_row_step = 32;
constexpr Rect loot_row{0, 23, 256, 18};
constexpr Rect item_row{0, 154, 256, 38};
constexpr uint32_t picture_colour = 0x204080;
constexpr uint32_t material_colour = 0x80c020;
constexpr uint32_t grades_colour = 0xc06040;
constexpr int short_name = 40;
constexpr int long_name = 110; // reaches over the grades of the item

Screen chart_screen(uint32_t loot_colour, int item_name_width, int kinds = 1) {
    Screen screen;
    for (int kind = 0; kind < kinds; ++kind) {
        const int down = ds_row_step * kind;
        screen.fill({loot_row.x, loot_row.y + down, loot_row.w, loot_row.h}, loot_colour);
        screen.fill({4, 30 + down, 10, 4}, picture_colour);
        screen.fill({24, 30 + down, 30, 4}, letter);
        screen.fill({80, 30 + down, 60, 4}, material_colour);
        screen.fill({200, 30 + down, 40, 4}, grades_colour);
    }
    screen.fill(item_row, item_background);
    screen.fill({20, 164, item_name_width, 4}, letter);
    screen.fill({190, 160, 50, 10}, grades_colour);
    return screen;
}

// The border that the game draws round the slot that is being filled.
constexpr uint32_t slot_border = 0x00ebcb;

void draw_slot_border(Screen& screen, int kind) {
    screen.fill({0, 19 + ds_row_step * kind, 256, 3}, slot_border);
}

struct Chart {
    std::vector<uint32_t> page = std::vector<uint32_t>(page_width * page_height);

    explicit Chart(const Screen& screen, int kinds = 1, int slot = -1) {
        viewer_clan::Layout hits;
        viewer_bazaar::Painter painter{page, hits, nullptr};
        viewer_bazaar::draw_empty_card(painter);
        viewer_bazaar::draw_chart(painter, screen.pixels.data(), kinds, slot);
    }
    uint32_t dot(int x, int y) const {
        return page[static_cast<size_t>(y * page_width + x)];
    }
};

// `light` sixteenths of the colour over what is left of our panel. The rounding differs by a few steps.
bool is_mixed_with_panel(uint32_t pixel, uint32_t colour, int light) {
    for (int shift = 0; shift < 24; shift += 8) {
        const int panel_part = static_cast<int>(panel_background >> shift & 255) * (full_light - light) / full_light;
        const int colour_part = static_cast<int>(colour >> shift & 255) * light / full_light;
        if (std::abs(static_cast<int>(pixel >> shift & 255) - panel_part - colour_part) > 4) {
            return false;
        }
    }
    return true;
}

// While the upper screen is still dark, the loot and the item come out of our panel, each with all its parts.
void test_whole_chart_comes_out_of_the_panel() {
    for (const uint32_t loot_colour : {loot_background, chosen_loot_background}) {
        for (const int name_width : {short_name, long_name}) {
            const bool is_long = name_width == long_name;
            const int row_y = is_long ? 33 : 34;
            const int material_y = row_y + (is_long ? 16 : 18);
            const int item_name_y = is_long ? 130 : 147;
            const int grades_y = is_long ? 145 : 144;
            for (const int light : {5, 8, 12, 15, 16}) {
                Screen screen = chart_screen(loot_colour, name_width);
                screen.darken(light);
                const Chart chart(screen);

                CHECK(is_mixed_with_panel(chart.dot(300, row_y + 4), loot_colour, light));
                CHECK(is_mixed_with_panel(chart.dot(226 + 8, row_y + 1 + 8), picture_colour, light));
                CHECK(is_mixed_with_panel(chart.dot(244 + 10, row_y + 1 + 8), letter, light));
                CHECK(is_mixed_with_panel(chart.dot(303 + 20, row_y + 1 + 7), grades_colour, light));
                CHECK(is_mixed_with_panel(chart.dot(243 + 20, material_y + 7), material_colour, light));

                CHECK(is_mixed_with_panel(chart.dot(300, 171), item_background, light));
                CHECK(is_mixed_with_panel(chart.dot(225 + 20, item_name_y + 7), letter, light));
                CHECK(is_mixed_with_panel(chart.dot(304 + 20, grades_y + 6), grades_colour, light));
            }
        }
    }
}

// Under an item with a long name the rows of loot stand closer together. They move there as its box comes up.
void test_rows_draw_together_as_the_item_comes_up() {
    constexpr int kinds = 3;
    constexpr int ds_item_top = 154;
    constexpr uint32_t item_top_edge = 0xba6141;
    const auto last_row_y = [&](int rows_below) {
        Screen screen = chart_screen(loot_background, 0, kinds);
        screen.fill({0, 120, 256, 72}, 0x08718a);
        screen.fill({0, ds_item_top + rows_below - 1, 256, 1}, item_top_edge);
        screen.fill({0, ds_item_top + rows_below, 256, 38 - rows_below}, item_background);
        screen.fill({20, 164 + rows_below, long_name, 2}, letter);
        const Chart chart(screen, kinds);
        constexpr uint32_t row_edge = 0x0a555f;
        int y = 90;
        while (chart.dot(300, y) != row_edge || chart.dot(300, y + 1) != loot_background) {
            ++y;
        }
        return y;
    };
    CHECK(last_row_y(0) == 97);
    CHECK(last_row_y(8) == 99);
    CHECK(last_row_y(19) == 102);
    CHECK(last_row_y(24) == 103);
}

// The rows touch there, and the border of the slot that is being filled still stands whole round it.
void test_border_lies_over_the_next_row() {
    constexpr int kinds = 3;
    constexpr int first_row_y = 33, row_height = 32;
    for (int slot = 0; slot < kinds; ++slot) {
        Screen screen = chart_screen(loot_background, long_name, kinds);
        draw_slot_border(screen, slot);
        const Chart chart(screen, kinds, slot);
        const int bottom = first_row_y + row_height * (slot + 1);
        CHECK(chart.dot(296, bottom - 1) == slot_border && chart.dot(296, bottom) == slot_border);
        CHECK(chart.dot(222, bottom - 10) == slot_border && chart.dot(371, bottom - 10) == slot_border);
    }
}

// In a black picture there is neither loot nor an item yet, only our empty panel.
void test_no_chart_while_the_screen_is_black() {
    Screen screen = chart_screen(loot_background, short_name);
    screen.darken(0);
    const Chart chart(screen);
    for (int y = 34; y < 173; ++y) {
        for (int x = 224; x < 370; ++x) {
            CHECK(chart.dot(x, y) == panel_background);
        }
    }
}

// The game's memory with one of the Bazaar's two lists open, and the lower screen with that list.
struct BazaarPage {
    static constexpr uint32_t ram_start = 0x02000000;
    static constexpr uint32_t messages = 0x02310000; // where our made-up list of messages stands
    static constexpr uint32_t window = messages + 0x400;
    static constexpr uint32_t rows = 0x02331000; // the rows of the list
    static constexpr uint32_t first_part = 0x02200000;
    static constexpr uint32_t bytes_of_part = 0x200;
    static constexpr int row_height = 16;
    static constexpr uint32_t button = 0x020deb14;
    static constexpr uint32_t text_of_back = 0x4a;
    static constexpr uint32_t text_of_remove = 0x4b;
    static constexpr uint32_t materials_list = 0x0210ba24;
    static constexpr uint32_t materials_words = 0x0210b2c0;

    std::vector<uint8_t> ram = std::vector<uint8_t>(0x400000);
    std::vector<uint32_t> parts; // the kinds of the open parts, in the order of their places
    Screen upper;
    Screen lower;
    viewer_bazaar::State bazaar;

    BazaarPage() {
        constexpr uint32_t scene_of_the_shop = 0x00090002;
        constexpr uint32_t first_message = 0x021299ec;
        put(viewer_page_memory::scene_addr, scene_of_the_shop);
        put(first_message, messages);
        open_recipes();
    }
    void open_recipes() {
        namespace memory = viewer_page_memory;
        open_parts({memory::battle_root[2], memory::list_box, button, memory::menu_list});
        put(address_of(button) + 0x7c, text_of_back);
        open_list(memory::list_box, 0);
        draw_recipes(-1);
    }
    void open_materials() {
        namespace memory = viewer_page_memory;
        constexpr uint32_t frame = 0x020e40bc;
        open_parts({memory::battle_root[2], frame, button, memory::loot_picker, button, memory::loot_list,
                    materials_words, materials_list, memory::loot_owner});
        put(address_of(button) + 0x7c, text_of_back);
        put(first_part + 4 * bytes_of_part + 0x7c, text_of_remove);
        open_list(materials_list, 1);
        draw_materials();
    }
    void open_no_list() {
        open_parts({viewer_page_memory::battle_root[2]});
    }
    void open_parts(std::vector<uint32_t> kinds) {
        parts = std::move(kinds);
        for (uint32_t i = 0; i < viewer_page_memory::widget_max; ++i) {
            const uint32_t part = first_part + bytes_of_part * i;
            put(viewer_parts::list + 4 * i, i < parts.size() ? part : 0);
            put(part, i < parts.size() ? parts[i] : 0);
            put(part + 0x78, 7); // it stands
        }
        put(viewer_parts::list_count, static_cast<uint32_t>(parts.size()));
    }
    void open_list(uint32_t kind, uint32_t page) {
        constexpr uint32_t page_and_kinds = 0x02139b70;
        constexpr uint32_t list_of_rows = 0x020b31e8;
        put(page_and_kinds, 1 << 8 | page); // one kind of loot
        put(page_and_kinds + 8, 0x40);
        put(page_and_kinds + 12, 0xffffffff);
        put(page_and_kinds + 16, 0xffffffff);
        put(address_of(kind) + 8, rows);
        put(rows, list_of_rows);
        put(rows + 0x78, 0x1f);
    }
    uint32_t address_of(uint32_t kind) const {
        const auto place = std::find(parts.begin(), parts.end(), kind) - parts.begin();
        return first_part + bytes_of_part * static_cast<uint32_t>(place);
    }
    // `way`: 0 is away, 4096 in place.
    void part_moves(uint32_t kind, int way) {
        constexpr uint32_t on_its_way_in = 2;
        put(address_of(kind) + 0x60, on_its_way_in << 16 | static_cast<uint32_t>(way));
        put(address_of(kind) + 0x78, 0x107);
    }
    void put(uint32_t address, uint32_t value) {
        for (int i = 0; i < 4; ++i) {
            ram[address - ram_start + static_cast<uint32_t>(i)] = static_cast<uint8_t>(value >> (8 * i));
        }
    }

    // Each row's name is a bar, one pixel longer in every row, so that they can be told apart.
    static int name_width(int row) {
        return 40 + row;
    }
    void draw_recipes(int marked_row) {
        constexpr int header_y = 8;
        draw_header(header_y);
        for (int row = 0; row < 5; ++row) {
            const int y = header_y + 25 + row_height * row;
            const uint32_t background = row == marked_row ? 0xff7d4d : 0x8e4534;
            lower.fill({164, y, 70, row_height}, background);
            lower.fill({36, y + 8, name_width(row), 1}, letter);
        }
        lower.fill({233, header_y + 106, 1, 1}, 0x652c2c);
    }
    void draw_materials(int down = 0) {
        const int header_y = 25 + down;
        draw_header(header_y);
        for (int row = 0; row < 5; ++row) {
            lower.fill({36, header_y + 12 + row_height * row + 8, name_width(row), 1}, letter);
        }
    }
    void draw_header(int y) {
        lower.fill({0, 0, screen_width, screen_height}, 0xa24d38);
        lower.fill({6, y, 1, 10}, 0x4d1c1c);
    }
    void draw_window(Rect box) {
        lower.fill(box, 0x963c2c);
    }
    void open_window(Rect box, int size) {
        put(messages, window);
        put(window + 0x274, window);
        put(window + 0x10, static_cast<uint32_t>(box.y) << 16 | static_cast<uint32_t>(box.x));
        put(window + 0x14, static_cast<uint32_t>(box.h) << 16 | static_cast<uint32_t>(box.w));
        put(window + 0x1a8, static_cast<uint32_t>(size));
        put(window + 0x270, 6);
        put(window + 0x320, 0xffffffff);
    }
    void close_window() {
        put(messages, 0);
    }
    void next_picture(uint64_t frame = 0) {
        bazaar.update(upper.pixels.data(), lower.pixels.data(), ram.data(), nullptr, frame);
    }
    uint32_t dot(int x, int y) const {
        return bazaar.canvas[static_cast<size_t>(y * page_width + x)];
    }
    // How long the name is that stands in the title, on the right of our page's own.
    int title_width() const {
        constexpr int title_x = 231;
        constexpr int title_y = 12;
        int width = 0;
        while (dot(title_x + width, title_y + 8) == letter) {
            ++width;
        }
        return width;
    }
};

// The name of the marked recipe stands in the title. It stays there while the list moves and shows no marked row.
void test_title_names_the_marked_recipe() {
    BazaarPage page;
    page.next_picture();
    CHECK(page.bazaar.visible && page.title_width() == 0);
    for (const int row : {0, 3, 4}) {
        page.draw_recipes(row);
        page.next_picture();
        CHECK(page.title_width() == BazaarPage::name_width(row));
    }

    page.draw_recipes(-1);
    page.part_moves(viewer_page_memory::list_box, 2000);
    page.next_picture(); // memory is one picture ahead: on the screen the list still stands
    CHECK(page.title_width() == 0);

    page.draw_recipes(1);
    page.next_picture();
    CHECK(page.title_width() == BazaarPage::name_width(1));
    page.draw_recipes(-1);
    page.next_picture();
    CHECK(page.title_width() == BazaarPage::name_width(1));
}

// The recipe list has gone by the time the player saves on the materials page.
void test_materials_title_on_load() {
    BazaarPage page;
    page.draw_recipes(3);
    page.next_picture(48);
    page.open_materials();
    page.next_picture(49);
    page.next_picture(50);
    CHECK(page.title_width() == BazaarPage::name_width(3));
    auto& saved = bazaar_resume::title;
    std::vector<uint32_t> scene{1};
    saved.append(scene, 50);
    CHECK(scene.size() == 2 + bazaar_resume::fields + bazaar_resume::pixels && scene[1] == bazaar_resume::tag);
    const auto bytes = scene.size() * sizeof(uint32_t);
    for (uint64_t frame : {50u, 51u, 52u}) {
        CHECK(saved.read(scene.data(), bytes, 4, 50) == 4);
        BazaarPage fresh;
        fresh.open_materials();
        fresh.next_picture(frame);
        CHECK(fresh.title_width() == (frame == 52 ? 0 : BazaarPage::name_width(3)));
    }
    CHECK(saved.read(scene.data(), bytes, 4, 50) == 4);
    BazaarPage other;
    other.draw_recipes(1);
    other.next_picture(51);
    CHECK(other.title_width() == BazaarPage::name_width(1));
    CHECK(saved.read(scene.data(), bytes - 1, 4, 50) == bytes - 1 && !saved.loaded);
    scene[1] = 0;
    CHECK(saved.read(scene.data(), bytes, 4, 50) == bytes && !saved.loaded);
}

// A window that our page cannot show whole: the game's own screens take over, and nothing on our page can be touched.
void test_page_makes_way_for_a_window_it_cannot_show() {
    BazaarPage page;
    page.next_picture();
    CHECK(page.bazaar.visible && !page.bazaar.hits.pieces.empty());

    constexpr Rect too_small_for_words{0, 0, 8, 8};
    page.open_window(too_small_for_words, 4096);
    page.next_picture();
    CHECK(!page.bazaar.visible && page.bazaar.hits.pieces.empty());

    page.close_window();
    page.next_picture();
    CHECK(page.bazaar.visible && !page.bazaar.hits.pieces.empty());
}

// A name that is too long even without blanks between its words ends with three dots. The title has it in full.
void test_too_long_name_ends_with_dots() {
    constexpr int ds_name_width = 127;
    constexpr int name_x = 37;
    constexpr int name_room = 106;
    constexpr int first_row_y = 73;
    BazaarPage page;
    page.draw_recipes(0);
    page.lower.fill({36, 33 + 8, ds_name_width, 1}, letter);
    page.next_picture();

    constexpr int letters_end = name_x + name_room - 5;
    CHECK(page.dot(letters_end - 1, first_row_y + 8) == paper_letter && page.dot(letters_end, first_row_y + 8) != paper_letter);
    for (const int x : {letters_end, letters_end + 2, letters_end + 4}) {
        CHECK(page.dot(x, first_row_y + 11) == paper_letter && page.dot(x + 1, first_row_y + 11) != paper_letter);
    }
    CHECK(page.title_width() == ds_name_width);
}

// The page comes over the shop with its first list only. Later its lists change on a card that stands.
void test_card_comes_in_only_once() {
    BazaarPage page;
    page.part_moves(viewer_page_memory::list_box, 0);
    page.next_picture();
    page.part_moves(viewer_page_memory::list_box, 2000);
    page.next_picture();
    page.next_picture();
    CHECK(page.bazaar.visible && page.bazaar.above > 0);

    page.open_recipes();
    page.next_picture();
    page.next_picture();
    CHECK(page.bazaar.above == 0);

    page.open_materials();
    page.part_moves(BazaarPage::materials_list, 2000);
    page.next_picture();
    page.draw_materials(80);
    page.next_picture();
    CHECK(page.bazaar.visible && page.bazaar.above == 0);
}

// The materials are left before their list has come in whole: the empty card goes, never the recipes from before.
void test_page_that_never_stood_leaves_empty() {
    constexpr uint32_t empty_paper = 0xe9cd95;
    BazaarPage page;
    page.next_picture();
    page.next_picture();
    page.open_materials();
    page.part_moves(BazaarPage::materials_list, 2000);
    page.next_picture();
    page.draw_materials(80);
    page.next_picture();

    page.open_no_list();
    page.next_picture();
    page.next_picture();
    CHECK(page.bazaar.visible);
    for (int y = 60; y < 170; ++y) {
        CHECK(page.dot(44, y) == empty_paper);
    }
}

// What stands under a message is known from the pictures before it, but only from those of the same page.
void test_rows_under_a_message() {
    constexpr Rect box{26, 60, 200, 40};
    constexpr int covered_row_y = 69 + 18 * 2; // the third row of the materials
    const auto has_name = [&](const BazaarPage& page) {
        for (int y = covered_row_y; y < covered_row_y + 16; ++y) {
            if (page.dot(44, y) == paper_letter) {
                return true;
            }
        }
        return false;
    };

    BazaarPage known;
    known.open_materials();
    known.next_picture();
    CHECK(has_name(known));
    known.open_window(box, 256);
    known.draw_window(box);
    known.next_picture();
    CHECK(has_name(known));

    BazaarPage unknown;
    unknown.next_picture();
    unknown.open_materials();
    unknown.open_window(box, 256);
    unknown.draw_window(box);
    unknown.next_picture();
    CHECK(unknown.bazaar.visible && !has_name(unknown));
}

// "Back" slides in from the right. The badge with its letter is looked for where the game has it by now.
void test_back_button_is_followed() {
    constexpr uint32_t badge_face = 0xffffef;
    constexpr int ds_badge_x = 230, ds_badge_y = 172;
    constexpr int badge_x = 341, face_y = 191;
    constexpr int way = 3737, still_to_go = 12; // of 137 pixels
    const auto draw_badge = [&](BazaarPage& page, int x) {
        page.draw_recipes(-1);
        page.lower.fill({x + 3, ds_badge_y, 6, 1}, 0);
        page.lower.fill({x + 5, ds_badge_y + 1, 1, 1}, badge_face);
    };
    BazaarPage page;
    draw_badge(page, ds_badge_x);
    page.next_picture();
    CHECK(page.dot(badge_x + 5, face_y) == badge_face);

    page.part_moves(BazaarPage::button, way);
    page.next_picture(); // memory is one picture ahead: on the screen the button still stands
    draw_badge(page, ds_badge_x + still_to_go);
    page.next_picture();
    CHECK(page.dot(badge_x + 5 + still_to_go, face_y) == badge_face);
    CHECK(page.dot(badge_x + 5, face_y) != badge_face);
}

} // namespace

int main() {
    test_whole_chart_comes_out_of_the_panel();
    test_rows_draw_together_as_the_item_comes_up();
    test_border_lies_over_the_next_row();
    test_no_chart_while_the_screen_is_black();
    test_title_names_the_marked_recipe();
    test_materials_title_on_load();
    test_page_makes_way_for_a_window_it_cannot_show();
    test_too_long_name_ends_with_dots();
    test_card_comes_in_only_once();
    test_page_that_never_stood_leaves_empty();
    test_rows_under_a_message();
    test_back_button_is_followed();
    std::puts("dev bazaar page: all checks passed");
}
