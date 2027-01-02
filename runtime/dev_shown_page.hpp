#pragma once
// Which page is on the screen? Asked by both windows (Windows and Linux) for drawing, for clicks and for the messages
// of the game. Nothing is drawn or changed here.
//
// Start reading at menu_view(): it gives the picture of the card that is up, and where on it can be clicked.
//
// Each window has its own `struct DevWindow`, so the functions are templates. The two structs name their pages alike.
// Where the windows differ, they answer through a member of the same name:
//   has_last_picture()  whether a finished picture is on the screen that can stay there for a moment
//   card_drop_now       tests on Windows can make a card drop out (IVALICE_DEV_CARD_DROP)
//   has_doubt           tests on Windows can make a page ask for both DS screens (IVALICE_DEV_PAGE_DOUBT)
#include <cstdint>
#include <vector>

#include "dev_auction_bidding_state.hpp"
#include "dev_fitting_cards.hpp"
#include "dev_last_step.hpp"
#include "dev_selected_unit_view.hpp"
#include "dev_system_transition.hpp"
#include "dev_unit_info_view.hpp"
#include "dev_window_card_owner.hpp"
#include "dev_window_clan.hpp"
#include "dev_window_hud.hpp"
#include "dev_window_layout.hpp"

namespace viewer_shown_page {

using BiddingPage = viewer_auction_bidding::Presentation;

// The canvas of a card and its places for clicks. No canvas: the game's own picture is shown.
struct MenuView {
    const std::vector<uint32_t>* canvas = nullptr;
    const viewer_clan::Layout* hits = nullptr;
};

// For a picture that takes no clicks.
inline const viewer_clan::Layout* no_targets() {
    static const viewer_clan::Layout nothing{};
    return &nothing;
}

template <class Window>
bool single_screen(const Window* window) {
    return window->layout.mode == viewer_layout::Mode::single;
}

// The widescreen layout is the only one with a single screen.
template <class Window>
bool hud_mode(const Window* window) {
    return single_screen(window);
}

// Our pages can be up: widescreen, and the player has not switched to the two DS screens (R3 / I).
template <class Window>
bool shows_widescreen(const Window* window) {
    return hud_mode(window) && !window->layout.info;
}

// A soft reset has begun and the game has not drawn a picture since (viewer_hud::Restart): no page of ours, no held
// picture.
template <class Window>
bool screens_white(const Window* window) {
    return hud_mode(window) && window->restart.on;
}

// ---- one question for each kind of page ----

template <class Window>
bool bidding_view(const Window* window) {
    const bool has_card = window->bidding_page != BiddingPage::native && window->bidding_page != BiddingPage::both;
    return has_card && hud_mode(window);
}

template <class Window>
bool clan_prototype(const Window* window) {
    return hud_mode(window) && window->clan_transition.visible && !window->layout.info;
}

template <class Window>
bool system_panel(const Window* window) {
    return window->system_page != viewer_system_transition::Page::none &&
           viewer_clan::is_drawn(window->system_canvas) && shows_widescreen(window);
}

// Save, Load, Config: a page for the whole window. The popups of the System menu leave the map around them.
template <class Window>
bool has_whole_system_page(const Window* window) {
    using SystemPage = viewer_system_transition::Page;
    return system_panel(window) && window->system_page != SystemPage::menu &&
           window->system_page != SystemPage::overlay;
}

template <class Window>
bool shop_card(const Window* window) {
    return window->shop_cards.visible && !window->layout.info && hud_mode(window);
}

template <class Window>
bool trials_view(const Window* window) {
    return window->trials_visible && shows_widescreen(window);
}

template <class Window>
bool is_trials_page_moving(const Window* window) {
    return window->trials_movement.movement.is_moving() && shows_widescreen(window);
}

template <class Window>
bool house_view(const Window* window) {
    return window->house_card.visible && shows_widescreen(window);
}

template <class Window>
bool pub_view(const Window* window) {
    return window->pub_cards.visible && shows_widescreen(window);
}

// The Bazaar's card on its way over the live shop or off it (viewer_bazaar::State::above).
template <class Window>
bool bazaar_sliding(const Window* window) {
    return window->bazaar_cards.visible && window->bazaar_cards.above && shows_widescreen(window);
}

// The Bazaar's "A new item is available" page. Its cards lie over the shop drawn without the game's own windows, so
// they show from the first picture that was drawn so.
template <class Window>
bool new_item_page(const Window* window) {
    return window->new_item.page && shows_widescreen(window);
}

// The Item List of a battle lies over the live field, and slides over it. In the Unit Menu it lies over the roster.
template <class Window>
bool is_item_list_over_field(const Window* window) {
    const viewer_shop::Ram memory{window->guest_ram};
    return window->item_cards.visible && viewer_unit_pages::is_in_battle(memory) &&
           !viewer_selected_unit::is_roster_behind(memory);
}

// It is on its way in this picture: its page is a layer over the field (viewer_unit_info::Presenter::layer).
template <class Window>
bool item_list_sliding(const Window* window) {
    return window->unit_view.is_over_field && shows_widescreen(window);
}

// Unit Info in a battle: its pages lie over the live field (dev_battle_unit_view.hpp).
template <class Window>
bool battle_unit_view(const Window* window) {
    return window->battle_unit.is_visible() && shows_widescreen(window);
}

// This 16:9 picture was drawn without the game's own windows.
template <class Window>
bool shows_bare_scene(const Window* window) {
    constexpr int bare_scene = 5; // dev_bare_scene_mode
    return window->frame_presented == bare_scene;
}

template <class Window>
bool new_item_view(const Window* window) {
    return new_item_page(window) && window->new_item.visible && shows_bare_scene(window);
}

// Whether a page of the shop, or the Item List of a battle, wants the next pictures drawn so.
template <class Window>
bool wants_bare_scene(const Window* window) {
    const bool is_list_moving = window->item_cards.list_moving && is_item_list_over_field(window);
    return bazaar_sliding(window) || new_item_page(window) ||
           (shows_widescreen(window) && (window->shop_cards.needs_bare_scene() || is_list_moving));
}

// ---- the last finished picture stays for a moment ----

// A menu has opened, but its first page is not ready yet.
template <class Window>
bool holding_menu_parent(const Window* window) {
    if (!shows_widescreen(window)) {
        return false;
    }
    if (bidding_view(window)) {
        return window->bidding_page == BiddingPage::hold && !window->bidding_has_picture;
    }
    if (window->fitting_cards.visible) {
        return window->fitting_cards.page == viewer_fitting_cards::Page::opening;
    }
    return window->ability_cards.holding_parent || window->party_equipment.holding_parent ||
           window->selected_unit.holding_parent || window->item_cards.hold_previous_parent;
}

// A page is unsure for a moment: the last finished picture stays and takes no click (dev_page_guard.hpp).
template <class Window>
bool is_page_held(const Window* window) {
    return window->page_guard.is_holding() && !window->layout.info && !screens_white(window);
}

// A page of ours asks for the last finished picture while it opens or leaves.
template <class Window>
bool page_keeps_picture(const Window* window) {
    const auto& unit = window->selected_unit;
    const bool is_unit_moving = unit.entering || unit.leaving ||
                                (window->item_cards.hold_previous_parent &&
                                 window->unit_view.last_id > viewer_unit_info::plain_id);
    return window->has_last_picture() &&
           viewer_unit_info::still_picture(holding_menu_parent(window), is_unit_moving, window->unit_view) &&
           !screens_white(window);
}

// The last finished picture stays on the screen: nothing is drawn this time.
template <class Window>
bool still_picture(const Window* window) {
    return page_keeps_picture(window) || (is_page_held(window) && window->has_last_picture());
}

// ---- the card that is up ----

// The card of the first page that is open, in the order in which they cover each other.
template <class Window>
MenuView open_menu_view(const Window* window) {
    const bool is_wide = shows_widescreen(window);
    const auto view_of = [](const auto& page) { return MenuView{&page.canvas, &page.hits}; };

    if (window->bazaar_cards.visible && !window->bazaar_cards.above && is_wide) {
        return view_of(window->bazaar_cards);
    }
    if (window->dispatch.visible) {
        return view_of(window->dispatch);
    }
    if (bidding_view(window) && !window->layout.info) {
        const auto& card = window->bidding_card;
        if (window->bidding_page == BiddingPage::live || window->bidding_current) {
            return view_of(card);
        }
        return {holding_menu_parent(window) ? nullptr : &window->bidding_fade, &card.hits};
    }
    if (holding_menu_parent(window)) {
        // The last finished picture stays (still_picture). Only without one the opening card is drawn.
        const bool draws_opening = window->fitting_cards.visible && !window->has_last_picture();
        return {draws_opening ? &window->fitting_cards.canvas : nullptr, no_targets()};
    }
    if (window->fitting_cards.visible && is_wide) {
        return view_of(window->fitting_cards);
    }
    if (window->jobs_cards.visible && is_wide) {
        return view_of(window->jobs_cards);
    }
    if (window->ability_cards.visible && is_wide) {
        return {&window->ability_cards.picture(), &window->ability_cards.hits};
    }
    if (window->party_equipment.visible && is_wide) {
        return view_of(window->party_equipment);
    }
    if (clan_prototype(window)) {
        return view_of(window->clan_transition);
    }
    if (shop_card(window)) {
        return view_of(window->shop_cards);
    }
    if (window->item_cards.visible && is_wide) {
        return window->unit_view.is_over_field ? MenuView{} : view_of(window->item_cards);
    }
    if (window->selected_unit.visible && is_wide) {
        return view_of(window->selected_unit);
    }
    if (trials_view(window)) {
        return view_of(window->trials_card);
    }
    if (house_view(window)) {
        return view_of(window->house_card);
    }
    if (window->plain_roster.visible && is_wide) {
        return view_of(window->plain_roster);
    }
    return {};
}

// The open card, once it has a picture. Until then the game's own screens are shown.
template <class Window>
MenuView ready_menu_view(const Window* window) {
    const MenuView card = open_menu_view(window);
    return card.canvas && !viewer_clan::is_drawn(*card.canvas) ? MenuView{} : card;
}

// For tests only: a ready Shop or Fitting Room card counts as not ready, to see what the window does when one drops
// out.
template <class Window>
MenuView live_menu_view(const Window* window) {
    const MenuView ready = ready_menu_view(window);
    const bool can_drop = ready.canvas == &window->shop_cards.canvas || ready.canvas == &window->fitting_cards.canvas;
    return window->card_drop_now && can_drop ? MenuView{} : ready;
}

template <class Window>
bool merchant_layout(const Window* window) {
    return hud_mode(window) && (window->shop.reserve_layout() || window->fitting.active);
}

// What the rule for the Shop and the Fitting Room wants to know (dev_window_card_owner.hpp). Whether the player is at a
// merchant or in the Fitting Room comes from the game's memory.
template <class Window>
viewer_card_owner::Frame merchant_frame(const Window* window, const MenuView& live) {
    using viewer_card_owner::Family;
    viewer_card_owner::Frame frame;
    frame.hud = hud_mode(window);
    frame.classic = frame.hud && window->layout.info;
    frame.card = live.canvas != nullptr;
    frame.card_family = live.canvas == &window->shop_cards.canvas      ? Family::shop
                        : live.canvas == &window->fitting_cards.canvas ? Family::fitting
                                                                       : Family::none;
    frame.merchant = merchant_layout(window);
    frame.battle = viewer_hud::battle_view(window->hud, static_cast<int>(window->wide_w));
    frame.shop_visit = window->shop.visit.list != 0;
    frame.fitting_room = window->fitting_room_owner;
    return frame;
}

template <class Window>
viewer_card_owner::Show merchant_show(const Window* window) {
    return viewer_card_owner::decide(merchant_frame(window, live_menu_view(window)), window->held_family);
}

// The card on the screen: one that is ready, else the kept picture of the Shop or the Fitting Room, which takes no
// clicks.
template <class Window>
MenuView page_view(const Window* window) {
    const MenuView live = live_menu_view(window);
    if (window->unit_view.use) {
        return {&window->unit_view.out, window->unit_view.live_card && live.hits ? live.hits : no_targets()};
    }
    if (window->unit_view.game) {
        return {}; // a Unit Info card whose rows still have the game's windows in them: the game's picture
    }
    const bool is_held = !live.canvas && !window->held_card.empty() &&
                         merchant_show(window) == viewer_card_owner::Show::held;
    return is_held ? MenuView{&window->held_card, no_targets()} : live;
}

// The card with those messages of the game over it that it does not show itself (dev_message_layer.hpp).
template <class Window>
MenuView menu_view(const Window* window) {
    const MenuView page = page_view(window);
    if (page.canvas && window->messages.picture()) {
        return {window->messages.picture(), &window->messages.hits()};
    }
    return page;
}

// What the game's messages lie over: a page or card for the whole window, or the Pub's cards over the live scene.
template <class Window>
MenuView page_under_messages(const Window* window) {
    if (has_whole_system_page(window)) {
        return {&window->system_canvas, &window->system_hits};
    }
    const MenuView card = page_view(window);
    if (!card.canvas && pub_view(window)) {
        return {&window->pub_cards.canvas, &window->pub_cards.hits};
    }
    return card;
}

template <class Window>
bool page_needs_ds_places(const Window* window) {
    viewer_hud::PageState page;
    page.is_reserved = merchant_layout(window);
    const bool has_page = menu_view(window).canvas != nullptr && !window->shop_cards.is_room_only;
    page.is_on_screen = has_page || is_page_held(window);
    page.has_player_left = window->shop.player_left;
    return viewer_hud::page_needs_ds_places(page);
}

// The Item List with its Item Info is the one page of ours that covers all of a battle. There it counts from the picture
// in which the game opens it, before our page is up: the page comes in where the game's list does, and in Spanish and
// French the line "L R Item Info" is so long that it touched the list and took it along to the left edge.
template <class Window>
bool is_item_list_up(const Window* window) {
    const viewer_shop::Ram memory{window->guest_ram};
    const bool is_expected = window->item_cards.visible || viewer_unit_pages::is_in_battle(memory);
    return is_expected && viewer_unit_pages::items(memory).open;
}

// ---- the two DS screens beside each other ----

// The player has asked for them (R3 / I), or a page cannot show what the game has open.
template <class Window>
bool classic_view(const Window* window) {
    const bool does_page_ask = window->party_equipment.native_pair || window->dispatch.native_pair ||
                               window->pub_cards.native_pair || window->ability_cards.native_page ||
                               window->new_item.native_pair || window->item_cards.native_pair ||
                               viewer_selected_unit::is_inside_recruit({window->guest_ram}) ||
                               window->clan_transition.native_pair || window->messages.has_unreadable_message() ||
                               window->battle_unit.native_pair ||
                               window->bidding_page == BiddingPage::both || window->has_doubt;
    return hud_mode(window) && (window->layout.info || does_page_ask);
}

// They are really on the window, not only wanted by a page that is unsure for a moment. The runtime asks this one:
// while the last picture stays, it goes on drawing for 16:9, so nothing starts from a wrong place afterwards.
template <class Window>
bool shows_both_screens(const Window* window) {
    return classic_view(window) && !is_page_held(window);
}

// The runtime moves the game's pieces from the edges of the DS screen to the edges of the 16:9 picture. They stay at
// their DS places while a page of ours reads them there. That is so in a battle too: the Item List had no "Item Info"
// and no "Back" there, and its Item Info, a panel at the right edge, was not found at all. The game closes the list
// about 30 pictures before our page goes, so the battle's own pieces are back at the edges when they are seen again.
// Behind Unit Info the runtime moves the portrait card by itself (viewer_battle_unit::presented_mode).
template <class Window>
bool moves_edge_pieces(const Window* window) {
    const bool is_drawn_in_wide = hud_mode(window) && !shows_both_screens(window) && !trials_view(window) &&
                                  !house_view(window) && !window->pub_cards.bare;
    const bool reads_ds_places = page_needs_ds_places(window) || new_item_page(window);
    return is_drawn_in_wide && !is_item_list_up(window) && !window->battle_unit.is_open &&
           viewer_hud::moves_edge_cards(window->hud, window->layout.info, static_cast<int>(window->wide_w),
                                        reads_ds_places);
}

template <class Window>
viewer_last_step::Page page_that_asks_for_both(const Window* window) {
    using viewer_last_step::Page;
    if (window->party_equipment.native_pair) {
        return Page::equipment;
    }
    if (window->dispatch.native_pair) {
        return Page::dispatch;
    }
    if (window->ability_cards.native_page) {
        return Page::abilities;
    }
    if (window->item_cards.native_pair) {
        return Page::items;
    }
    if (window->pub_cards.native_pair) {
        return Page::pub;
    }
    if (window->new_item.native_pair) {
        return Page::new_item;
    }
    if (window->clan_transition.native_pair) {
        return Page::clan;
    }
    return window->bidding_page == BiddingPage::both ? Page::auction : Page::other;
}

// What this picture is drawn from, in the order in which compose_single asks. For the watchers in dev_last_step.hpp.
template <class Window>
viewer_last_step::View shown_view(const Window* window) {
    using viewer_last_step::Kind;
    using viewer_last_step::Page;
    if (classic_view(window)) {
        const bool is_players_choice = window->layout.info;
        return {Kind::both, is_players_choice ? Page::none : page_that_asks_for_both(window), is_players_choice};
    }
    if (screens_white(window)) {
        return {Kind::white, Page::none, false};
    }
    if (has_whole_system_page(window)) {
        return {Kind::system, Page::none, false};
    }
    if (const MenuView card = page_view(window); card.canvas) {
        return {Kind::card, viewer_last_step::page_of(*window, card.canvas), false};
    }
    if (is_trials_page_moving(window)) {
        return {Kind::card, Page::trials, false};
    }
    // Cards laid over the live scene.
    if (pub_view(window)) {
        return {Kind::card, Page::pub, false};
    }
    if (window->pub_cards.between) {
        return {Kind::scene, Page::pub, false, true};
    }
    if (bazaar_sliding(window)) {
        return {Kind::card, Page::bazaar, false};
    }
    if (item_list_sliding(window)) {
        return {Kind::card, Page::items, false};
    }
    if (battle_unit_view(window)) {
        return {Kind::card, Page::unit, false};
    }
    if (new_item_view(window)) {
        return {Kind::card, Page::new_item, false};
    }
    if (hud_mode(window) && window->title_crest.shown) {
        return {Kind::title, Page::none, false};
    }
    return {Kind::scene, Page::none, false};
}

} // namespace viewer_shown_page
