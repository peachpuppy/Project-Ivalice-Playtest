// Which card of the shop and of a unit's pages stays when several want the screen (dev_merchant_cards.hpp), asked with
// a small window made for this test. The battle panel also uses the real renderer with authored values.
#include "dev_merchant_cards.hpp"
#include "dev_window_battle_panel.hpp"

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

    void reset() { visible = false; }
    template <class... Anything> void update(const Anything&...) { visible = wants_screen; }
};

struct FakeWindow {
    uint64_t frames = 0;
    unsigned wide_w = 384;
    const uint8_t* guest_ram = nullptr;
    std::vector<uint32_t> system_paper;
    int law_assets = 0;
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

struct BattleWindow {
    viewer_layout::Options layout;
    bool shop_panel = true;
    viewer_shop::Tracker shop;
    viewer_fitting_room::Tracker fitting;
    viewer_law::Assets law_assets;
    viewer_shop::IconMemory icon_memory;
    viewer_fitting_room::BattlePageSlide bpage;
    std::vector<uint32_t> bpage_px;
    viewer_layout::Rect bpage_rect;
    int bpage_w = 0, bpage_h = 0;
};

// A fading page follows the cover without repainting. After the page closes the panel still slides out.
void test_battle_panel_keeps_its_last_picture() {
    using viewer_card_owner::Show;
    BattleWindow window;
    window.layout.mode = viewer_layout::Mode::single;
    window.fitting.active = true;
    viewer_hud::Plan hud;
    hud.wide = {0, 0, 1280, 720};
    hud.cover = {0, 320, 800, 400};
    const auto update = [&](Show show) {
        viewer_battle_panel::update(&window, show, hud, hud.wide.w, hud.wide.h);
        return viewer_battle_panel::is_visible(&window, hud);
    };
    window.bpage = {2, true};
    CHECK(!update(Show::native));
    CHECK(update(Show::battle));
    CHECK(window.bpage_rect == hud.cover);
    CHECK(window.bpage_w > 0 && window.bpage_h == viewer_fitting_room::wide_page_h);
    CHECK(window.bpage_px.size() == static_cast<size_t>(window.bpage_w) * static_cast<size_t>(window.bpage_h));

    window.bpage.redraw = false;
    window.bpage_px.front() ^= 1u; // A redraw would erase this mark.
    const auto saved = window.bpage_px;
    hud.cover.x = 16;
    CHECK(update(Show::battle));
    CHECK(window.bpage_rect == hud.cover && window.bpage_px == saved);

    const auto place = hud.cover;
    hud.cover = {};
    window.fitting.active = false;
    window.bpage.slide = 1;
    CHECK(update(Show::normal));
    CHECK(window.bpage_rect == place && window.bpage_px == saved);
    hud.wide.w = 0;
    CHECK(!update(Show::normal));
    hud.wide.w = 1280;
    window.bpage.slide = 0;
    CHECK(!update(Show::normal));
}

} // namespace

int main() {
    test_first_open_page_closes_the_later_ones();
    test_set_abilities_also_closes_the_others_without_its_card();
    test_equipment_card_stays_until_the_unit_menu_can_draw();
    test_unit_menu_waits_for_the_item_list();
    test_no_shop_card_on_the_page_of_a_unit();
    test_battle_panel_keeps_its_last_picture();
    std::printf("dev merchant cards: all checks passed\n");
    return 0;
}
