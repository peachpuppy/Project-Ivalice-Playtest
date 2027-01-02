#pragma once
// What the two DS screens and the game's memory say about the Item List in one picture of the game: which of its pages
// is up, and whether a message box is open over it. Nothing is drawn or remembered here. Called by dev_item_cards.hpp.
#include "dev_item_list_memory.hpp"
#include "dev_item_list_screen.hpp"
#include "dev_item_pages.hpp"
#include "dev_message_layer.hpp"
#include "dev_prompt_motion.hpp"

namespace viewer_item_cards {

// One picture of the game and what goes with it, as the window hands it over.
struct GamePicture {
    Screen upper;
    Screen lower;
    const viewer_shop::Tracker& shop;
    const viewer_law::Assets* assets;
    Screen parchment;
    bool returned_to_roster;
    const uint8_t* ram;
};

struct PageOnScreen {
    Owner owner = Owner::unknown;
    bool has_list = false;        // the list stands, and its art can be copied from this picture
    bool has_dimmed_list = false; // the same under a question or a hint
    bool has_info = false;        // Item Info stands and can be copied
    bool has_item_above = false;  // the page of the chosen item is on the upper screen
    bool has_jobs = false;        // the jobs table is there
    int jobs_light = 0;
    bool can_have_page = false;

    bool is_item_list() const { return owner == Owner::item_list; }

    bool has_any_list() const { return has_list || has_dimmed_list; }
};

// In the Unit Menu the game's memory says which page is up, and the colours only whether this picture of it can be
// copied. Other menus with the same list are not known there: for them the colours have to do.
inline PageOnScreen read_page(const GamePicture& game, Owner owner) {
    PageOnScreen shown;
    shown.owner = owner;
    const uint8_t* const list_memory = shown.is_item_list() ? game.ram : nullptr;
    shown.has_list = viewer_shop::item_list(game.lower) || (list_memory != nullptr && is_list_at_rest(game.lower));
    shown.has_dimmed_list = viewer_shop::item_list_dimmed(game.lower);
    shown.has_info = is_info_in_place(game.lower);
    shown.has_item_above = viewer_shop::item_top(game.upper);
    bool can_have_jobs = true;
    const auto pages = viewer_item_pages::of_item_list(viewer_shop::Ram{list_memory});
    if (pages.is_open) {
        shown.has_list = shown.has_list && pages.list.is_at_rest;
        shown.has_dimmed_list = shown.has_dimmed_list && pages.list.is_up;
        shown.has_info = shown.has_info && pages.info.is_at_rest;
        can_have_jobs = pages.has_jobs_table;
    }
    const bool is_list_known = shown.is_item_list() || game.shop.unit_list;
    if (shown.has_list || is_list_known) {
        shown.jobs_light = job_palette(game.upper).light;
        shown.has_jobs = shown.jobs_light != 0 && can_have_jobs;
    }
    shown.can_have_page = is_list_known || (shown.has_any_list() && (shown.has_item_above || shown.has_jobs));
    return shown;
}

struct MessageOnScreen {
    ItemDialog dialog;            // the hint or the question, as memory has it
    viewer_prompt::Prompt window; // the open window, whichever it is
    Rect box;
    int size = viewer_prompt::full; // how far the game has opened the box
    bool has_words = false;         // in the box as the screen has it, not as memory has it
    bool is_moving = false;         // the hint or the question is not ready to be read
    bool is_help_moving = false;    // the same for the help of an ability
    bool is_drawn_by_page = false;  // or else by the message layer

    bool is_waiting_for_words() const { return (is_moving || is_help_moving) && !has_words; }

    // The box opens and closes at the game's own size.
    void take_size_of_window() {
        size = window.scale;
        box = window.box;
    }
};

inline MessageOnScreen read_message(const GamePicture& game, const PageOnScreen& shown, bool is_page_visible) {
    constexpr int lowest_question = 35; // a lower box is still opening
    MessageOnScreen message;
    message.is_drawn_by_page = !viewer_message_layer::do_pages_know_nothing();
    if (shown.has_dimmed_list || is_page_visible || shown.can_have_page) {
        message.box = message_box(game.lower);
    }
    message.has_words = has_message_text(game.lower, message.box);
    if (shown.is_item_list() && message.is_drawn_by_page) {
        message.dialog = read_item_dialog(game.ram);
        message.window = viewer_prompt::find({game.ram});
    }
    const bool is_question_opening = message.dialog.page == Page::sort && message.box.h < lowest_question;
    message.is_moving =
        message.dialog.page != Page::none && (!message.dialog.is_settled || is_question_opening || !message.has_words);
    return message;
}

// Item Info under a help text: its first line of abilities and the ground of its panel.
inline bool has_abilities_under_box(Screen lower) {
    return has_pixel(lower, {124, 64, 117, 14}, is_letter) &&
           viewer_shop::close_to(pixel_at(lower, 103, 150), 0x3c6dd7, 20);
}

// The help covers the heading of Item Info. The abilities stand below it and can be copied, with the cursor that goes on
// moving between them.
inline bool are_abilities_in_sight(Screen lower, const Rect& help) {
    constexpr int first_ability_y = 64;
    constexpr int help_edge = 2; // the box found by its ground has a rim of two rows
    return help.y + help.h + help_edge <= first_ability_y && is_info_edge_in_place(lower);
}

// Until the game has dimmed its whole page for the first hint, the list can not be read.
inline bool is_page_dimmed(Screen lower) {
    constexpr uint32_t dimmed_ground = 0x142830;
    return viewer_shop::close_to(pixel_at(lower, 196, 150), dimmed_ground) &&
           viewer_shop::close_to(pixel_at(lower, 250, 150), dimmed_ground);
}

} // namespace viewer_item_cards
