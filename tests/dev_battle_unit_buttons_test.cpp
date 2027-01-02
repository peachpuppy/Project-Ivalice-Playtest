// Unit Info in a battle: its buttons stand whole in every language (dev_battle_unit_cards.hpp), and a loaded page waits
// only for what it shows (dev_battle_unit_view.hpp). A long name of an ability is read whole.
#include "dev_battle_unit_view.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

#define CHECK(x)                                                    \
    do {                                                            \
        if (!(x)) {                                                 \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); \
            std::exit(1);                                           \
        }                                                           \
    } while (0)

namespace {

using dev_game_language::Language;
using viewer_battle_unit::Buttons;
using viewer_layout::Rect;

bool are_apart(const Rect& a, const Rect& b) {
    return a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y;
}

// `help_width`: about that of Help, Informations and Ayuda with the sign of the key.
void help_and_back_stand_apart(Language language, int help_width) {
    const Buttons buttons = viewer_battle_unit::status_buttons(language, help_width);
    CHECK(buttons.help.w == help_width && buttons.back.w > 0);
    CHECK(are_apart(buttons.help, buttons.back));
    const Rect help = buttons.help;
    CHECK(viewer_battle_unit::key_at(help.x, help.y, buttons) == DEV_BUTTON_Y);
    CHECK(viewer_battle_unit::key_at(help.x + help.w - 1, help.y + help.h - 1, buttons) == DEV_BUTTON_Y);
    CHECK(viewer_battle_unit::key_at(buttons.back.x, buttons.back.y, buttons) == DEV_BUTTON_B);
}

// View Equipment: level, experience, HP and MP keep their place while Help is open. Nothing lies over them.
void the_meters_stand_free(int help_width, int back_width) {
    const Rect meters = viewer_battle_unit::battle_meters;
    const Buttons buttons = viewer_battle_unit::buttons_beside_meters(help_width, back_width);
    CHECK(are_apart(meters, buttons.help) && are_apart(meters, buttons.back));
    CHECK(are_apart(buttons.help, buttons.back));
    const Rect words = viewer_battle_unit::help_place(200, viewer_battle_unit::help_end(buttons));
    CHECK(are_apart(meters, words));
    for (const Rect& place : {meters, buttons.help, buttons.back}) {
        CHECK(place.x >= 0 && place.x + place.w <= 384 && place.y + place.h <= 216);
    }
}

// After a load the tracker follows the unit, but cannot know its Evasion yet.
void a_loaded_page_waits_only_for_what_it_shows() {
    using viewer_battle_unit::has_values_for;
    using viewer_battle_unit::Page;
    viewer_fitting_room::Tracker unit;
    CHECK(!has_values_for(Page::equipment, unit, true) && !has_values_for(Page::abilities, unit, true));
    unit.tracking = true;
    CHECK(has_values_for(Page::equipment, unit, true) && has_values_for(Page::abilities, unit, true));
    CHECK(!has_values_for(Page::menu, unit, true) && !has_values_for(Page::status, unit, true));
    CHECK(!has_values_for(Page::abilities, unit, false)); // L and R: not with the values of the unit before
    unit.active = true;
    for (const Page page : {Page::menu, Page::equipment, Page::abilities, Page::status}) {
        CHECK(has_values_for(page, unit, false));
    }
}

// The panel of the unit's abilities with its left edge in this column.
std::vector<uint32_t> panel_at(int edge) {
    constexpr int columns = 256;
    std::vector<uint32_t> screen(columns * 192, 0x304050);
    for (int y = 80; y < 180; ++y) {
        uint32_t* row = screen.data() + y * columns;
        std::fill(row + edge, row + columns, 0x1c969e);
        row[edge - 1] = 0x0c1424;
        row[edge] = 0x1ce7e7;
    }
    return screen;
}

void a_long_name_is_read_from_its_first_letter() {
    CHECK(viewer_battle_unit::set_list(panel_at(132).data()).slots_x() == 134);
    CHECK(viewer_battle_unit::set_list(panel_at(121).data()).slots_x() == 123);
    CHECK(viewer_battle_unit::set_list(panel_at(170).data()).slots_x() == 134); // still on its way in
}

// The game's memory can give any length while a list is being changed. A unit has five sets at most.
void a_list_that_is_too_long_is_not_drawn() {
    namespace sets = viewer_ability_cards;
    const auto screen = panel_at(132);
    const auto list = viewer_battle_unit::set_list(screen.data());
    constexpr int wide_enough = 200;
    const auto whole = sets::place_set_rows(screen.data(), list, 5, wide_enough);
    CHECK(whole.fits && whole.count == 5);
    for (const int length : {-1, 6, 0xffff}) {
        const auto rows = sets::place_set_rows(screen.data(), list, length, wide_enough);
        CHECK(!rows.fits && rows.count == 0);
    }
}

// A state can be saved while Help opens. Its first picture knows only where the list is.
void a_list_at_its_place_has_arrived() {
    using viewer_battle_unit::Page;
    const auto stands = [](int edge, Page page, bool takes_buttons) {
        viewer_battle_unit::State state;
        state.page = page;
        state.interactive = takes_buttons;
        return viewer_battle_unit::is_list_at_rest(edge, state);
    };
    CHECK(stands(132, Page::equipment, false) && stands(125, Page::status, false));
    CHECK(stands(121, Page::abilities, false)); // with a long name
    CHECK(!stands(142, Page::equipment, false) && !stands(132, Page::status, false));
    CHECK(stands(175, Page::equipment, true)); // saved by v0.4.9
    CHECK(!stands(0, Page::abilities, true)); // there is none
}

// Unit Info is open, but its values or its menu cannot be read: both DS screens come up, and go when it closes.
void what_cannot_be_read_brings_both_screens() {
    viewer_fitting_room::Tracker unit;
    const viewer_law::Assets assets;
    const viewer_shop::IconMemory icons;
    const viewer_battle_unit::Source source{unit, assets, icons};
    viewer_battle_unit::State without_values, without_menu;
    without_values.page = viewer_battle_unit::Page::menu;
    without_menu.is_unreadable = true;
    for (const auto& state : {without_values, without_menu}) {
        viewer_battle_unit::View view;
        view.step(state, source);
        CHECK(!view.native_pair); // the game may still be on its way
        for (int picture = 0; picture < 70; ++picture) {
            view.step(state, source);
        }
        CHECK(view.native_pair && !view.is_visible());
        view.step({}, source);
        CHECK(!view.native_pair);
    }
}

} // namespace

int main() {
    what_cannot_be_read_brings_both_screens();
    a_list_at_its_place_has_arrived();
    a_long_name_is_read_from_its_first_letter();
    a_list_that_is_too_long_is_not_drawn();
    a_loaded_page_waits_only_for_what_it_shows();
    the_meters_stand_free(40, 41);
    the_meters_stand_free(78, 48); // Informations, Retour
    the_meters_stand_free(50, 45);
    help_and_back_stand_apart(Language::english, 40);
    help_and_back_stand_apart(Language::french, 78);
    help_and_back_stand_apart(Language::spanish, 50);
    std::puts("dev_battle_unit_buttons: PASS");
}
