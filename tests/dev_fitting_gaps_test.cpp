// What the Fitting Room shows of a unit besides its items: the MVP monument beside the five slots, HP and MP at the foot
// of their panel, and the Alchemist's fifth ability line on the page of the units. Made-up art and names; no game data.
#include "dev_fitting_cards.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            std::fprintf(stderr, "check failed at line %d: %s\n", __LINE__, #x);                                       \
            std::exit(1);                                                                                              \
        }                                                                                                              \
    } while (0)

using namespace viewer_fitting_cards;

namespace {

constexpr uint32_t paper = 0xe8cc90;
constexpr uint8_t sign_a = 1, sign_r = 2, sign_p = 3; // the colour that each sign is filled with

// Colour `index` of each palette is a colour of its own.
std::vector<uint8_t> made_up_palettes(size_t count) {
    std::vector<uint8_t> palettes(count * 32);
    for (size_t i = 0; i < count * 16; ++i) {
        palettes[2 * i] = static_cast<uint8_t>(i);
        palettes[2 * i + 1] = static_cast<uint8_t>(i >> 8 | 0x40);
    }
    return palettes;
}

void fill_sign(std::vector<uint8_t>& tiles, const viewer_shop::PageSprite& sign, uint8_t colour) {
    const size_t bytes = viewer_shop::page_art_tile_bytes;
    std::fill_n(tiles.begin() + static_cast<long>(sign.tile * bytes), 4 * bytes, static_cast<uint8_t>(colour * 17));
}

void add_page_art(viewer_law::Assets& assets) {
    std::vector<uint8_t> tiles(viewer_shop::page_art_tiles * viewer_shop::page_art_tile_bytes);
    fill_sign(tiles, viewer_shop::sprite_tag_a, sign_a);
    fill_sign(tiles, viewer_shop::sprite_tag_r, sign_r);
    fill_sign(tiles, viewer_shop::sprite_tag_p, sign_p);
    const auto palettes = made_up_palettes(viewer_shop::page_art_palettes);
    CHECK(assets.page_art.set(tiles.data(), tiles.size(), palettes.data(), palettes.size()));
}

// Every letter is a box of four columns and ten rows in a cell of five columns, so a word that reaches too far is seen.
void add_font(viewer_law::Assets& assets) {
    constexpr int head_bytes = 4, rows = 10, first_row = 2;
    constexpr uint8_t four_inked_columns = 0xff;
    auto& font = assets.font;
    for (int letter = ' '; letter < 127; ++letter) {
        font.chars.push_back(static_cast<uint16_t>(letter));
        font.width.push_back(5);
    }
    const size_t space = 2 + 4 * font.chars.size(), box = space + head_bytes;
    font.image.assign(box + head_bytes + 4 * rows, 0);
    font.image[space] = head_bytes;
    font.image[box] = head_bytes + 4 * rows;
    font.image[box + 1] = first_row << 4;
    for (size_t row = 0; row < rows; ++row) {
        font.image[box + head_bytes + 4 * row] = four_inked_columns;
    }
    for (size_t i = 0; i < font.chars.size(); ++i) {
        const uint32_t place = static_cast<uint32_t>(i == 0 ? space : box);
        std::memcpy(font.image.data() + 2 + 4 * i, &place, sizeof(place));
    }
}

bool has_sign(const viewer_law::Assets& assets, const Canvas& canvas, const viewer_shop::PageSprite& sign,
              uint8_t colour, int x, int y) {
    for (int row = 0; row < sign.h; ++row) {
        for (int column = 0; column < sign.w; ++column) {
            const uint32_t pixel = canvas[static_cast<size_t>((y + row) * width + x + column)];
            if (pixel != assets.page_art.rgb[static_cast<size_t>(sign.pal * 16 + colour)]) {
                return false;
            }
        }
    }
    return true;
}

Canvas draw_unit(const viewer_law::Assets& assets, Tracker& tracker, bool is_alchemist) {
    tracker.unit.has_items_line = is_alchemist;
    tracker.abilities = viewer_fitting_room::ability_lines(tracker.unit);
    Canvas canvas(static_cast<size_t>(width * height), paper);
    draw_abilities_of_unit(canvas, DrawData{&assets}, tracker);
    return canvas;
}

void set_name(Tracker& tracker, size_t line, size_t letters) {
    auto& name = tracker.ability_name[line];
    std::fill_n(name.begin(), letters, 'a');
    name[letters] = 0;
}

// Beside a sign at this place.
bool has_name(const Canvas& canvas, int x, int y) {
    const int middle_row = y + 5, first_letter = x + ability_name_dx + 1;
    return canvas[static_cast<size_t>(middle_row * width + first_letter)] != paper;
}

void check_ability_lines(const viewer_law::Assets& assets) {
    Tracker tracker;
    const Canvas usual = draw_unit(assets, tracker, false);
    CHECK(has_sign(assets, usual, viewer_shop::sprite_tag_a, sign_a, 175, 159));
    CHECK(has_sign(assets, usual, viewer_shop::sprite_tag_a, sign_a, 175, 175));
    CHECK(has_sign(assets, usual, viewer_shop::sprite_tag_r, sign_r, 280, 159));
    CHECK(has_sign(assets, usual, viewer_shop::sprite_tag_p, sign_p, 280, 175));
    CHECK(usual[156 * width + 367] == rule_colour);

    const Canvas alchemist = draw_unit(assets, tracker, true);
    CHECK(has_sign(assets, alchemist, viewer_shop::sprite_tag_a, sign_a, 175, 159));
    CHECK(has_sign(assets, alchemist, viewer_shop::sprite_tag_a, sign_a, 175, 175));
    CHECK(has_sign(assets, alchemist, viewer_shop::sprite_tag_a, sign_a, 254, 143));
    CHECK(has_sign(assets, alchemist, viewer_shop::sprite_tag_r, sign_r, 254, 159));
    CHECK(has_sign(assets, alchemist, viewer_shop::sprite_tag_p, sign_p, 254, 175));
    CHECK(alchemist[156 * width + 247] == rule_colour && alchemist[156 * width + 248] == paper);
}

// "Items" is the third line of the DS. It stands under the first set, and the second set above the reaction.
void check_place_of_items(const viewer_law::Assets& assets) {
    constexpr size_t second_set = 1, items = viewer_fitting_room::AbilityLines::items_line;
    Tracker with_items, with_second_set;
    set_name(with_items, items, 5);
    set_name(with_second_set, second_set, 5);
    const Canvas items_drawn = draw_unit(assets, with_items, true);
    const Canvas second_set_drawn = draw_unit(assets, with_second_set, true);
    CHECK(has_name(items_drawn, 175, 175) && !has_name(items_drawn, 254, 143));
    CHECK(has_name(second_set_drawn, 254, 143) && !has_name(second_set_drawn, 175, 175));
}

// The widest set takes 85 columns and the longest French reaction 97: here 17 and 20 letters. The paper ends at 374.
void check_long_names_with_items(const viewer_law::Assets& assets) {
    constexpr int paper_end_x = 374;
    Tracker tracker;
    set_name(tracker, 1, 17);
    set_name(tracker, 3, 20);
    set_name(tracker, 4, 20);
    const Canvas canvas = draw_unit(assets, tracker, true);
    for (int y = 0; y < height; ++y) {
        for (int x = paper_end_x; x < width; ++x) {
            CHECK(canvas[static_cast<size_t>(y * width + x)] == paper);
        }
    }
}

constexpr int built_colour = 12 * 16 + 3;

// Tile 1 is a built part, tile 2 the part that is missing. Of 13 rows the `count` lowest ones are built.
viewer_monument::Layouts add_monument(viewer_law::Assets& assets) {
    std::vector<uint8_t> tiles(viewer_shop::page_bg_tiles * 32), map(32 * 32 * 2);
    std::fill_n(tiles.begin() + 32, 32, static_cast<uint8_t>(0x33));
    std::fill_n(tiles.begin() + 64, 32, static_cast<uint8_t>(0xaa));
    const auto palettes = made_up_palettes(16);
    CHECK(assets.page_bg.set(tiles.data(), tiles.size(), map.data(), map.size(), palettes.data(), palettes.size()));
    viewer_monument::Layouts layouts;
    for (size_t i = 0; i < layouts.cell.size(); ++i) {
        const int count = static_cast<int>(i / viewer_monument::Layouts::cells);
        const int row = static_cast<int>(i % viewer_monument::Layouts::cells) / viewer_monument::cols;
        layouts.cell[i] = static_cast<uint16_t>((row >= viewer_monument::rows - count ? 1 : 2) | 12 << 12);
    }
    layouts.ok = true;
    return layouts;
}

// A two-letter plate can escape the word reader. Check the actual pixels with a different pattern in each language.
void check_translated_comparison_plate() {
    using dev_game_language::Language;
    namespace art = viewer_monument;
    viewer_law::Assets assets;
    add_font(assets);
    add_monument(assets);
    constexpr int plate_size = art::plate_w * art::plate_h;
    for (int index = 0; index < plate_size; ++index) {
        assets.french.mvp_plate.push_back(static_cast<uint8_t>(index + 1));
        assets.spanish.mvp_plate.push_back(static_cast<uint8_t>(plate_size - index));
    }
    Tracker tracker;
    std::snprintf(tracker.name, sizeof(tracker.name), "Ash");
    std::snprintf(tracker.job_name, sizeof(tracker.job_name), "Weaver");
    tracker.unit.level = 12;
    tracker.unit.exp = 34;
    tracker.unit.mvp = 3;
    const DrawData draw{&assets};
    const Canvas screen(256 * 192);
    const ListShown shown{tracker, true, -1, screen.data(), screen.data(), 0};
    for (const auto language : {Language::french, Language::spanish}) {
        assets.words.language = language;
        Canvas canvas(static_cast<size_t>(width * height), paper);
        draw_unit_beside_list(canvas, draw, shown);
        // The five-column font gives Niv. 12 and Exp. 34 seven cells each. Nv. 12 uses one cell less.
        constexpr int plate_top = 61;
        const int plate_left = language == Language::french ? 287 : 284;
        const auto& expected = language == Language::french ? assets.french.mvp_plate : assets.spanish.mvp_plate;
        for (int row = 0; row < art::plate_h; ++row) {
            for (int column = 0; column < art::plate_w; ++column) {
                const auto colour = assets.page_bg.rgb[expected[static_cast<size_t>(row * art::plate_w + column)]];
                const auto pixel = static_cast<size_t>((plate_top + row) * width + plate_left + column);
                CHECK(canvas[pixel] == art::shown(colour));
            }
        }
    }
}

void check_independent_plate(viewer_law::Assets& assets) {
    using namespace viewer_monument;
    const Layouts known = add_monument(assets);
    Canvas ready(static_cast<size_t>(width * height), paper), early = ready, beside = ready;
    const DrawData data{&assets};
    viewer_monument::draw(ready, assets, known, 3, data.language(), page_x, page_y);
    viewer_monument::draw(early, assets, {}, 3, data.language(), page_x, page_y);
    CHECK(early[page_y * width + page_x] == paper);
    CHECK(!draw_list_plate(beside, data, 20, 20 + plate_w + 7, 61));
    CHECK(std::all_of(beside.begin(), beside.end(), [](uint32_t c) { return c == paper; }));
    CHECK(draw_list_plate(beside, data, 20, 20 + plate_w + 8, 61));
    for (int row = 0; row < plate_h; ++row) {
        for (int col = 0; col < plate_w; ++col) {
            const auto i = static_cast<size_t>((plate_y + row) * width + plate_x + col);
            CHECK(ready[i] != paper && early[i] == ready[i]);
            CHECK(beside[static_cast<size_t>((61 + row) * width + 24 + col)] == ready[i]);
        }
    }
}

void check_monument(viewer_law::Assets& assets) {
    const viewer_monument::Layouts monument = add_monument(assets);
    const uint32_t built = viewer_monument::shown(assets.page_bg.rgb[built_colour]);
    const uint32_t missing = viewer_monument::shown(empty_place_colour);
    for (int count = 0; count <= 4; ++count) {
        Tracker tracker;
        tracker.unit.mvp = count;
        Canvas canvas(static_cast<size_t>(width * height), paper);
        draw_slots_panel(canvas, DrawData{&assets}, tracker, monument);
        for (int row = 0; row < viewer_monument::rows; ++row) {
            const int y = slots_monument_y + 8 * row + 4;
            const uint32_t pixel = canvas[static_cast<size_t>(y * width + slots_monument_x + 16)];
            CHECK(pixel == (row >= viewer_monument::rows - count ? built : missing));
        }
    }
}

// The widest names of items in English, Spanish and French take 94 columns, "Original Equipment" in French 86.
void check_room_for_names() {
    constexpr int widest_name = 94, outline = 1, clear_gap = 8;
    constexpr int original_x = 27, widest_original = 86;
    constexpr int plate_x = slots_monument_x + viewer_monument::plate_x - viewer_monument::page_x;
    constexpr int border = 2, first_drawn_column = 4; // of the monument
    constexpr int name_end_x = item_name_x + widest_name + outline;
    CHECK(name_end_x + clear_gap <= slots_monument_x + first_drawn_column);
    CHECK(name_end_x < slot_bar_end_x && slot_bar_end_x < plate_x);
    CHECK(chosen_item_end_x - 1 - chosen_item_x == 177); // the width the descriptions had without the monument
    CHECK(original_x + widest_original + outline + clear_gap <= slots_monument_x);
    CHECK(slots_monument_x + viewer_monument::w <= slots_panel.x + slots_panel.w - border);
    const int plate_end_y = slots_monument_y + viewer_monument::plate_y - viewer_monument::page_y +
                            viewer_monument::plate_h;
    CHECK(plate_end_y < slots_panel.y + slots_panel.h - border);
    CHECK(slots_panel.x + slots_panel.w + clear_gap <= chosen_item_x);
}

// The page with the longest name in each of the five slots: no letter in the bar's end or on the monument.
void check_page_with_widest_names(viewer_law::Assets& assets) {
    constexpr uint32_t letter = 0xcfe7df, blue = 0x3c6dd7;
    constexpr int letters_x = 160, widest_name = 94;
    const viewer_monument::Layouts monument = add_monument(assets);
    Canvas lower(256 * 192, blue), upper(256 * 192), without_names(static_cast<size_t>(width * height), paper);
    Tracker tracker;
    tracker.unit.mvp = 3;
    tracker.unit.equipment = {1, 2, 3, 4, 5};
    Layout hits;
    Canvas with_names = without_names;
    draw_slots_page(without_names, hits, DrawData{&assets}, tracker, lower.data(), upper.data(), "", monument);
    for (int row = 0; row < viewer_fitting_room::equipment_slots; ++row) {
        for (int x = letters_x; x < letters_x + widest_name; ++x) {
            lower[static_cast<size_t>((24 + 16 * row) * 256 + x)] = letter;
        }
    }
    draw_slots_page(with_names, hits, DrawData{&assets}, tracker, lower.data(), upper.data(), "", monument);
    std::array<int, viewer_fitting_room::equipment_slots> letters{};
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const size_t at = static_cast<size_t>(y * width + x);
            if (with_names[at] != without_names[at]) {
                CHECK(with_names[at] == letter && x >= item_name_x && x < slot_bar_end_x);
                ++letters[static_cast<size_t>((y - 68) / 16)];
            }
        }
    }
    for (const int count : letters) {
        CHECK(count == widest_name); // whole, nothing cut
    }
}

// The orange mark beside the chosen row is whole, also beside "Original Equipment", which the DS sets apart.
void check_mark_is_whole(const viewer_law::Assets& assets) {
    constexpr uint32_t blue = 0x3c6dd7, orange = 0xff8600;
    constexpr int size = 8, ds_x = 136, first_ds_y = 24, original_ds_y = 107;
    for (int slot = 0; slot <= viewer_fitting_room::equipment_slots; ++slot) {
        Canvas lower(256 * 192, blue), canvas(static_cast<size_t>(width * height), paper);
        const int ds_y = slot == viewer_fitting_room::equipment_slots ? original_ds_y : first_ds_y + 16 * slot;
        for (int row = 0; row < size; ++row) {
            std::fill_n(lower.begin() + (ds_y + row) * 256 + ds_x, size, orange);
        }
        Layout hits;
        draw_slots(canvas, hits, DrawData{&assets}, Tracker{}, lower.data(), slot);
        CHECK(std::count(canvas.begin(), canvas.end(), orange) == size * size);
        CHECK(canvas[static_cast<size_t>((74 + 16 * slot) * width + 19)] == orange);
        Canvas behind_help(canvas.size(), paper);
        ChosenSlotMark mark;
        mark.remember(lower.data(), slot);
        mark.draw(behind_help, slot);
        CHECK(std::count(behind_help.begin(), behind_help.end(), orange) == size * size);
    }
}

// HP and MP stand at the foot of the panel for every item, and follow the unit's values. No other place shows them.
void check_points(const viewer_law::Assets& assets) {
    const Canvas lower(256 * 192, 0x3c6dd7), upper(256 * 192);
    const auto drawn = [&](int hp, int max_hp, int mp, int max_mp, int item, int ability_count) {
        Tracker tracker;
        tracker.unit.hp = hp;
        tracker.unit.max_hp = max_hp;
        tracker.unit.mp = mp;
        tracker.unit.max_mp = max_mp;
        tracker.unit.equipment[0] = item;
        tracker.shown.ok = item != 0;
        tracker.shown.ability_count = ability_count;
        Canvas canvas(static_cast<size_t>(width * height), paper);
        draw_slots_panel(canvas, DrawData{&assets}, tracker, {});
        draw_beside_slots_panel(canvas, DrawData{&assets}, tracker, upper.data(), 0, "");
        return canvas;
    };
    const auto panel_is_equal = [](const Canvas& one, const Canvas& other) {
        for (int y = slots_panel.y; y < slots_panel.y + slots_panel.h; ++y) {
            const auto row = one.begin() + y * width + slots_panel.x;
            if (!std::equal(row, row + slots_panel.w, other.begin() + y * width + slots_panel.x)) {
                return false;
            }
        }
        return true;
    };
    const Canvas usual = drawn(90, 90, 0, 14, 1, 0);
    CHECK(panel_is_equal(usual, drawn(90, 90, 0, 14, 1, 3)));
    CHECK(panel_is_equal(usual, drawn(90, 90, 0, 14, 0, 0))); // an empty slot, or "Original Equipment"
    const Canvas empty = drawn(1, 1, 1, 1, 0, 0), full = drawn(999, 999, 999, 999, 0, 0);
    int first_y = height, last_y = 0, last_x = 0;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const size_t at = static_cast<size_t>(y * width + x);
            if (empty[at] != full[at]) {
                first_y = std::min(first_y, y);
                last_y = std::max(last_y, y);
                last_x = std::max(last_x, x);
            }
        }
    }
    constexpr int plate_x = slots_monument_x + viewer_monument::plate_x - viewer_monument::page_x;
    CHECK(last_x > magic_points_x && last_x < plate_x);
    CHECK(first_y >= points_y && last_y < slots_panel.y + slots_panel.h - 2);
}

// The words that the page writes: the value now, then the greatest one.
void check_words_of_points(const viewer_law::Assets& assets) {
    const DrawData draw{&assets};
    Tracker tracker;
    tracker.unit.hp = 7;
    tracker.unit.max_hp = 90;
    tracker.unit.mp = 0;
    tracker.unit.max_mp = 114;
    CHECK(hit_points(draw, tracker) == "HP 7/90" && magic_points(draw, tracker) == "MP 0/114");
    tracker.unit.hp = tracker.unit.max_hp = 999;
    const int gap = magic_points_x - hit_points_x - viewer_shop_cards::advance(draw, hit_points(draw, tracker));
    CHECK(gap >= 8);
}

} // namespace

int main() {
    viewer_law::Assets assets;
    add_font(assets);
    add_page_art(assets);
    check_ability_lines(assets);
    check_place_of_items(assets);
    check_long_names_with_items(assets);
    check_monument(assets);
    check_translated_comparison_plate();
    check_independent_plate(assets);
    check_room_for_names();
    check_page_with_widest_names(assets);
    check_mark_is_whole(assets);
    check_points(assets);
    check_words_of_points(assets);
    std::puts("dev_fitting_gaps: PASS");
}
