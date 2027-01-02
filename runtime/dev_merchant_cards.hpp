#pragma once
// Brings the cards of the shop, the Fitting Room, the Item List and the pages of a unit up to date. Both windows
// (Windows and Linux) call update_merchant_cards() once for each picture of the game, and update_card_hold() after all
// other cards. The order in update_merchant_cards() is the rule: the first page that is open closes the ones after it.
// In a battle only the Item List can be up.
//
// The functions are templates because each window has its own `struct DevWindow`. Where the windows differ, they answer
// through a member of the same name:
//   log_unit_card()  Windows logs each change of the Unit Menu's card
#include <cstdint>
#include <cstdio>

#include "dev_fitting_cards.hpp"
#include "dev_party_equipment_view.hpp"
#include "dev_optimize_resume.hpp"
#include "dev_shown_page.hpp"
#include "dev_window_card_owner.hpp"
#include "dev_window_fitting.hpp"

namespace viewer_merchant_cards {

using namespace viewer_shown_page;

template <class Window>
void close_shop_and_item_list(Window* window) {
    window->shop_cards.reset();
    window->item_cards.reset();
}

template <class Window>
void close_all_but_item_list(Window* window) {
    window->shop_cards.reset();
    window->fitting_cards.reset();
    window->jobs_cards.reset();
    window->party_equipment.reset();
    window->selected_unit.reset();
    window->ability_cards.reset();
}

// Of these menus the game can open only the Item List in a battle (X). But a battle has its own Unit Info, and the Set
// Abilities card took View Abilities there for its page: it waited for rows that never came, and meanwhile the window
// left the game's list out of the picture. A battle has pages of its own (dev_battle_unit_view.hpp).
inline bool is_in_battle(const uint8_t* ram) {
    return ram && viewer_hud::battle_phase(viewer_shop::Ram{ram}.u32(viewer_hud::battle_phase_addr)).known;
}

// One line for each change of what was read of Change Equipment and what its card made of it.
template <class Window>
void log_equipment(Window* window, uint64_t frame) {
    const auto& card = window->party_equipment;
    const int page = static_cast<int>(card.seen);
    const int question = static_cast<int>(card.seen_question);
    const int state = page * 16 + question * 4 + (card.visible ? 2 : 0) + (card.native_pair ? 1 : 0);
    if (state == window->logged_equipment) {
        return;
    }
    window->logged_equipment = state;
    std::fprintf(stderr, "DEV_WINDOW_EQUIPMENT page=%d question=%d visible=%d native=%d held=%d frame=%llu\n", page,
                 question, card.visible ? 1 : 0, card.native_pair ? 1 : 0, card.question_held ? 1 : 0,
                 static_cast<unsigned long long>(frame));
}

template <class Window>
void update_item_list(Window* window, const uint32_t* upper, const uint32_t* lower, uint64_t frame) {
    const uint32_t* paper = window->law_assets.menu_wood.data();
    const auto& fitting = window->fitting;
    const bool is_choosing_unit = fitting.active && fitting.unit_menu && fitting.unit.ok &&
                                  fitting.step == viewer_fitting_room::Step::choose_unit;
    window->item_cards.update(upper, lower, window->shop, &window->law_assets, paper, is_choosing_unit,
                              window->guest_ram, frame);
}

// No other page of a unit is up: the Shop, the Item List, or else the Unit Menu.
template <class Window>
void update_shop_or_unit_menu(Window* window, const uint32_t* upper, const uint32_t* lower, const uint32_t* wide,
                              uint64_t frame) {
    const int wide_width = static_cast<int>(window->wide_w);
    if (window->fitting.tracking) {
        window->shop_cards.reset();
    } else {
        window->shop_cards.update(upper, lower, wide, wide_width, window->shop, window->law_assets,
                                  window->guest_ram, shows_bare_scene(window), frame);
    }
    update_item_list(window, upper, lower, frame);
    const auto& items = window->item_cards;
    const bool has_other_card =
        window->shop_cards.visible || items.visible || items.native_pair || items.hold_previous_parent;
    if (has_other_card) {
        window->selected_unit.reset();
    } else {
        window->selected_unit.update(upper, lower, wide, wide_width, window->fitting, window->law_assets,
                                     window->icon_memory, window->guest_ram);
    }
    window->log_unit_card(has_other_card, frame);
}

// Called after the trackers of the shop and of the unit (window->shop, window->fitting) have seen this picture. `wide`:
// the 16:9 picture, or null.
template <class Window>
void update_merchant_cards(Window* window, const uint32_t* upper, const uint32_t* lower, const uint32_t* wide,
                           uint64_t frame) {
    const int wide_width = static_cast<int>(window->wide_w);
    const uint32_t* paper = window->law_assets.menu_wood.data();
    const auto update_unit_card = [&](auto& card) {
        card.update(upper, lower, wide, wide_width, window->fitting, window->law_assets, window->icon_memory,
                    window->guest_ram);
    };
    const bool is_battle = is_in_battle(window->guest_ram);
    const bool was_state_loaded = frame < window->frames;
    if (is_battle || was_state_loaded) {
        close_all_but_item_list(window);
    }
    if (was_state_loaded) {
        window->item_cards.reset();
    }
    if (is_battle) {
        update_item_list(window, upper, lower, frame);
        return;
    }

    const bool is_fitting_room = window->fitting_cards.is_in_room(window->guest_ram, upper, lower, frame);
    window->fitting_room_owner = is_fitting_room;
    window->fitting_cards.update(upper, lower, wide, wide_width, window->fitting, window->law_assets,
                                 window->icon_memory, is_fitting_room, window->guest_ram, paper, frame);
    if (is_fitting_room) {
        window->selected_unit.reset();
        window->party_equipment.reset();
        window->ability_cards.reset();
        window->jobs_cards.reset();
        close_shop_and_item_list(window);
        return;
    }

    // While Change Equipment has the screen, its question included, no other Unit Menu card may claim the picture. The
    // slots of Set Abilities stay behind after a visit, and between inventory and slots the game's step is 0 as there:
    // its card took one picture, and the Equipment card dissolved into the bare windows and back.
    if (viewer_party_equipment::has_screen({window->guest_ram})) {
        window->jobs_cards.reset();
        window->ability_cards.reset();
    } else {
        update_unit_card(window->jobs_cards);
        update_unit_card(window->ability_cards);
    }
    if (window->jobs_cards.visible || window->ability_cards.visible || window->ability_cards.holding_parent ||
        window->ability_cards.native_page) {
        window->party_equipment.reset();
        window->selected_unit.reset();
        close_shop_and_item_list(window);
        return;
    }

    auto& equipment = window->party_equipment;
    optimize_resume::prompt.restore(equipment, window->guest_ram, frame);
    update_unit_card(equipment);
    optimize_resume::prompt.remember(equipment, window->guest_ram, frame);
    log_equipment(window, frame);
    if (equipment.visible && equipment.leaving) {
        // Back to the Unit Menu: the Equipment card stays only until the Unit Menu's card can draw.
        close_shop_and_item_list(window);
        update_unit_card(window->selected_unit);
        if (window->selected_unit.visible) {
            equipment.reset();
        } else {
            window->selected_unit.reset();
        }
        return;
    }
    if (equipment.visible || equipment.holding_parent || equipment.native_pair) {
        window->selected_unit.reset();
        close_shop_and_item_list(window);
        return;
    }
    update_shop_or_unit_menu(window, upper, lower, wide, frame);
}

// Once for each picture, after every card (the rule is in dev_window_card_owner.hpp). Keeps the picture of the card of
// the Shop or the Fitting Room, drops it when the game's memory says that the visit is over, and logs each change of
// what the window shows.
template <class Window>
void update_card_hold(Window* window, uint64_t frame) {
    using viewer_card_owner::Family;
    using viewer_card_owner::Show;
    const auto number = static_cast<unsigned long long>(frame);
    if (frame < window->frames) { // a save state was loaded
        window->held_card.clear();
        window->held_family = Family::none;
    }
    const MenuView live = live_menu_view(window);
    const viewer_card_owner::Frame state = merchant_frame(window, live);
    const Family next = viewer_card_owner::next_held(state, window->held_family);
    if (live.canvas && next != Family::none) {
        window->held_card = *live.canvas;
    }
    if (next == Family::none) {
        window->held_card.clear();
    }
    window->held_family = window->held_card.empty() ? Family::none : next;
    if (!hud_mode(window)) {
        return;
    }

    const Show show = viewer_card_owner::decide(state, window->held_family);
    window->hud.card_frame(show == Show::card || show == Show::held);
    const bool was_held = window->logged_show == Show::held;
    if (show == Show::held && !was_held) {
        window->hold_since = frame;
    }
    if (show == window->logged_show && window->held_family == window->logged_held) {
        return;
    }
    if (was_held && show != Show::held) {
        std::fprintf(stderr, "DEV_WINDOW_CARD_HOLD family=%s frames=%llu end=%llu\n",
                     viewer_card_owner::name(window->logged_held),
                     static_cast<unsigned long long>(frame - window->hold_since), number);
    }
    std::fprintf(stderr, "DEV_WINDOW_SHOW show=%s held=%s visit=%d fitting_room=%d list=%d unit=%d frame=%llu\n",
                 viewer_card_owner::name(show), viewer_card_owner::name(window->held_family),
                 state.shop_visit ? 1 : 0, state.fitting_room ? 1 : 0, (window->shop.active && !window->shop.visit.list) ? 1 : 0,
                 window->fitting.active ? 1 : 0, number);
    window->logged_show = show;
    window->logged_held = window->held_family;
}

} // namespace viewer_merchant_cards
