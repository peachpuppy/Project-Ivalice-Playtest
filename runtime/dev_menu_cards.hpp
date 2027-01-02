#pragma once
// Brings the cards of the menus up to date: Clan Menu, System menu, Auction House, Pub, Clan Trials, the clan page over
// the maps, and the pages of a unit. Both windows (Windows and Linux) call the update functions once for each picture
// of the game, after the picture and the game's memory have arrived. dev_shown_page.hpp then says which card is up.
//
// The functions are templates because each window has its own `struct DevWindow`. Where the windows differ, they answer
// through a member of the same name:
//   cancel_pointer()  forgets a click or touch that is under way
//   forget_page_picture()  clears the retained Windows picture. SDL keeps it until a load.
//   toggle_law()      opens or closes the law card
//   auction_trace     Windows can log each step of an auction (IVALICE_DEV_AUCTION_TRACE)
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <vector>

#include "dev_auction_bidding.hpp"
#include "dev_auction_bidding_controls.hpp"
#include "dev_auction_bidding_state.hpp"
#include "dev_auction_house.hpp"
#include "dev_auction_preview.hpp"
#include "dev_battle_unit_state.hpp"
#include "dev_clan_transition.hpp"
#include "dev_fitting_cards.hpp"
#include "dev_page_resume.hpp"
#include "dev_pub_cards.hpp"
#include "dev_pub_page_change.hpp"
#include "dev_pub_trials_movement.hpp"
#include "dev_quick_save.hpp"
#include "dev_selected_unit_view.hpp"
#include "dev_shown_page.hpp"
#include "dev_slot_message_bar.hpp"
#include "dev_system_config.hpp"
#include "dev_system_menu.hpp"
#include "dev_system_slots.hpp"
#include "dev_system_transition.hpp"
#include "dev_unit_info_view.hpp"
#include "dev_wide_sheets.hpp"
#include "dev_window_card_owner.hpp"
#include "dev_window_clan.hpp"
#include "dev_window_clan_page.hpp"
#include "dev_window_clan_spots.hpp"
#include "dev_window_page_memory.hpp"

namespace viewer_menu_cards {

using namespace viewer_shown_page;

// ---- the pages of a unit ----

// Which Unit Info picture the window wants now, and the presenter's choice for the rows of this picture.
template <class Window>
void update_unit_view(Window* window, const uint32_t* wide, uint64_t frame) {
    const viewer_shop::Ram memory{window->guest_ram};
    const int wide_width = static_cast<int>(window->wide_w);
    int want = 0;
    const std::vector<uint32_t>* card = nullptr;
    uint64_t id = 0;
    bool between = false;
    window->unit_view.is_over_field = false; // of the picture before
    if (shows_widescreen(window) && !classic_view(window) && !trials_view(window)) {
        const auto* ready = ready_menu_view(window).canvas;
        const bool holding = window->ability_cards.holding_parent || window->party_equipment.holding_parent ||
                             window->selected_unit.holding_parent ||
                             (window->item_cards.hold_previous_parent &&
                              window->unit_view.last_id > viewer_unit_info::plain_id);
        if (ready == &window->jobs_cards.canvas) {
            want = 1;
            card = ready;
            id = viewer_card_number::change_jobs;
        } else if (ready == &window->ability_cards.picture()) {
            want = 1;
            card = ready;
            id = window->ability_cards.layout_id();
        } else if (ready == &window->party_equipment.canvas) {
            auto& equipment = window->party_equipment;
            if ((equipment.restored_question || equipment.restored_inventory) && window->frame_presented != 1) {
                // The saved card already covers the roster. Keep the live question over it until
                // the first new roster drawing arrives without the original menu.
                window->unit_view.reset();
                return;
            }
            equipment.restored_inventory = false;
            equipment.restored_question = false;
            want = 1;
            card = ready;
            id = window->party_equipment.layout_id();
        } else if (ready == &window->selected_unit.canvas) {
            want = 1;
            card = ready;
            id = window->selected_unit.why == 16  ? viewer_card_number::manual_sort
                 : window->selected_unit.why >= 7 ? viewer_card_number::unit_menu
                                                  : viewer_card_number::roster_card;
        } else if (!ready && holding) {
            want = 1;
        } else if (ready == &window->plain_roster.canvas) {
            want = 2;
        } else if (ready == &window->item_cards.canvas && viewer_selected_unit::is_roster_behind(memory)) {
            // The Item List over the roster. The roster card waits, and the list leaves as on the DS.
            window->unit_view.set_aside(window->fitting.unit.record);
            const bool slides_in = window->unit_view.slide_in(*ready, window->item_cards.coming,
                                                              window->frame_presented, wide, wide_width);
            if (!slides_in) {
                window->unit_view.slide_out(*ready, window->item_cards.slide, window->frame_presented, wide,
                                            wide_width);
            }
            return;
        } else if (ready == &window->item_cards.canvas && is_item_list_over_field(window)) {
            const auto& list = window->item_cards;
            const bool has_no_windows = shows_bare_scene(window) || !viewer_unit_pages::items(memory).open;
            if (!window->unit_view.slide_over_field(*ready, list.coming, list.slide, has_no_windows)) {
                window->unit_view.reset();
            }
            return;
        } else if (ready) {
            window->unit_view.reset(); // another card (a shop's) owns the picture: nothing is held over it
            return;
        }
        between = !card && !window->party_equipment.native_pair && !window->item_cards.native_pair &&
                  !window->item_cards.hold_previous_parent && window->unit_view.can_bridge() &&
                  viewer_selected_unit::command_or_idle(memory);
    }
    window->unit_view.returning(memory.u32(viewer_fitting_room::unit_ptr_addr),
                                viewer_fitting_room::info_light(window->pixels.data()));
    const bool used_before = window->unit_view.use;
    const bool game_before = window->unit_view.game;
    window->unit_view.update(want, card, id, window->frame_presented, wide, wide_width, between);
    if (window->unit_view.use != used_before || window->unit_view.game != game_before) {
        std::fprintf(stderr, "DEV_WINDOW_UNIT_VIEW use=%d game=%d want=%d rows=%d id=%llu lag=%d frame=%llu\n",
                     window->unit_view.use ? 1 : 0, window->unit_view.game ? 1 : 0, want, window->frame_presented,
                     static_cast<unsigned long long>(id), window->unit_view.lag,
                     static_cast<unsigned long long>(frame));
    }
}

// ---- Pub, Clan Trials, Auction House ----

// Another page is up, so the cards below stay away.
template <class Window>
bool other_card(const Window* window) {
    return window->dispatch.visible || window->dispatch.native_pair || window->hud.clan_open ||
           window->shop_cards.visible || window->item_cards.visible || window->fitting_cards.visible ||
           window->jobs_cards.visible || window->ability_cards.visible || window->ability_cards.holding_parent ||
           window->selected_unit.visible || window->selected_unit.holding_parent || window->party_equipment.visible ||
           window->party_equipment.holding_parent || clan_prototype(window) || system_panel(window) ||
           bidding_view(window);
}

// L / R turned from an open quest to an open trial (dev_pub_page_change.hpp). While the trial's page slides in, the
// picture is still the quest's card with the new page over it. True: it is on its way.
template <class Window>
bool slide_trial_in(Window* window) {
    auto& cards = window->pub_cards;
    const bool has_quest = cards.visible && cards.quest == viewer_pub_cards::QuestPage::notice &&
                           cards.page != viewer_pub_cards::Page::moving;
    if (!has_quest) {
        return false;
    }
    window->trials_movement.reset(); // when it has arrived, it does not come in a second time
    if (!window->pub_change.slide_in(window->trials_card.canvas, cards.canvas)) {
        return false;
    }
    window->pub_change.draw(cards.canvas);
    cards.hits.pieces.clear();
    return true;
}

// The way back, after the quest's card was drawn.
template <class Window>
void slide_trial_out(Window* window) {
    auto& cards = window->pub_cards;
    auto& change = window->pub_change;
    const bool has_quest = cards.visible && cards.page == viewer_pub_cards::Page::notice;
    if (!change.has_trial() || !has_quest) {
        change.reset();
        return;
    }
    if (change.slide_out(cards.canvas)) {
        change.draw(cards.canvas);
        cards.hits.pieces.clear();
    }
}

// Pub > Clan Trials (dev_pub_trials.hpp). The game's memory says whether the page is open. While the card is up, it
// takes the place of the wide room, and the Pub's quest list stands aside. Never beside the two DS screens.
template <class Window>
void update_trials_card(Window* window, uint64_t frame) {
    using viewer_pub_trials::Page;
    const uint32_t* upper = window->pixels.data();
    const uint32_t* lower = upper + 256 * 192;
    const bool has_clan_sheet = viewer_hud::clan_upper(upper);
    const bool can_show = shows_widescreen(window) && !other_card(window) && !window->bazaar_cards.visible &&
                          frame >= window->frames;
    const Page page = can_show ? viewer_pub_trials::trials_page(window->guest_ram) : Page::none;
    window->trials_visible = page != Page::none;
    window->trial_slides_in = false;
    if (window->trials_visible) {
        window->trials_card.draw(upper, lower, has_clan_sheet, window->wide.data(), static_cast<int>(window->wide_w),
                                 &window->ui);
    }
    if (page == Page::notice && slide_trial_in(window)) {
        window->trials_visible = false;
        window->trial_slides_in = true;
        return;
    }
    const bool gives_way_to_quest = can_show && window->pub_change.has_trial() &&
                                    viewer_pub_cards::quest_page(window->guest_ram) ==
                                        viewer_pub_cards::QuestPage::notice;
    if (gives_way_to_quest) {
        window->trials_movement.reset();
    } else {
        window->trials_movement.update(can_show && window->wide_w > 256u, window->trials_visible,
                                       has_clan_sheet ? upper : nullptr);
    }
    if (page == Page::notice) {
        window->pub_change.keep_trial(window->trials_card.canvas);
    } else if (window->trials_visible) {
        window->pub_change.reset();
    } else {
        window->trials_card.reset();
    }
    const int logged = static_cast<int>(page);
    if (logged != window->trials_logged) {
        window->trials_logged = logged;
        static const char* const names[] = {"none", "list", "notice"};
        std::fprintf(stderr, "DEV_PUB_TRIALS page=%s sheet=%d frame=%llu\n", names[logged], has_clan_sheet ? 1 : 0,
                     static_cast<unsigned long long>(frame));
    }
}

// The Auction House (dev_auction_house.hpp): the Auction Menu, its Records page, or the map of areas that it opened.
// The preview of a lot and the bidding have a card of their own, which comes first (bidding_view).
template <class Window>
void update_house_card(Window* window, uint64_t frame) {
    const uint32_t* upper = window->pixels.data();
    const uint32_t* lower = upper + 256 * 192;
    auto& card = window->house_card;
    const bool can_show = shows_widescreen(window) && !other_card(window) && !window->bazaar_cards.visible &&
                          !window->trials_visible && frame >= window->frames;
    const bool is_auction_page = window->hud.page == viewer_hud::Page::auction;
    if (can_show && viewer_auction_house::shows(is_auction_page, window->hud.memory, upper, card.visible)) {
        card.update(upper, lower);
    } else {
        card.reset();
    }
    const int state = card.visible ? card.level * 8 + card.rows : -1;
    if (state != window->house_logged) {
        window->house_logged = state;
        std::fprintf(stderr, "DEV_AUCTION_HOUSE visible=%d level=%d rows=%d frame=%llu\n", card.visible ? 1 : 0,
                     card.level, card.rows, static_cast<unsigned long long>(frame));
    }
}

// The Pub's quest list and its notices (dev_pub_cards.hpp). Beside the two DS screens the card is not shown, but it
// follows on, so the 16:9 picture is right at once on the way back.
template <class Window>
void update_pub_card(Window* window, uint64_t frame) {
    const uint32_t* lower = window->pixels.data() + 256 * 192;
    auto& cards = window->pub_cards;
    if (window->trial_slides_in) {
        return; // the quest's card is only the ground under the new page
    }
    const bool stays_away = !hud_mode(window) || other_card(window) ||
                            frame < window->frames || window->trials_visible;
    if (stays_away) {
        cards.reset();
        if (!window->trials_visible) {
            window->pub_change.reset();
        }
    } else {
        cards.update(lower, window->guest_ram,
                     {window->pixels.data(), &window->law_assets.font, &window->clan_catalog}, frame);
        slide_trial_out(window);
        static_assert(viewer_pub_cards::clear == viewer_pub_trials::opening_colour);
        if (cards.visible) {
            window->trials_movement.lay_over(cards.canvas);
        }
    }
    const int page = static_cast<int>(cards.page);
    if (page != window->pub_logged) {
        window->pub_logged = page;
        static const char* const names[] = {"none", "list", "notice", "held", "moving"};
        static_assert(sizeof(names) / sizeof(names[0]) == static_cast<size_t>(viewer_pub_cards::Page::moving) + 1,
                      "one name per Pub card page");
        std::fprintf(stderr, "DEV_PUB_CARD page=%s row=%d quest=%d bare=%d frame=%llu\n", names[page], cards.row,
                     static_cast<int>(cards.quest), cards.bare ? 1 : 0, static_cast<unsigned long long>(frame));
    }
}

// ---- the clan page over the maps (dev_window_clan_page.hpp) ----

// The open clan page is in the picture on screen (window->clan_layer): not in the two-screen view, not where nothing
// drew it.
template <class Window>
bool clan_page_blocks(const Window* window) {
    return window->clan_layer && window->clan_page.blocks() && shows_widescreen(window) && !classic_view(window);
}

// L3, J and the View menu follow the displayed view while an I / R3 switch is pending.
template <class Window>
viewer_clan_page::Key card_key_target(const Window* window) {
    if (!shows_widescreen(window)) {
        return viewer_clan_page::Key::none;
    }
    const bool is_battle = window->hud.page == viewer_hud::Page::battle;
    return viewer_clan_page::key_target(is_battle, window->clan_layer && window->clan_page.visible());
}

template <class Window>
void card_key(Window* window) {
    using viewer_clan_page::Key;
    switch (card_key_target(window)) {
    case Key::law:
        window->toggle_law();
        break;
    case Key::clan:
        if (window->clan_page.toggle() && window->clan_page.open) {
            window->cancel_pointer();
        }
        break;
    case Key::none:
        break;
    }
}

// On the two maps: only on the map itself, never with a card or menu up.
template <class Window>
bool clan_page_allowed(const Window* window) {
    return shows_widescreen(window) && !system_panel(window) && !bidding_view(window) && !pub_view(window) &&
           !menu_view(window).hits && !menu_view(window).canvas && !holding_menu_parent(window);
}

// On the other pages with the clan sheet it lies over the page's own card.
template <class Window>
bool clan_layer_allowed(const Window* window) {
    return hud_mode(window) && !classic_view(window) && !bidding_view(window);
}

template <class Window>
void update_clan_page(Window* window, uint64_t frame) {
    using viewer_clan_page::Spot;
    auto& page = window->clan_page;
    if (frame < window->frames) { // a save state was loaded
        page.reset();
        window->clan_follows = false;
    }
    static const viewer_clan_page::KeyFrames keys(std::getenv("IVALICE_DEV_CARD_KEYS"));
    if (keys.has(frame)) {
        card_key(window);
    }
    // Two proofs of the map that do not depend on each other: the panel with the place's name that the renderer has
    // laid out, and the game's own area map part (on the world map: the tag of the Main Menu, and the map's parts).
    const Spot before = page.spot();
    Spot spot = viewer_clan_spots::read(window->guest_ram, window->system_page, window->clan_follows);
    const bool on_map = spot == Spot::none;
    const bool leaves_other_page = before != Spot::none && !viewer_clan_page::is_map(before);
    const bool is_layer = !on_map || leaves_other_page;
    const int panel = on_map && viewer_page_memory::area_map(window->guest_ram) ? window->panel_top : -1;
    if (on_map && viewer_page_memory::world_map(window->guest_ram) &&
        viewer_clan_page::menu_tag(window->pixels.data() + 256 * 192, window->picture_light)) {
        spot = Spot::world;
    }
    page.update({is_layer ? clan_layer_allowed(window) : clan_page_allowed(window),
                 panel,
                 window->picture_light,
                 window->pixels.data(),
                 {&window->law_assets, &window->clan_catalog, -1},
                 spot}, frame);

    constexpr int all_in = viewer_clan_page::slide_frames;
    const int state = !page.visible()       ? 0
                      : page.shown < all_in ? 1
                      : page.page == 0      ? 2
                      : page.page < all_in  ? 3
                                            : 4;
    if (state != window->clan_page_logged) {
        window->clan_page_logged = state;
        static const char* const names[] = {"none", "strip_moving", "strip", "page_moving", "page"};
        std::fprintf(stderr, "DEV_CLAN_PAGE state=%s open=%d spot=%d panel=%d light=%d frame=%llu\n", names[state],
                     page.open ? 1 : 0, static_cast<int>(page.spot()), panel, window->picture_light,
                     static_cast<unsigned long long>(frame));
    }
}

// ---- the bidding in the Auction House (dev_auction_bidding.hpp) ----

// For the log.
inline const char* bidding_page_name(BiddingPage page) {
    switch (page) {
    case BiddingPage::native:
        return "native";
    case BiddingPage::live:
        return "live";
    case BiddingPage::hold:
        return "hold";
    case BiddingPage::black:
        return "black";
    case BiddingPage::modal:
        return "modal";
    case BiddingPage::closing_modal:
        return "closing-modal";
    case BiddingPage::preview:
        return "preview";
    case BiddingPage::watch:
        return "watch";
    case BiddingPage::both:
        return "both";
    }
    return "black";
}

// Draws the card of the page that `window->bidding_page` names. False: no auction is up.
template <class Window>
bool draw_bidding_card(Window* window, const uint32_t* upper, const uint32_t* lower, int preview_light) {
    auto& card = window->bidding_card;
    const auto& state = window->bidding_state;
    const bool has_pad = window->last_input_pad;
    const auto positions = [&] {
        return has_pad ? viewer_auction_bidding::controller_positions(window->controls.pad)
                       : viewer_auction_bidding::native_positions;
    };
    window->bidding_current = false;
    switch (window->bidding_page) {
    case BiddingPage::native:
        window->bidding_has_picture = false;
        return false;
    case BiddingPage::both: // the two DS screens (classic_view)
        window->bidding_has_picture = false;
        return true;
    case BiddingPage::live:
        card.draw(upper, lower, positions(), has_pad);
        window->bidding_has_picture = true;
        return true;
    case BiddingPage::black:
        window->bidding_fade.assign(viewer_clan::width * viewer_clan::height, 0);
        return true;
    case BiddingPage::hold:
        if (state.upper_light < 0 || state.lower_light < 0) {
            if (window->bidding_has_picture) { // the last card, as light as the game's picture is now
                const int light = state.light;
                window->bidding_fade.resize(card.canvas.size());
                std::transform(card.canvas.begin(), card.canvas.end(), window->bidding_fade.begin(),
                               [light](uint32_t colour) {
                                   return light == 16 ? colour : viewer_fitting_cards::native_fade(colour, light);
                               });
            }
            return true;
        }
        card.draw_transition(upper, lower, state.upper_light, state.lower_light, positions(), has_pad);
        break;
    case BiddingPage::modal:
        card.draw_modal(lower);
        break;
    case BiddingPage::closing_modal:
        card.draw_modal(upper);
        break;
    case BiddingPage::preview:
        card.draw_preview(lower, upper, preview_light, positions(), has_pad);
        break;
    case BiddingPage::watch:
        card.draw_watch(upper, lower, state.light, positions(), has_pad);
        break;
    }
    window->bidding_current = true;
    window->bidding_has_picture = true;
    return true;
}

template <class Window>
bool update_bidding_card(Window* window, const uint32_t* upper, const uint32_t* lower, uint64_t frame) {
    const bool can_show = hud_mode(window);
    if (frame < window->frames || !can_show) {
        if (window->bidding_page == BiddingPage::modal) {
            window->cancel_pointer();
        }
        window->bidding_state = {};
        window->bidding_page = BiddingPage::native;
        window->bidding_has_picture = false;
    }
    if (!can_show) {
        return false;
    }
    const auto& state = window->bidding_state;
    const BiddingPage previous = window->bidding_page;
    const bool was_ready = state.input_ready;
    const int previous_upper = state.upper_light;
    const int previous_lower = state.lower_light;

    BiddingPage page = window->bidding_state.update(upper, lower, window->guest_ram);
    // The preview of a lot comes from the game's memory (dev_auction_preview.hpp).
    const int preview_light =
        page == BiddingPage::native ? viewer_auction_preview::decide(upper, lower, window->guest_ram) : -1;
    const bool is_preview = preview_light >= 0;
    if (is_preview) {
        page = BiddingPage::preview;
    }
    window->bidding_page = page;
    if (is_preview != window->auction_preview_logged) {
        window->auction_preview_logged = is_preview;
        std::fprintf(stderr, "DEV_AUCTION_PREVIEW shown=%d light=%d frame=%llu\n", is_preview ? 1 : 0, preview_light,
                     static_cast<unsigned long long>(frame));
    }
    // The places for clicks change, so a click that is under way must not end on the new page.
    const bool has_changed = previous != page;
    if (has_changed && (previous == BiddingPage::native || previous == BiddingPage::modal ||
                        previous == BiddingPage::watch || page == BiddingPage::watch)) {
        window->cancel_pointer();
    }
    const bool has_new_state = was_ready != state.input_ready || previous_upper != state.upper_light ||
                               previous_lower != state.lower_light;
    if (window->auction_trace && (has_changed || (page != BiddingPage::native && has_new_state))) {
        std::fprintf(stderr, "DEV_AUCTION_VIEW frame=%llu page=%s input=%u upper=%d lower=%d\n",
                     static_cast<unsigned long long>(frame), bidding_page_name(page),
                     static_cast<unsigned>(state.input_ready), state.upper_light, state.lower_light);
    }
    return draw_bidding_card(window, upper, lower, preview_light);
}

// ---- Clan Menu and System menu ----

// Only the chosen command is needed to distinguish the Laws and Clan Privileges pages.
template <class Window>
void follow_clan_home(Window* window, const uint32_t* upper, const uint32_t* lower, uint64_t frame) {
    constexpr size_t old_sheet_pixels = 256 * 192; // states through v0.4.10 also carried a Clan Home screen
    const auto saved = page_resume::record.take(page_resume::Kind::clan_ledger, frame);
    if (saved.size() == 1 || saved.size() == 1 + old_sheet_pixels) {
        window->clan_row = static_cast<int>(saved.front());
    }
    if (!window->hud.clan_open) {
        window->clan_row = -1;
    } else if (viewer_clan_transition::home_ready(upper, lower)) {
        const int row = viewer_clan::home_row(lower);
        if (row >= 0) {
            window->clan_row = row;
        }
    }
    if (window->clan_row >= 0) {
        page_resume::record.remember(page_resume::Kind::clan_ledger, frame, {static_cast<uint32_t>(window->clan_row)});
    }
}

// The quick save, or a page on a wide sheet. They have the window to themselves.
template <class Window>
bool draw_sheet_page(Window* window, const uint32_t* upper, const uint32_t* lower, uint64_t frame) {
    using Page = viewer_system_transition::Page;
    const viewer_shop::Ram memory{window->guest_ram};
    if (viewer_quick_save::compose(window->quick_save, memory, frame, {&window->law_assets}, window->system_canvas,
                                   window->system_hits)) {
        window->ledger_exit.reset();
        window->name_prompt.reset();
        window->system_page = Page::quick_save;
    } else if (viewer_wide_sheets::compose(window->ledger_exit, window->name_prompt, memory, frame, upper, lower,
                                           {&window->law_assets}, window->system_canvas, window->system_hits)) {
        window->system_page = Page::wide_sheet;
    } else {
        return false;
    }
    window->system_transition = {};
    window->system_slots = {};
    return true;
}

// Save, Load, Config and the popups of the System menu. `wide`: the 16:9 picture, or null.
template <class Window>
void draw_system_page(Window* window, const uint32_t* upper, const uint32_t* lower, const uint32_t* wide) {
    using Page = viewer_system_transition::Page;
    const viewer_shop::Ram memory{window->guest_ram};
    const int wide_width = static_cast<int>(window->wide_w);
    auto& slots = window->system_slots;
    auto& motion = window->system_transition;
    auto& canvas = window->system_canvas;
    auto& hits = window->system_hits;

    viewer_system_slots::update(slots, lower, wide, window->wide_w, memory);
    const auto* paper = window->law_assets.menu_wood.data();
    viewer_clan::DrawData data{&window->law_assets};
    auto commands = viewer_system_menu::commands(memory);
    motion.config_motion.read(memory, !window->has_last_picture());
    if (viewer_system_slots::active(slots)) {
        viewer_system_slots::compose(slots, upper, lower, canvas, paper, data, hits, wide, window->wide_w);
        window->system_page = Page::slots;
    } else if (viewer_config_opening::draw_settled_page(motion.config_motion, lower, {wide, wide_width}, paper, data,
                                                        canvas, hits)) {
        window->system_page = Page::config;
    } else if (viewer_system_menu::matches(lower, commands)) {
        if (commands.other_system()) {
            viewer_system_menu::compose(lower, data, canvas, hits, commands.box);
        } else {
            viewer_system_menu::compose(lower, data, canvas, hits);
        }
        window->system_page = Page::menu;
    }
    window->system_page = viewer_system_transition::step(motion, window->system_page, upper, lower, wide,
                                                         window->wide_w, canvas, hits, data, paper, commands, slots,
                                                         memory);
    viewer_slot_message_bar::draw(slots, window->system_page, canvas);
    if (!wide) {
        return;
    }
    viewer_system_transition::hold_main(motion, motion.main_wide, window->wide.data(), wide_width);
    if (window->fine_w) {
        viewer_system_transition::hold_main(motion, motion.main_fine, window->fine_pixels.data(),
                                            static_cast<int>(window->fine_w),
                                            static_cast<int>(window->fine_h / 192u));
    }
}

// Once for each picture of the game, not each time the window is painted.
template <class Window>
void update_menu_cards(Window* window, bool has_wide, uint64_t frame) {
    using Page = viewer_system_transition::Page;
    const uint32_t* upper = window->pixels.data();
    const uint32_t* lower = upper + 256 * 192;
    const uint32_t* wide = has_wide ? window->wide.data() : nullptr;
    const bool is_bidding = update_bidding_card(window, upper, lower, frame);
    const bool has_unit_card = window->jobs_cards.visible || window->ability_cards.visible ||
                               window->ability_cards.holding_parent || window->selected_unit.visible ||
                               window->selected_unit.holding_parent || window->party_equipment.visible ||
                               window->party_equipment.holding_parent;
    const bool has_other_page = window->fitting_cards.visible || has_unit_card || is_bidding;
    if (frame < window->frames || has_other_page) {
        window->clan_transition.reset();
        window->system_slots = {};
        window->quick_save = {};
        window->ledger_exit.reset();
        window->name_prompt.reset();
        window->system_transition = {};
        window->system_page = Page::none;
    }
    // Pages share some of the DS artwork. While one of those is up, it must not be taken for a menu.
    if (has_other_page) {
        return;
    }
    follow_clan_home(window, upper, lower, frame);
    if (hud_mode(window)) {
        window->clan_transition.update(upper, lower, wide, window->wide_w, window->hud.clan_open,
                                       window->law_assets.menu_wood.data(),
                                       {&window->law_assets, &window->clan_catalog, window->clan_row},
                                       {window->guest_ram});
    }
    window->system_page = Page::none;
    const bool can_draw = hud_mode(window) && window->law_assets.font.ok();
    if (can_draw && !draw_sheet_page(window, upper, lower, frame)) {
        draw_system_page(window, upper, lower, wide);
    }
}

// A load and a soft reset both close the old menus, including a card held while its successor was opening.
template <class Window>
void forget_pages(Window* window) {
    if (window->bidding_page == BiddingPage::modal) {
        window->cancel_pointer();
    }
    window->clan_transition.reset();
    window->clan_row = -1;
    window->fitting_cards.reset();
    window->jobs_cards.reset();
    window->selected_unit.reset();
    window->party_equipment.leave();
    window->ability_cards.reset();
    window->shop.leave(); // The Unit Item List and Buy/Sell share a tracker across pictures.
    window->shop_cards.reset();
    window->item_cards.reset();
    window->pub_cards.reset();
    window->clan_page.reset();
    window->bazaar_cards.reset();
    window->new_item.reset();
    window->dispatch.reset();
    window->battle_unit.forget();
    window->trials_card.reset();
    window->trials_movement.reset();
    window->trials_visible = false;
    window->trial_slides_in = false;
    window->pub_change.reset();
    window->house_card.reset();
    window->held_card.clear();
    window->held_family = viewer_card_owner::Family::none;
    window->bidding_state = {};
    window->bidding_page = BiddingPage::native;
    window->bidding_has_picture = false;
    window->forget_page_picture();
    window->system_transition = {};
    window->system_slots = {};
    window->quick_save = {};
    window->ledger_exit.reset();
    window->name_prompt.reset();
    window->system_page = Window::SystemPage::none;
}

template <class Window>
void forget_restarted(Window* window) {
    forget_pages(window);
    window->fitting.leave();
    window->unit_view.reset();

    // Story flashes turn both screens white too. Keep the battle until memory no longer names a scene.
    if (window->guest_ram && viewer_page_memory::Mem{window->guest_ram}.u32(viewer_page_memory::scene_addr) != 0) {
        return;
    }
    window->hud.end_page();
    window->hud.law_auto = 0;
    window->law_open = false;
    window->law_slide = 0;
    window->place_card.reset();
}

// Even before its values are complete, the tracker can keep the old unit for several pictures of a loaded field. Outside
// a battle it belongs to the menus.
template <class Window>
void leave_unit_after_load(Window* window) {
    if (viewer_shown_page::hud_mode(window) &&
        viewer_hud::battle_view(window->hud, static_cast<int>(window->wide_w))) {
        window->fitting.leave();
    }
}

// A load can jump between visits. Ask for the restored shop's room only after the old cards are gone.
template <class Window>
void reset_loaded_pages(Window* window) {
    window->clan_transition.forget_readings_after_load();
    window->pacing.snapshot_loaded();
    window->map_dial = {};
    window->incoming_dial = 0;
    window->restart = {};
    const auto unit_info_before = window->battle_unit;
    forget_pages(window);
    window->law_cards.page.reset();
    window->law_cards.popup.reset();
    window->unit_view.reset();
    window->shop_cards.prepare_for_loaded_state(window->guest_ram);
    window->pub_cards.prepare_for_loaded_state(window->guest_ram);
    window->names.align_badges_after_load();
    leave_unit_after_load(window);
    window->hud.is_state_loaded = true;
    if (viewer_shown_page::hud_mode(window)) {
        const viewer_battle_unit::State state = viewer_battle_unit::read({window->guest_ram});
        window->battle_unit.prepare_for_loaded_state(state, unit_info_before);
        if (state.page != viewer_battle_unit::Page::none) {
            window->fitting.leave();
            window->fitting.is_battle_ability_page_loaded = state.page == viewer_battle_unit::Page::abilities;
        }
    }
}

} // namespace viewer_menu_cards
