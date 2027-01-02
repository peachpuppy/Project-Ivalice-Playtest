#pragma once
// The pages that fill the whole view, so that nothing of the live scene is drawn. compose_single() of both windows
// (Windows and Linux) asks whole_page() first and draws the page it names; see dev_window_layers.hpp for the rest.
//
// The functions are templates because each window has its own `struct DevWindow`. Where the windows differ, they answer
// through a member of the same name:
//   can_draw_card()  SDL leaves out a card whose picture does not have the size of the view's canvas
#include "dev_shown_page.hpp"
#include "dev_window_hud.hpp"

namespace viewer_whole_page {

enum class WholePage {
    none,          // the live scene, perhaps with cards over it
    both_screens,  // the two DS screens beside each other
    summon,        // one scene over both DS screens
    white,         // the game has just been reset
    system,        // Save, Load, Config
    moving_trials, // Clan Trials on its way in or out
    card,          // a card of a menu, a shop or a unit
    title,         // the title picture with our crest
};

// The order is the rule: the first page that is up is the one on the screen.
template <class Window>
WholePage whole_page(const Window* window, const viewer_hud::Plan& hud) {
    using namespace viewer_shown_page;
    if (classic_view(window)) {
        return WholePage::both_screens;
    }
    if (window->scene.is_shown()) {
        return WholePage::summon;
    }
    if (screens_white(window)) {
        return WholePage::white;
    }
    if (has_whole_system_page(window)) {
        return WholePage::system;
    }
    if (is_trials_page_moving(window) && hud.wide.w > 0) {
        return WholePage::moving_trials;
    }
    // A ready card, or the held picture of a Shop or Fitting Room visit the game still has open. There is no time
    // limit: the hold ends when the game's memory says the visit is over (dev_window_card_owner.hpp).
    const auto* card = menu_view(window).canvas;
    if (card && window->can_draw_card(*card)) {
        return WholePage::card;
    }
    if (shows_widescreen(window) && window->title_crest.shown) {
        return WholePage::title;
    }
    return WholePage::none;
}

// The clan page is a layer of its own over these.
inline bool can_have_clan_page(WholePage page) {
    return page == WholePage::summon || page == WholePage::system || page == WholePage::moving_trials ||
           page == WholePage::card;
}

} // namespace viewer_whole_page
