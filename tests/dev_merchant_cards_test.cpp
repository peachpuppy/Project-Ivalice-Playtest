// Which card of the shop and of a unit's pages stays when several want the screen (dev_merchant_cards.hpp), asked with
// a small window made for this test. The battle panel also uses the real renderer with authored values.
#include "dev_merchant_cards.hpp"

#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace viewer_merchant_cards;

namespace {

#define CHECK(condition)                                                              \
    do {                                                                              \
        if (!(condition)) {                                                           \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);      \
            std::exit(1);                                                             \
        }                                                                             \
    } while (0)

struct FakeCard {
    bool wants_screen = false;
    bool visible = false;
    bool leaving = false;
    bool holding_parent = false;
    bool native_page = false;
    bool native_pair = false;
    bool hold_previous_parent = false;
    bool question_held = false;
    int seen = 0;
    int seen_question = 0;

    // This test checks who owns the screen. Only a real slots card can hold an Optimize question.
    optimize_resume::Identity slot_owner{};
    bool save_inventory(std::vector<uint32_t>&, const uint8_t*) const { return false; }
    bool restore_inventory(const std::vector<uint32_t>&, const uint8_t*, bool) { return false; }
    bool can_save_optimize(const uint8_t*) const { return false; }
    std::vector<uint32_t> save_optimize(const uint8_t*) const { return {}; }
    bool restore_optimize(std::vector<uint32_t>&, const uint8_t*) { return false; }

    template <class... Anything> bool is_in_room(const Anything&...) const { return false; }
    void reset() { visible = false; }
    template <class... Anything> void update(const Anything&...) { visible = wants_screen; }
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
    uint64_t frames = 0;
    unsigned wide_w = 384;
    const uint8_t* guest_ram = nullptr;
    viewer_law::Assets law_assets;
    int icon_memory = 0;
    int shop = 0;
    bool fitting_room_owner = false;
    int frame_presented = 0;
    int logged_equipment = -1;
    struct {
        bool tracking = false;
        bool active = false;
        bool unit_menu = false;
        struct { bool ok = false; } unit;
        viewer_fitting_room::Step step{};
    } fitting;
    FakeCard fitting_cards, jobs_cards, ability_cards, party_equipment, selected_unit, shop_cards, item_cards;

    int unit_card_reports = 0;
    bool reported_other_card = false;
    void log_unit_card(bool has_other_card, uint64_t) {
        ++unit_card_reports;
        reported_other_card = has_other_card;
    }
};

using Card = FakeCard FakeWindow::*;
const Card all_cards[] = {&FakeWindow::jobs_cards,    &FakeWindow::ability_cards, &FakeWindow::party_equipment,
                          &FakeWindow::shop_cards,    &FakeWindow::item_cards,    &FakeWindow::selected_unit};

void next_picture(FakeWindow& window) {
    ++window.frames;
    update_merchant_cards(&window, nullptr, nullptr, nullptr, window.frames);
}

bool is_only_visible(const FakeWindow& window, Card card) {
    for (const Card other : all_cards) {
        if ((window.*other).visible != (other == card)) {
            return false;
        }
    }
    return true;
}

void test_first_open_page_closes_the_later_ones() {
    const Card pages[] = {&FakeWindow::jobs_cards, &FakeWindow::party_equipment, &FakeWindow::shop_cards,
                          &FakeWindow::selected_unit};
    FakeWindow window;
    for (const Card page : pages) {
        (window.*page).wants_screen = true;
    }
    for (const Card page : pages) {
        next_picture(window);
        CHECK(is_only_visible(window, page));
        (window.*page).wants_screen = false;
    }
}

void test_only_the_item_list_in_a_battle() {
    std::vector<uint8_t> ram(0x400000);
    uint8_t& scene_kind = ram[(viewer_hud::battle_phase_addr & 0x3fffff) + 3]; // the word's top byte
    for (const Card card : all_cards) {
        FakeWindow window;
        window.guest_ram = ram.data();
        (window.*card).wants_screen = true; // in a battle too: its Unit Info looks like the page of a menu
        scene_kind = 0;
        next_picture(window);
        CHECK((window.*card).visible);
        scene_kind = 1;
        next_picture(window);
        CHECK((window.*card).visible == (card == &FakeWindow::item_cards));
    }

    FakeWindow window; // opened in the battle, and closed there
    window.guest_ram = ram.data();
    window.item_cards.wants_screen = true;
    next_picture(window);
    CHECK(is_only_visible(window, &FakeWindow::item_cards));
    window.item_cards.wants_screen = false;
    next_picture(window);
    CHECK(is_only_visible(window, nullptr));
}

void test_set_abilities_also_closes_the_others_without_its_card() {
    FakeWindow window;
    window.selected_unit.visible = window.shop_cards.visible = window.item_cards.visible = true;
    window.selected_unit.wants_screen = true;
    window.ability_cards.native_page = true; // both DS screens are shown for this page
    next_picture(window);
    CHECK(is_only_visible(window, nullptr) && window.unit_card_reports == 0);
}

void test_equipment_card_stays_until_the_unit_menu_can_draw() {
    FakeWindow window;
    window.party_equipment.wants_screen = window.party_equipment.leaving = true;
    next_picture(window);
    CHECK(is_only_visible(window, &FakeWindow::party_equipment));
    window.selected_unit.wants_screen = true;
    next_picture(window);
    CHECK(is_only_visible(window, &FakeWindow::selected_unit));
}

void test_unit_menu_waits_for_the_item_list() {
    FakeWindow window;
    window.selected_unit.wants_screen = true;
    window.item_cards.hold_previous_parent = true;
    next_picture(window);
    CHECK(is_only_visible(window, nullptr) && window.reported_other_card);
    window.item_cards.hold_previous_parent = false;
    next_picture(window);
    CHECK(is_only_visible(window, &FakeWindow::selected_unit) && !window.reported_other_card);
}

void test_no_shop_card_on_the_page_of_a_unit() {
    FakeWindow window;
    window.shop_cards.wants_screen = true;
    window.fitting.tracking = true;
    next_picture(window);
    CHECK(is_only_visible(window, nullptr));
}


} // namespace

int main() {
    test_first_open_page_closes_the_later_ones();
    test_set_abilities_also_closes_the_others_without_its_card();
    test_only_the_item_list_in_a_battle();
    test_equipment_card_stays_until_the_unit_menu_can_draw();
    test_unit_menu_waits_for_the_item_list();
    test_no_shop_card_on_the_page_of_a_unit();
    std::printf("dev merchant cards: all checks passed\n");
    return 0;
}
