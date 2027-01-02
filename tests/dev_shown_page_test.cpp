// Which page is on the screen (dev_shown_page.hpp), asked with a window that has nothing but the answers of its pages.
// The real windows have the same names for them; every picture here is authored.
#include "dev_shown_page.hpp"

#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace viewer_shown_page;
using viewer_last_step::Kind;
using viewer_last_step::Page;

namespace {

#define CHECK(condition)                                                              \
    do {                                                                              \
        if (!(condition)) {                                                           \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);      \
            std::exit(1);                                                             \
        }                                                                             \
    } while (0)

using Canvas = std::vector<uint32_t>;

Canvas full_canvas() {
    return Canvas(static_cast<size_t>(viewer_clan::width) * viewer_clan::height, 0x336699);
}

// Everything that any page is asked for.
struct FakePage {
    bool visible = false;
    bool native_pair = false; // it wants both DS screens
    bool native_page = false;
    bool holding_parent = false;
    bool hold_previous_parent = false;
    bool entering = false;
    bool leaving = false;
    bool between = false;
    bool page = false;
    bool is_room_only = false;
    bool bare = false;
    int above = 0;
    bool list_moving = false;
    Canvas canvas = full_canvas();
    viewer_clan::Layout hits;

    const Canvas& picture() const { return canvas; }
    bool needs_bare_scene() const { return false; }
};

struct FakeFitting : FakePage {
    viewer_fitting_cards::Page page = viewer_fitting_cards::Page::none;
};

struct FakeMessages {
    const Canvas* shown = nullptr;
    bool is_unreadable = false;
    viewer_clan::Layout places;

    const Canvas* picture() const { return shown; }
    const viewer_clan::Layout& hits() const { return places; }
    bool has_unreadable_message() const { return is_unreadable; }
};

// Unit Info in a battle (dev_battle_unit_view.hpp).
struct FakeBattleUnit {
    bool is_open = false;
    bool is_shown = false;
    bool native_pair = false;

    bool is_visible() const { return is_shown; }
    void forget() { *this = {}; }
};

struct FakeWindow {
    FakeBattleUnit battle_unit;
    viewer_layout::Options layout{};
    unsigned wide_w = 384;
    int frame_presented = 0;
    const uint8_t* guest_ram = nullptr;
    viewer_hud::Tracker hud;
    struct { bool on = false; } restart;
    struct { bool is_on = false; bool is_holding() const { return is_on; } } page_guard;
    struct { bool shown = false; } title_crest;

    bool is_picture_up = true;
    bool card_drop_now = false;
    bool has_doubt = false;
    bool has_last_picture() const { return is_picture_up; }

    viewer_system_transition::Page system_page = viewer_system_transition::Page::none;
    Canvas system_canvas = full_canvas();
    viewer_clan::Layout system_hits;
    BiddingPage bidding_page = BiddingPage::native;
    bool bidding_has_picture = false;
    bool bidding_current = false;
    Canvas bidding_fade = full_canvas();
    bool trials_visible = false;
    struct { struct { bool is_on = false; bool is_moving() const { return is_on; } } movement; } trials_movement;

    FakePage bazaar_cards, dispatch, bidding_card, jobs_cards, ability_cards, party_equipment, clan_transition;
    FakePage shop_cards, item_cards, selected_unit, trials_card, house_card, plain_roster, pub_cards, new_item;
    FakeFitting fitting_cards;

    bool fitting_room_owner = false;
    struct {
        bool active = false;
        bool player_left = false;
        struct { uint32_t list = 0; } visit;
        bool reserve_layout() const { return active; }
    } shop;
    struct { bool active = false; } fitting;
    Canvas held_card;
    viewer_card_owner::Family held_family = viewer_card_owner::Family::none;
    viewer_unit_info::Presenter unit_view;
    FakeMessages messages;

    FakeWindow() { layout.mode = viewer_layout::Mode::single; }
};

void test_no_page_shows_the_scene() {
    const FakeWindow window;
    CHECK(!menu_view(&window).canvas);
    CHECK(shown_view(&window) == (viewer_last_step::View{Kind::scene, Page::none, false}));
    CHECK(!classic_view(&window) && !still_picture(&window));
}

// Each page alone gives its own card; with all of them up, the first in this list covers the others.
void test_pages_cover_each_other_in_a_fixed_order() {
    using Member = FakePage FakeWindow::*;
    const Member order[] = {&FakeWindow::bazaar_cards,    &FakeWindow::dispatch,   &FakeWindow::jobs_cards,
                            &FakeWindow::ability_cards,   &FakeWindow::party_equipment,
                            &FakeWindow::clan_transition, &FakeWindow::shop_cards, &FakeWindow::item_cards,
                            &FakeWindow::selected_unit,   &FakeWindow::house_card, &FakeWindow::plain_roster};
    FakeWindow all;
    for (const Member page : order) {
        FakeWindow window;
        (window.*page).visible = true;
        const MenuView card = menu_view(&window);
        CHECK(card.canvas == &(window.*page).canvas && card.hits == &(window.*page).hits);
        (all.*page).visible = true;
    }
    for (const Member page : order) {
        CHECK(menu_view(&all).canvas == &(all.*page).canvas);
        (all.*page).visible = false;
    }
    CHECK(!menu_view(&all).canvas);
}

void test_no_card_beside_the_two_ds_screens() {
    FakeWindow window;
    window.jobs_cards.visible = true;
    window.layout.info = true; // the player's own switch
    CHECK(!menu_view(&window).canvas);
    CHECK(shown_view(&window) == (viewer_last_step::View{Kind::both, Page::none, true}));
}

void test_a_page_can_ask_for_both_ds_screens() {
    FakeWindow window;
    window.item_cards.native_pair = true;
    CHECK(shown_view(&window) == (viewer_last_step::View{Kind::both, Page::items, false}));
    window.page_guard.is_on = true; // it is unsure for a moment: the last picture stays
    CHECK(classic_view(&window) && !shows_both_screens(&window) && still_picture(&window));
}

// Clan Trials gliding to its place or away is a page, not the bare scene, whatever comes next under it.
void test_a_gliding_trials_page_is_a_page() {
    FakeWindow window;
    window.trials_movement.movement.is_on = true;
    CHECK(shown_view(&window) == (viewer_last_step::View{Kind::card, Page::trials, false}));
    window.pub_cards.visible = true;
    CHECK(shown_view(&window) == (viewer_last_step::View{Kind::card, Page::trials, false}));
}

void test_card_without_a_picture_is_not_shown() {
    FakeWindow window;
    window.jobs_cards.visible = true;
    window.jobs_cards.canvas.clear();
    CHECK(open_menu_view(&window).canvas && !menu_view(&window).canvas);
}

void test_last_picture_stays_while_a_menu_opens() {
    FakeWindow window;
    window.fitting_cards.visible = true;
    window.fitting_cards.page = viewer_fitting_cards::Page::opening;
    CHECK(still_picture(&window));
    CHECK(!menu_view(&window).canvas && menu_view(&window).hits->pieces.empty());

    window.is_picture_up = false; // nothing can stay, so the opening card is drawn
    CHECK(!still_picture(&window));
    CHECK(menu_view(&window).canvas == &window.fitting_cards.canvas);
}

void test_nothing_stays_after_a_soft_reset() {
    FakeWindow window;
    window.page_guard.is_on = true;
    window.selected_unit.holding_parent = true;
    window.restart.on = true;
    CHECK(!still_picture(&window));
    CHECK(shown_view(&window).kind == Kind::white);
}

// The kept picture of a shop takes no clicks. The test switch makes the ready card drop out.
void test_shop_keeps_its_picture_when_the_card_drops_out() {
    FakeWindow window;
    window.shop.active = true;
    window.shop.visit.list = 1;
    window.shop_cards.visible = true;
    window.held_card = full_canvas();
    window.held_family = viewer_card_owner::Family::shop;
    CHECK(menu_view(&window).canvas == &window.shop_cards.canvas);
    window.card_drop_now = true;
    CHECK(menu_view(&window).canvas == &window.held_card && menu_view(&window).hits->pieces.empty());
}

void test_message_lies_over_the_card() {
    FakeWindow window;
    window.jobs_cards.visible = true;
    const Canvas with_message = full_canvas();
    window.messages.shown = &with_message;
    CHECK(menu_view(&window).canvas == &with_message && menu_view(&window).hits == &window.messages.places);
    CHECK(page_view(&window).canvas == &window.jobs_cards.canvas);
}

// The game's memory in a battle, with or without its Item List.
class BattleMemory {
public:
    BattleMemory() { write_word(battle_word, turn_in_battle); }

    const uint8_t* data() const { return bytes_.data(); }

    void write_word(uint32_t address, uint32_t value) {
        for (int byte = 0; byte < 4; ++byte) {
            bytes_[address - viewer_shop::ram_base + byte] = static_cast<uint8_t>(value >> (8 * byte));
        }
    }

    void open_item_list() {
        constexpr uint32_t list_kind = 0x02139d68, at_rest = 7;
        write_word(viewer_unit_pages::item_use, 2);
        write_word(viewer_parts::list, list_object);
        write_word(viewer_parts::list_count, 1);
        write_word(list_object, list_kind);
        write_word(list_object + 0x78, at_rest);
    }

    void end_battle() { write_word(battle_word, 0); }

    static constexpr uint32_t list_object = 0x02030000;

private:
    static constexpr uint32_t battle_word = 0x0212ee24, turn_in_battle = 0x01000002;
    std::vector<uint8_t> bytes_ = std::vector<uint8_t>(viewer_shop::ram_size);
};

// The Item List comes and goes over the live field. Its page is then a layer, and the field is drawn without the game's
// own list and signs. At rest it is a card for the whole window, as in the Unit Menu.
void test_item_list_slides_over_a_battle() {
    BattleMemory memory;
    memory.open_item_list();
    FakeWindow window;
    window.guest_ram = memory.data();
    window.item_cards.visible = true;
    CHECK(menu_view(&window).canvas == &window.item_cards.canvas && !item_list_sliding(&window));
    CHECK(!wants_bare_scene(&window)); // each of those pictures costs a second drawing of the field
    window.item_cards.list_moving = true;
    CHECK(wants_bare_scene(&window) && menu_view(&window).canvas == &window.item_cards.canvas);

    constexpr int rows_gone = 97;
    CHECK(window.unit_view.slide_over_field(window.item_cards.canvas, 0, rows_gone, true));
    CHECK(item_list_sliding(&window) && !menu_view(&window).canvas);
    CHECK(shown_view(&window) == (viewer_last_step::View{Kind::card, Page::items, false}));
    CHECK(!moves_edge_pieces(&window)); // the game's list is still open

    window.layout.info = true; // the two DS screens
    CHECK(!item_list_sliding(&window) && !wants_bare_scene(&window));
    window.layout.info = false;
    memory.end_battle(); // the Unit Menu's list, over the roster
    CHECK(!wants_bare_scene(&window));
}

// The runtime moves the game's pieces from the DS screen's edges to those of the 16:9 picture. In a battle that is right
// behind Unit Info, which lies over the field, and wrong behind the Item List, which covers the field and reads them.
void test_edge_pieces_in_a_battle() {
    BattleMemory memory;
    FakeWindow window;
    window.guest_ram = memory.data();
    window.hud.battle_open = true;
    CHECK(moves_edge_pieces(&window)); // the field with its commands

    window.selected_unit.visible = true; // Unit Info
    CHECK(moves_edge_pieces(&window));
    window.selected_unit.visible = false;

    window.battle_unit.is_open = true; // Unit Info over the field: its pages are read from the DS places
    CHECK(!moves_edge_pieces(&window));
    window.battle_unit.forget();
    CHECK(moves_edge_pieces(&window));

    memory.open_item_list();
    CHECK(!moves_edge_pieces(&window)); // our page is not up yet, but it looks for the list at its DS place
    window.item_cards.visible = true;
    CHECK(!moves_edge_pieces(&window));

    // Item Info: the list has gone from the screen, but it is still open.
    constexpr uint32_t left_behind = 3;
    memory.write_word(BattleMemory::list_object + 0x78, left_behind);
    CHECK(!moves_edge_pieces(&window));

    // After B our page stays until the battle can be seen again. Its pieces must be in their places by then.
    memory.write_word(viewer_parts::list, 0);
    CHECK(moves_edge_pieces(&window));
}

// The pages of a battle's Unit Info leave the live field in view. Standard shows the two DS screens instead.
void test_battle_unit_info_lies_over_the_field() {
    FakeWindow window;
    CHECK(!battle_unit_view(&window));
    window.battle_unit.is_shown = true;
    CHECK(battle_unit_view(&window));
    window.layout.info = true;
    CHECK(!battle_unit_view(&window));
}

} // namespace

int main() {
    test_battle_unit_info_lies_over_the_field();
    test_edge_pieces_in_a_battle();
    test_item_list_slides_over_a_battle();
    test_no_page_shows_the_scene();
    test_pages_cover_each_other_in_a_fixed_order();
    test_no_card_beside_the_two_ds_screens();
    test_a_page_can_ask_for_both_ds_screens();
    test_a_gliding_trials_page_is_a_page();
    test_card_without_a_picture_is_not_shown();
    test_last_picture_stays_while_a_menu_opens();
    test_nothing_stays_after_a_soft_reset();
    test_shop_keeps_its_picture_when_the_card_drops_out();
    test_message_lies_over_the_card();
    std::printf("dev shown page: all checks passed\n");
    return 0;
}
