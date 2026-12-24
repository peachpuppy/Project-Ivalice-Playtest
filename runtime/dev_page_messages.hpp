#pragma once
// Which messages of the game do our pages show themselves? Asked by both windows (Windows and Linux) for the layer that
// shows all the others (dev_message_layer.hpp).
//
// Every kind of page has to answer; a unit test goes through all of them. A page that draws messages in its own way
// names them one by one, so that a message it does not know reaches the layer and is never hidden.
#include "dev_last_step.hpp"
#include "dev_message_layer.hpp"
#include "dev_system_transition.hpp"

namespace viewer_page_messages {

using viewer_last_step::Page;
using viewer_message_layer::ShownByPage;

enum class Answer {
    missing, // nobody has thought about this page yet: write its answer below
    none,    // it draws no message of the game
    by_name, // it names those that it draws
    all,     // every message of the game is on it
};

inline Answer answer_of(Page page) {
    switch (page) {
    case Page::none:
    case Page::roster:
    case Page::new_item: // lies over the live scene, where the layer does not come
    case Page::other:
        return Answer::none;

    case Page::clan: // the descriptions, and the messages over a quest's whole text
    case Page::pub:  // the messages over an open quest and the Accept question
    case Page::bazaar:
    case Page::dispatch:
    case Page::shop:
    case Page::fitting:
    case Page::held: // an older picture of one of those two
    case Page::jobs:
    case Page::abilities:
    case Page::equipment:
    case Page::items:
    case Page::unit:
    case Page::unit_view: // the pages of a unit beside each other
    case Page::system:    // of_system_page
        return Answer::by_name;

    // The game's whole lower screen is a part of these pages, with every message on it.
    case Page::house:
    case Page::auction:
    case Page::trials:
        return Answer::all;
    }
    return Answer::missing;
}

// How the rows of the wide picture were made (dev_geometry_set_presented_ui): both with the game's own windows in them.
constexpr int rows_of_the_game = 0;
constexpr int rows_of_the_roster = 2;

// Does the page stand on the game's picture with every window of the game in it? The unit list always does. The pages
// of a unit do for a few pictures, until rows without windows come. A message has its box there and needs no second.
inline bool has_the_games_windows(Page front, int rows) {
    switch (front) {
    case Page::roster:
    case Page::unit:
    case Page::unit_view:
    case Page::jobs:
    case Page::abilities:
    case Page::equipment:
        return rows == rows_of_the_game || rows == rows_of_the_roster;
    default:
        return false;
    }
}

// Laws, Clan Privileges and Config write the description of the chosen row in a panel of their own.
inline ShownByPage descriptions_in(const viewer_shop::Ram& memory) {
    ShownByPage result;
    for (const auto& message : viewer_message_windows::read_message_windows(memory)) {
        if (message.is_description) {
            result.add(message.address);
        }
    }
    return result;
}

// Save, Load, Config, the quick save and the page for a name. The last two draw one question each: whether to load the
// quick save, and whether the name is right. Any other message over them is the layer's.
template <class Window>
ShownByPage of_system_page(const Window& window, const viewer_shop::Ram& memory) {
    using SystemPage = viewer_system_transition::Page;
    ShownByPage result = descriptions_in(memory);
    const auto page = window.system_page;
    if (page == SystemPage::quick_save) {
        result.add(window.quick_save.last.node);
        return result;
    }
    if (page == SystemPage::wide_sheet) {
        result.add(window.name_prompt.question);
        return result;
    }
    result.add(window.system_slots.memory.now.window.address);
    return result;
}

// `front`: the page on the screen. A page behind it may still have a box that closes, so all that are up are asked.
template <class Window>
ShownByPage of_pages(const Window& window, Page front, const viewer_shop::Ram& memory) {
    ShownByPage result;
    if (has_the_games_windows(front, window.frame_presented)) {
        result.add_all();
        return result;
    }
    if (viewer_message_layer::do_pages_know_nothing()) {
        return result;
    }
    if (answer_of(front) == Answer::all) {
        result.add_all();
        return result;
    }
    if (front == Page::system) {
        return of_system_page(window, memory);
    }
    if (front == Page::clan) {
        result.add(descriptions_in(memory));
    }
    const auto add = [&](const auto& page) {
        if (page.visible) {
            result.add(page.messages);
        }
    };
    add(window.jobs_cards);
    add(window.ability_cards);
    add(window.party_equipment);
    add(window.item_cards);
    add(window.selected_unit);
    if (window.selected_unit.holding_parent) { // the last picture stays while the Unit Menu and its description open
        result.add(window.selected_unit.messages);
    }
    add(window.bazaar_cards);
    add(window.dispatch);
    add(window.shop_cards);
    add(window.fitting_cards);
    add(window.pub_cards);
    add(window.clan_transition); // over the whole text of a quest
    return result;
}

} // namespace viewer_page_messages
