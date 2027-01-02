#pragma once
// The shop's Fitting Room: the page of the units, the items of one unit, the list with what each item would change,
// Item Info and the jobs table. State follows the game picture by picture, decides which page is shown and draws it
// from the DS screens. Called by the window (dev_window_sdl.cpp, dev_window_win32.cpp).
#include "dev_fitting_buttons.hpp"
#include "dev_fitting_list_page.hpp"
#include "dev_fitting_on_screen.hpp"
#include "dev_fitting_roster_page.hpp"
#include "dev_fitting_slots.hpp"
#include "dev_fitting_slots_page.hpp"
#include "dev_fitting_with_jobs.hpp"
#include "dev_item_cards.hpp"
#include "dev_item_description.hpp"
#include "dev_item_text_wait.hpp"
#include "dev_list_with_jobs.hpp"
#include "dev_page_dissolve.hpp"
#include "dev_page_resume.hpp"
#include "dev_page_under_message.hpp"

namespace viewer_fitting_cards {

enum class Page { none, opening, roster, slots, compare, jobs, info, help };

struct State {
    // How many pictures the last page stays at most while the game's list, or the page of a unit's items, still moves.
    // After that it is drawn as it is, so nothing can stick. The recordings needed 6 and 12.
    static constexpr unsigned max_list_wait = 12;
    static constexpr unsigned max_button_wait = 24;

    bool visible = false;
    viewer_message_layer::ShownByPage messages; // the ones this page draws itself
    Page page = Page::none;
    Canvas canvas;
    Layout hits;

    void reset() {
        visible = false;
        page = Page::none;
        canvas.clear();
        last_page.clear();
        page_behind_help = Page::none;
        original_items = {};
        slot_mark = {};
        page_with_message.clear();
        list_picture.clear();
        paper_with_card.clear();
        paper_with_roster_card.clear();
        hits.pieces.clear();
        money = {};
        description_reader.reset();
        buttons.reset();
        has_unit = false;
        chosen = {};
        list_wait = button_wait = cursor_wait = 0;
        message_wait = {};
        under_message.reset();
        messages.clear();
        page_change.reset();
        list_motion = {};
        paper.clear();
    }

    uint32_t key_at(int x, int y) const { return buttons.key_at(x, y); }

    // Is the player in the Fitting Room? `frame`: the number of this picture, for a state that was saved there.
    bool is_in_room(const uint8_t* ram, const uint32_t* upper, const uint32_t* lower, uint64_t frame) const {
        const bool was_in_room = visible || page_resume::record.is_of(page_resume::Kind::fitting_room, frame);
        return guest_owner(ram, was_in_room, upper, lower);
    }

    // The Shop and the Item List are called with the same arguments; this page needs neither the wide picture nor the
    // colours of the icons seen so far.
    void update(const uint32_t* upper, const uint32_t* lower, const uint32_t*, int, const Tracker& live,
                const viewer_law::Assets& assets, const viewer_shop::IconMemory&, bool owned, const uint8_t* ram,
                const uint32_t* parchment = nullptr, uint64_t frame = 0) {
        page_change.begin_picture(canvas);
        messages.clear();
        if (owned && upper && lower && assets.font.ok()) {
            if (frame) {
                buttons.restore_back(fitting_resume::back, frame);
                restore_memory(frame);
            }
            update_page({upper, lower, live, assets, ram, parchment, frame});
            if (frame) {
                remember_for_save(frame);
            }
            if (frame && visible && page == Page::slots) {
                buttons.remember_back_for_save(fitting_resume::back, frame);
            }
        } else if (visible) {
            reset();
        }
        messages.add(under_message.names());
        if (page_change.end_picture(kind_of_page(), canvas)) {
            hits.pieces.clear();
            buttons.clear();
        }
        const auto& message = under_message.message();
        if (!visible || !message.size) {
            return;
        }
        // "Only one of these items is available for purchase." Nothing behind it can be touched.
        viewer_item_cards::Painter{canvas, hits, &assets}.draw_message(
            lower, viewer_page_under_message::inside_of(message), viewer_item_cards::Page::help, -1, message.size,
            false, false);
        hits.pieces.clear();
        buttons.clear();
        page = Page::help;
    }

private:
    viewer_page_under_message::PageUnderMessage under_message;
    // On the DS the panels of one page slide out and those of the next slide in. Ours stays until the next page is
    // complete and then dissolves into it. Only the way into the room and out of it is the game's own fade.
    viewer_pages::SoftPageChange page_change;

    int kind_of_page() const {
        enum Kind { has_own_motion = viewer_pages::SoftPageChange::own_motion, units, unit_slots, list, item_info };

        switch (page) {
        case Page::help: // a message stands over the page
            return page_behind_help == Page::help ? unit_slots : page_change.current_kind();
        case Page::roster: return units;
        case Page::slots: return unit_slots;
        case Page::compare:
        case Page::jobs: return list;
        case Page::info: return item_info;
        default: return has_own_motion;
        }
    }

    // What the picture says together with what is known from the pictures before.
    struct Room : RoomOnScreen {
        bool shows_list = false;  // the shop's list or its Item Info is up
        bool leaves_list = false; // our card with the jobs table goes back to its size; the game's list has gone
        bool is_unit_known = false;
        bool chooses_slot = false;
        bool chooses_unit = false;
        const Tracker* tracker = nullptr;

        bool has_shop_list() const { return has_list && shows_list; }
    };

    void update_page(GamePicture game) {
        keeps_last_page = false;
        Room room = follow_room(game);
        const DrawData draw{&game.assets};
        monument.read(game.memory());
        prepare_page(game, room, draw);
        if (room.has_shop_list()) {
            game.lower = under_message.follow(game.lower, game.memory(), game.frame);
        } else {
            under_message.reset();
        }
        room.is_list_in_place = is_list_in_place(game.lower, room.total_y);
        if (!room.has_list) {
            text_wait.forget();
        }
        if (room.shows_list || room.leaves_list) {
            list_motion.follow(game.upper, viewer_fitting_room::info_light(game.upper));
        } else {
            list_motion = {};
        }
        if (draw_message(game, room, draw) || keep_rest_of_message(game.lower)) {
            return;
        }
        if (waits_for_list(game.lower, room)) {
            keep_last_page(game.upper, game.lower);
            return;
        }
        if (draw_page(game, room, draw)) {
            finish_page(draw);
        }
    }

    Room follow_room(const GamePicture& game) {
        Room room{read_room(game)};
        const Tracker& live = game.tracker;
        // B with the jobs table open: the game's list goes, and the page of the unit's items is loaded. Our card goes
        // back to its size first, with the list and the unit as they were.
        const bool has_left = !room.is_choosing_item || !room.has_list || !room.is_list_in_place;
        const bool was_in_list = page == Page::compare || page == Page::jobs;
        room.leaves_list = game.ram && room.step != 1 && has_left && !list_picture.empty() && was_in_list &&
                           !list_motion.is_at_rest_without_table();
        room.shows_list = room.is_choosing_item && !room.leaves_list;
        if (room.shows_list) {
            list_item = room.item;
        }
        // The tracker's own flag wants a verified Evasion. The unit and the slot are right without that one number
        // while L or R changes the unit.
        const bool is_read = game.ram ? room.is_about(live) : live.active;
        const bool is_current = is_read && (!room.leaves_list || room.item == list_item);
        if (is_current && (!has_unit || last_unit.version != live.version)) {
            last_unit = live;
            has_unit = true;
        }
        const bool is_last_unit = is_current || is_last_unit_shown(game, room);
        room.is_unit_known = is_last_unit;
        room.tracker = !is_current && is_last_unit ? &last_unit : &live;
        room.chooses_slot = game.ram ? room.step == 2 : room.tracker->step == Step::choose_slot;
        room.chooses_unit = game.ram ? room.step == 0 && !room.shows_list : room.tracker->step == Step::choose_unit;
        return room;
    }

    // The memory does not have the unit in this picture, but it can only be the one from before.
    bool is_last_unit_shown(const GamePicture& game, const Room& room) const {
        if (!has_unit) {
            return false;
        }
        const bool has_jobs_open = !room.unit && room.shows_list;
        const bool is_kept = game.ram && (room.is_about(last_unit) || (has_jobs_open && room.is_item_of(last_unit)));
        const bool is_of_list = room.leaves_list && list_item == static_cast<unsigned>(last_unit.shown.id);
        return is_kept || is_of_list;
    }

    // For a saved state: the party's money, which the DS covers with TOTAL, the slot that was chosen on the page before
    // the list, how far the card of the list has grown beside the jobs table, and the last whole page while a message lies
    // over it or the next page is still on its way.
    struct Memory {
        Money money;
        OriginalItems original_items;
        ChosenSlotMark slot_mark;
        ChosenSlot chosen;
        viewer_list_with_jobs::Motion list_motion;
    };
    static constexpr size_t memory_words = page_resume::words_in<Memory>;

    void remember_for_save(uint64_t frame) const {
        page_resume::Words words = page_resume::to_words(Memory{money, original_items, slot_mark, chosen, list_motion});
        const bool has_whole_page = page_behind_help != Page::none && page_behind_help != Page::opening;
        if (has_whole_page && (page == Page::help || keeps_last_page)) {
            words.push_back(static_cast<uint32_t>(page_behind_help));
            words.insert(words.end(), last_page.begin(), last_page.end());
        }
        page_resume::record.remember(page_resume::Kind::fitting_room, frame, std::move(words));
    }

    void restore_memory(uint64_t frame) {
        const page_resume::Words words = page_resume::record.take(page_resume::Kind::fitting_room, frame);
        constexpr size_t page_pixels = picture_limits::page_width * picture_limits::page_height;
        const bool has_page = words.size() == memory_words + 1 + page_pixels;
        if (words.size() != memory_words && !has_page) {
            return;
        }
        Memory memory;
        page_resume::from_words(words, memory);
        money = memory.money;
        original_items = memory.original_items;
        slot_mark = memory.slot_mark;
        chosen = memory.chosen;
        list_motion = memory.list_motion;
        if (has_page) {
            loaded_page_behind_help = static_cast<Page>(words[memory_words]);
            last_page.assign(words.begin() + memory_words + 1, words.end());
        }
    }

    // Before v0.4.11 a state saved under Help or while changing pages could contain a plain surround.
    // Only follow the uninterrupted margin in from either side. The card can use those colours too.
    void refresh_loaded_margin() {
        Canvas plain;
        viewer_clan::system_paper(nullptr, plain);
        if (!std::equal(plain.begin(), plain.begin() + width, last_page.begin())) {
            return;
        }
        for (size_t row = 0; row < plain.size(); row += width) {
            size_t left = row;
            size_t right = row + width;
            while (left < right && last_page[left] == plain[left]) {
                last_page[left] = paper[left];
                ++left;
            }
            while (right > left && last_page[right - 1] == plain[right - 1]) {
                --right;
                last_page[right] = paper[right];
            }
        }
    }

    void prepare_page(const GamePicture& game, const Room& room, const DrawData& draw) {
        buttons.is_english = draw.language() == dev_game_language::Language::english;
        buttons.left_x = width;
        if (paper_with_card.empty() || paper_language != draw.language()) {
            viewer_clan::system_paper(game.parchment, paper_with_card, draw.language());
            paper = paper_with_card;
            paper_with_roster_card = paper_with_card;
            viewer_clan::shell(paper_with_roster_card, roster_top, roster_bottom);
            viewer_clan::shell(paper_with_card);
            paper_language = draw.language();
        }
        if (game.parchment && loaded_page_behind_help != Page::none && last_page.size() == paper.size()) {
            refresh_loaded_margin();
        }
        if (!visible) {
            visible = true;
            canvas = room.chooses_unit ? paper_with_roster_card : paper_with_card;
            draw_word(canvas, draw, 19, room.chooses_unit ? roster_top + 6 : 23, draw.word(viewer_words::fitting_room),
                      false);
            page = Page::opening;
            if (loaded_page_behind_help == Page::none) {
                remember_page();
            } else { // it is up from the first picture on
                canvas = last_page;
                page = page_behind_help = loaded_page_behind_help;
            }
        }
        loaded_page_behind_help = Page::none;
        clear_touch();
        money.observe(game.lower);
        buttons.remember_pictures(game.lower);
    }

    void clear_touch() {
        hits.pieces.clear();
        buttons.clear();
    }

    // A message box over the page: nothing behind it can be touched. False: there is none.
    bool draw_message(const GamePicture& game, const Room& room, const DrawData& draw) {
        const Rect box = viewer_item_cards::message_box(game.lower);
        const bool has_words = box.w && box.h && viewer_item_cards::has_message_text(game.lower, box);
        const auto prompt = viewer_prompt::find(game.memory());
        const bool is_moving = message_wait.box(prompt, has_words);
        if (!is_moving && !has_words) {
            return false;
        }
        if (!is_moving && room.shows_list && has_item_info(game, room.has_list)) {
            // L opens and closes the jobs table under it, and Up and Down choose another ability.
            draw_item_info(game, room, draw);
            finish_page(draw);
            clear_touch();
        }
        if (room.is_unit_known && room.chooses_slot && !shows_chosen_slot(game, room)) {
            draw_slots_behind_help(game, room, draw);
        }
        canvas = last_page;
        viewer_item_cards::Painter painter{canvas, hits, &game.assets};
        if (is_moving) { // at the size of the game's own box, and as dark
            painter.draw_message(game.lower, prompt.box, viewer_item_cards::Page::help, -1, prompt.scale, true);
            hits.pieces.clear();
        } else {
            painter.draw_message(game.lower, box, viewer_item_cards::Page::help);
        }
        page_with_message = canvas;
        messages.add(prompt.window);
        page = Page::help;
        return true;
    }

    // Is the page of the slots behind the help still right? The cursor also moves, L and R change the unit and X takes
    // an item off, while the help is open.
    bool shows_chosen_slot(const GamePicture& game, const Room& room) const {
        const int slot = viewer_fitting_slots::read_slot_cursor(game.memory());
        const bool is_same = room.unit == chosen.unit && slot == chosen.row &&
                             room.tracker->unit.equipment == chosen.items;
        return page_behind_help == Page::slots && (slot < 0 || is_same);
    }

    // The player went from the list, or from the units, to a unit's items with the help left on, or to another slot
    // under it. The help covers the slots, so what it covers comes from the memory.
    void draw_slots_behind_help(const GamePicture& game, const Room& room, const DrawData& draw) {
        const Tracker& tracker = *room.tracker;
        const int slot = viewer_fitting_slots::read_slot_cursor(game.memory());
        const SlotsPanel panel = game.slots_panel();
        if (!has_edge_of_slots(panel) || waits_for_slots(game, tracker, slot)) {
            return;
        }
        original_items.remember(tracker, panel);
        canvas = paper_with_card;
        draw_covered_slots_page(canvas, draw, tracker, game.memory(), original_items, slot_mark, panel,
                                game.upper, slot,
                                description_reader.get(game.ram, tracker.text.charset, tracker.shown.id), monument);
        buttons.draw_beside_slots(canvas, hits, game.lower, draw, false);
        page = Page::help;
        finish_page(draw);
        clear_touch();
    }

    bool keep_rest_of_message(const uint32_t* lower) {
        if (page_with_message.empty()) {
            return false;
        }
        if (has_rest_of_message(lower)) {
            canvas = page_with_message;
            return true;
        }
        page_with_message.clear();
        return false;
    }

    // Moving rows are never copied: the last page stays until the list, its text or the purchase window stands.
    bool waits_for_list(const uint32_t* lower, const Room& room) {
        if (room.has_shop_list() && !room.is_list_in_place && list_wait < max_list_wait) {
            ++list_wait;
            return true;
        }
        if (!room.has_list || room.is_list_in_place) {
            list_wait = 0;
        }
        if (!room.has_shop_list() || viewer_shop_cards::quantity(lower)) {
            return false;
        }
        if (viewer_shop_cards::quantity_sliding(lower)) {
            return true;
        }
        // The screen writes the text of the next item after it has moved the cursor.
        constexpr int from_total_to_text = 11;
        const uint32_t text = viewer_item_text::letters_key(lower, room.total_y + from_total_to_text,
                                                            viewer_item_text::fitting_room_letter);
        if (text_wait.is_text_behind(room.tracker->shown.id, text)) {
            return true;
        }
        // The purchase window will cover a part of the list: then this one stays.
        list_picture.assign(lower, lower + 256 * 192);
        return false;
    }

    // False: the last page has to stay, or the page is already finished.
    bool draw_page(const GamePicture& game, const Room& room, const DrawData& draw) {
        if (room.shows_list && has_item_info(game, room.has_list)) {
            draw_item_info(game, room, draw);
            return true;
        }
        if (room.has_shop_list()) {
            draw_shop_list(game, room, draw);
            return true;
        }
        if (room.leaves_list) {
            const uint32_t* list = list_picture.data();
            draw_list_beside_jobs(game, room, draw, list, find_total_y(list));
            clear_touch();
            return true;
        }
        if (room.is_unit_known && room.chooses_slot && is_slots_page(game.slots_panel())) {
            return draw_slots_of_unit(game, room, draw);
        }
        const bool has_unit_page = !game.ram || viewer_fitting_room::has_unit_page(game.memory());
        if (room.is_unit_known && room.chooses_unit && has_unit_page) {
            return draw_roster(game, room, draw);
        }
        keep_last_page(game.upper, game.lower);
        return false;
    }

    void draw_shop_list(const GamePicture& game, const Room& room, const DrawData& draw) {
        if (!list_motion.is_at_rest_without_table()) {
            draw_list_beside_jobs(game, room, draw, game.lower, room.total_y);
            return;
        }
        const bool is_buying = viewer_shop_cards::quantity(game.lower);
        const uint32_t* covered_list = nullptr;
        if (is_buying) {
            covered_list = list_picture.empty() ? game.lower : list_picture.data();
        }
        canvas = paper_with_card;
        draw_list_page(canvas, hits, draw,
                       {*room.tracker, room.is_unit_known, slot_of_item(room), game.upper, game.lower, room.total_y,
                        covered_list});
        buttons.draw_beside_list(canvas, draw, !is_buying);
        page = Page::compare;
    }

    void draw_list_beside_jobs(const GamePicture& game, const Room& room, const DrawData& draw, const uint32_t* lower,
                               int total_y) {
        const bool is_buying = viewer_shop_cards::quantity(lower);
        const uint32_t* list = is_buying && !list_picture.empty() ? list_picture.data() : lower;
        const ListShown shown{*room.tracker, room.is_unit_known, slot_of_item(room), game.upper, list, total_y};
        const CardWithJobs card = card_with_jobs(draw);
        ListWithJobs(card, shown, lower).draw();
        buttons.draw_moved_down(canvas, hits, button_rows_down(),
                                [&] { buttons.draw_beside_list(canvas, draw, !is_buying); });
        page = Page::jobs;
    }

    void draw_item_info(const GamePicture& game, const Room& room, const DrawData& draw) {
        const Tracker& last_known = !room.is_unit_known && has_unit ? last_unit : *room.tracker;
        draw_info_page(card_with_jobs(draw),
                       {*room.tracker, last_known, room.is_unit_known, game.upper, game.lower, game.ram});
        buttons.draw_moved_down(canvas, hits, button_rows_down(),
                                [&] { buttons.draw_beside_item_info(canvas, hits, game.lower, draw); });
        page = Page::info;
    }

    CardWithJobs card_with_jobs(const DrawData& draw) {
        return {canvas, hits, draw, list_motion, paper, paper_with_card, list_picture};
    }

    // The page comes in one piece: the last one stays until the buttons stand and the abilities' icons are there, and
    // until the cursor is on the item that the memory has.
    bool waits_for_slots(const GamePicture& game, const Tracker& tracker, int cursor) {
        constexpr unsigned max_cursor_wait = 3;
        const bool is_coming = are_slot_buttons_moving(game.lower, buttons.is_english) ||
                               is_item_sheet_coming(game.upper, cursor, tracker);
        if (is_coming && button_wait < max_button_wait) {
            ++button_wait;
            return true;
        }
        if (!is_coming) {
            button_wait = 0;
        }
        if (viewer_fitting_slots::is_cursor_behind(tracker.unit, cursor, tracker.shown.id) &&
            cursor_wait < max_cursor_wait) {
            ++cursor_wait;
            return true;
        }
        cursor_wait = 0;
        return false;
    }

    bool draw_slots_of_unit(const GamePicture& game, const Room& room, const DrawData& draw) {
        const Tracker& tracker = *room.tracker;
        const SlotsPanel panel = game.slots_panel();
        const int slot = find_slot_cursor(panel);
        if (waits_for_slots(game, tracker, slot)) {
            keep_last_page(game.upper, game.lower);
            return false;
        }
        canvas = paper_with_card;
        draw_slots_page(canvas, hits, draw, tracker, panel, game.upper,
                        description_reader.get(game.ram, tracker.text.charset, tracker.shown.id), monument);
        original_items.remember(tracker, panel);
        slot_mark.remember(panel, slot);
        if (slot >= 0) {
            chosen.unit = room.unit;
            chosen.row = slot;
            chosen.items = tracker.unit.equipment;
            chosen.slot = slot < viewer_fitting_room::equipment_slots ? slot : -1;
        }
        buttons.draw_beside_slots(canvas, hits, game.lower, draw, viewer_fitting_slots::has_item(tracker.unit, slot));
        page = Page::slots;
        return true;
    }

    bool draw_roster(const GamePicture& game, const Room& room, const DrawData& draw) {
        const RosterLight light = read_roster_light(game.upper, game.lower);
        const bool is_dark = !light.upper || !light.lower;
        const uint32_t* lower = is_dark ? nullptr : undimmed_roster(game.lower, light.lower, roster_lower);
        if (is_dark || has_rest_of_message(lower)) {
            keep_last_page(game.upper, game.lower);
            return false;
        }
        const uint32_t* upper = undimmed_roster(game.upper, light.upper, roster_upper);
        chosen.unit = 0;
        chosen.slot = -1;
        const bool is_fading = light.upper != 16 || light.lower != 16;
        if (is_fading) {
            money.observe(lower);
            buttons.remember_pictures(lower);
        }
        canvas = paper_with_roster_card;
        draw_roster_page(canvas, hits, draw, *room.tracker, lower, upper);
        buttons.draw_back(canvas, draw, roster_footer);
        page = Page::roster;
        if (!is_fading) {
            return true;
        }
        draw_money(canvas, draw, money, roster_footer, buttons.left_x);
        remember_page();
        dim_roster_page(canvas, light);
        draw_roster_picture(canvas, game.lower); // the game's picture is already as dark as it should be
        clear_touch();
        return false;
    }

    Buttons buttons;
    Money money;
    viewer_monument::Layouts monument; // the game's own table never changes; reset() keeps it
    viewer_item_description::Reader description_reader;
    Canvas last_page, page_with_message, paper_with_card, paper_with_roster_card, roster_lower, roster_upper;
    Page page_behind_help = Page::none; // what last_page shows; Page::help: a unit's items as the memory has them
    bool keeps_last_page = false; // the next page is not ready, so the last one stays
    Page loaded_page_behind_help = Page::none; // last_page came from a saved state
    OriginalItems original_items;
    ChosenSlotMark slot_mark;
    dev_game_language::Language paper_language = dev_game_language::Language::english;
    Tracker last_unit;
    bool has_unit = false;
    uint32_t list_item = 0; // the item chosen in the shop's list
    viewer_prompt::Waiting message_wait;
    unsigned list_wait = 0; // pictures a moving list was waited for
    viewer_item_text::TextWait text_wait;
    unsigned cursor_wait = 0; // pictures the cursor of the slots was behind the memory
    unsigned button_wait = 0; // pictures the page of the unit's items was waited for
    ChosenSlot chosen;
    Canvas list_picture; // the stock list as it was last seen: it has the picture of the chosen item
    viewer_list_with_jobs::Motion list_motion;
    Canvas paper; // the page's background without the card

    void finish_page(const DrawData& draw) {
        const int money_y = page == Page::roster ? roster_footer : buttons_y + button_rows_down();
        draw_money(canvas, draw, money, money_y, buttons.left_x);
        remember_page();
    }

    void remember_page() {
        last_page = canvas;
        page_behind_help = page;
    }

    // The slot of the unit that the chosen item would go into; -1: not known.
    int slot_of_item(const Room& room) const {
        const Tracker& tracker = *room.tracker;
        const int slot = chosen.unit == room.unit ? chosen.slot : -1;
        if (!room.is_unit_known || slot >= 0 || tracker.was_id <= 0) {
            return slot;
        }
        const auto& equipment = tracker.unit.equipment;
        const auto found = std::find(equipment.begin(), equipment.end(), tracker.was_id);
        return found == equipment.end() ? -1 : static_cast<int>(found - equipment.begin());
    }

    // The card reaches farther down while the jobs table is open.
    int button_rows_down() const { return list_motion.early(0, viewer_item_cards::buttons_rows_down); }

    // As dark as the game's room is now: moving pieces of its pages are never shown.
    void keep_last_page(const uint32_t* upper, const uint32_t* lower) {
        keeps_last_page = true;
        canvas = last_page;
        const int light = viewer_fitting_room::info_level(upper);
        const bool is_bright = light >= 246 || (!light && !viewer_fitting_room::dark(upper));
        // The upper screen also goes dark on its own between two pages. Then ours stays as it is.
        if (!is_bright && is_darker_than(lower, light + 16)) {
            dim_page(canvas, light);
        }
    }
};

} // namespace viewer_fitting_cards
