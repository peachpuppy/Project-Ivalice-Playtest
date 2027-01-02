#pragma once
// The Item List of the Unit Menu on our wide page: which of its pages is up, what of the DS screens is kept while the
// game moves or covers it, and the way in and out. The window calls State::update() for every picture of the game.
#include "dev_sort_resume.hpp"
#include "dev_item_list_copies.hpp"
#include "dev_item_list_description.hpp"
#include "dev_item_list_memory.hpp"
#include "dev_item_list_message.hpp"
#include "dev_item_list_on_screen.hpp"
#include "dev_item_list_parts.hpp"
#include "dev_item_list_screen.hpp"
#include "dev_item_list_way_in.hpp"
#include "dev_item_list_with_jobs.hpp"
#include "dev_message_layer.hpp"
#include "dev_page_dissolve.hpp"
#include "dev_page_resume.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

namespace viewer_item_cards {

struct State {
    // What the window reads.
    bool visible = false;
    Canvas canvas;
    viewer_clan::Layout hits;
    bool native_pair = false;          // the page can not be read: both DS screens are shown
    bool hold_previous_parent = false; // the page before this one stays until ours can be drawn
    // The card is up but the game's own list is not in place: it slides in or out below the card. On Back it leaves
    // about twelve pictures before the roster shows, which is when the window asks for the roster's rows; not for the
    // whole visit, each request costs a 3D render.
    bool list_moving = false;
    int slide = 0;  // on Back: how many rows the game's list has gone down, 0 in place
    int coming = 0; // on the way in: how many rows the game's list still has to come up (dev_unit_info_view.hpp)
    viewer_message_layer::ShownByPage messages; // the hint, the question and the help this page draws itself

    // The visit.
    Page page = Page::none;
    bool was_item_list = false; // in the picture before
    bool is_entering = false;
    bool is_dismissed = false;                 // the roster is back, though the list is still there in memory
    viewer_list_with_jobs::Motion list_motion; // of the card with the list, to the page with the jobs and back

    // Copies of the DS screens.
    Canvas list_picture;
    bool has_whole_list = false; // with the description
    int pictured_item = -1;      // whose description it is
    Canvas info_picture;
    Canvas card_under_message; // the card under a prompt that opens before the full card can be drawn
    Canvas bar_picture;        // the bar with the categories, from before the hint's box covered its last rows
    bool is_bar_picture_whole = false; // or the upper rows of the bar were still above the screen
    TitleRow title_row;
    // The rows as they slid in; a hint of two lines covers the first of them before the list is ever clear.
    Canvas rows_on_way_in;

    unsigned pictures_without_page = 0;
    static constexpr unsigned max_pictures_without_page = 36;
    // A battle's list has gone: the page has these pictures for the rest of its way, at the window's 24 rows for each
    // (viewer_unit_info::Presenter::slide_step).
    static constexpr unsigned pictures_to_leave_battle = 9;
    static constexpr int whole_way_down = 169; // rows of the lower screen from the list's place to below the screen
    // Pictures in a row for which the game's Item List was up but could not be read. The game follows the player all
    // the time, so an old picture is never kept for long: after `max_unread_pictures` of them both DS screens are shown
    // until the page can be read again. The longest way of the game's own, from a page to another, takes less.
    unsigned unread_pictures = 0;
    static constexpr unsigned max_unread_pictures = 45;
    viewer_prompt::Waiting waiting_words; // a full message box whose words are still missing

    // The part of the page that R changes: the words of the item, its abilities, or neither while the game changes from
    // the one to the other. With the jobs table open it is the panel beside it: the list or the abilities. A change
    // between them dissolves (dev_page_dissolve.hpp). L has its own motion.
    enum class Half { none, words, empty, abilities, list_beside_jobs, abilities_beside_jobs };
    Half shown_half = Half::none;
    viewer_pages::Dissolve dissolve;
    // While two halves share the picture: the finished page, which is all that follow_game() knows.
    Canvas beside_canvas;

    // Sort covers rows that the window cannot read from the restored screen. Keep the selected
    // item and the last complete, undimmed list. The game still supplies the question and cursor.
    static constexpr std::size_t sort_list_words = 1 + ds_pixels;

    std::vector<uint32_t> save_sort_list(const uint8_t* ram) const {
        if (!visible || page != Page::sort || !has_whole_list || list_motion.is_moving() || pictured_item <= 0 ||
            list_picture.size() != ds_pixels || !is_description_in_place(list_picture.data()) ||
            sort_item(ram) != static_cast<uint32_t>(pictured_item)) {
            return {};
        }
        std::vector<uint32_t> words(sort_list_words);
        words.front() = static_cast<uint32_t>(pictured_item);
        std::copy(list_picture.begin(), list_picture.end(), words.begin() + 1);
        return words;
    }

    // Once, just before the first update after loading. A rejected list cannot follow us to another visit.
    bool restore_sort_list(std::vector<uint32_t>& words, const uint8_t* ram, Screen upper) {
        if (words.empty()) {
            return false;
        }
        reset();
        std::vector<uint32_t> saved;
        saved.swap(words);
        if (saved.size() != sort_list_words || !saved.front() || sort_item(ram) != saved.front() ||
            !is_description_in_place(saved.data() + 1)) {
            return false;
        }
        pictured_item = static_cast<int>(saved.front());
        list_picture.assign(saved.begin() + 1, saved.end());
        // The restored upper screen already shows which layout was open behind the question.
        if (upper && viewer_jobs_table::job_palette(upper).light > 0) {
            list_motion = viewer_list_with_jobs::Motion::with_open_table();
        }
        has_whole_list = true;
        return true;
    }

    void reset() {
        visible = false;
        page = Page::none;
        pictures_without_page = 0;
        waiting_words = {};
        hits.pieces.clear();
        list_picture.clear();
        info_picture.clear();
        card_under_message.clear();
        rows_on_way_in.clear();
        bar_picture.clear();
        is_bar_picture_whole = false;
        title_row.show_at_once();
        is_dismissed = false;
        has_whole_list = false;
        pictured_item = -1;
        was_item_list = false;
        is_entering = false;
        hold_previous_parent = false;
        list_moving = false;
        slide = coming = 0;
        unread_pictures = 0;
        native_pair = false;
        list_motion = {};
        shown_half = Half::none;
        dissolve.stop();
    }

    void update(Screen upper, Screen lower, const viewer_shop::Tracker& shop, const viewer_law::Assets* assets,
                Screen parchment = nullptr, bool returned_to_roster = false, const uint8_t* ram = nullptr,
                uint64_t frame = 0) {
        if (frame) {
            sort_resume::prompt.restore(*this, ram, upper, frame);
            restore_list_under_hint(frame);
        }
        if (dissolve.is_running()) {
            canvas.swap(beside_canvas);
        }
        follow_game({upper, lower, shop, assets, parchment, returned_to_roster, ram});
        if (frame) {
            sort_resume::prompt.remember(*this, ram, frame);
            remember_list_under_hint(frame);
        }
        if (!visible) {
            dissolve.stop();
        }
        if (dissolve.is_running()) {
            if (dissolve.draw(canvas, beside_canvas)) {
                hits.pieces.clear();
            }
            canvas.swap(beside_canvas);
        }
    }

    void follow_game(const GamePicture& game) {
        list_moving = false;
        coming = 0;
        native_pair = false;
        messages.clear();
        const Owner owner = menu_owner(game.ram);
        if (!game.upper || !game.lower || game.shop.visit.list || owner == Owner::equipment) {
            reset();
            return;
        }
        const PageOnScreen shown = read_page(game, owner);
        follow_entry(shown.is_item_list(), game.returned_to_roster);
        if (is_roster_back(game, shown)) {
            dismiss(shown.is_item_list());
            return;
        }
        if (is_dismissed && shown.is_item_list() && !shown.has_any_list()) {
            return;
        }
        is_dismissed = false;
        keep_bar(game.lower, shown);
        list_motion.follow(game.upper);
        MessageOnScreen message = read_message(game, shown, visible);
        if (!follow_moving_message(game, shown, message)) {
            return;
        }
        const Page next = choose_page(game.lower, shown, message);
        if (next == Page::none) {
            wait_for_page(game, shown);
        } else {
            show_page(next, game, shown, message);
        }
    }

    // The first hint dims the page while the bar and the panel are still coming.
    void draw_way_in(const GamePicture& game, const WayIn& way_in) {
        const Canvas without_dimming = way_in.is_dimmed ? undimmed_picture(game.lower) : Canvas{};
        const Screen lower = way_in.is_dimmed ? without_dimming.data() : game.lower;
        viewer_clan::system_paper(game.parchment, canvas, viewer_clan::DrawData{game.assets}.language());
        viewer_clan::shell(canvas);
        Painter painter{canvas, hits, game.assets};
        PageOnWayIn coming_page(painter, lower, way_in, game.shop.item);
        if (is_bar_picture_whole) {
            title_row.next_picture();
            title_row.draw(painter, bar_picture.data());
        } else {
            title_row.wait_for_bar();
        }
        painter.draw_rows(rows_on_way_in.data());
        painter.draw_footer(lower, false);
        coming_page.draw_words(rows_on_way_in);
    }

private:
    // The first hint's box covers the last rows of the bar and the first rows of the list. Before it there was no clear
    // list, so a saved state needs what was seen of them on the way in.
    static constexpr std::size_t bar_pixels = (bar_rest_y + 1) * ds_width;

    void remember_list_under_hint(uint64_t frame) const {
        if (!visible || page != Page::hint || has_whole_list || bar_picture.size() != bar_pixels) {
            return;
        }
        page_resume::Words words{is_bar_picture_whole ? 1u : 0u};
        words.insert(words.end(), bar_picture.begin(), bar_picture.end());
        words.insert(words.end(), rows_on_way_in.begin(), rows_on_way_in.end());
        page_resume::item_list.remember(page_resume::Kind::item_list, frame, std::move(words));
    }

    void restore_list_under_hint(uint64_t frame) {
        const page_resume::Words words = page_resume::item_list.take(page_resume::Kind::item_list, frame);
        constexpr std::size_t without_rows = 1 + bar_pixels;
        if (words.size() != without_rows && words.size() != without_rows + ds_pixels) {
            return;
        }
        reset();
        is_bar_picture_whole = words.front() != 0;
        bar_picture.assign(words.begin() + 1, words.begin() + without_rows);
        rows_on_way_in.assign(words.begin() + without_rows, words.end());
    }

    static uint32_t sort_item(const uint8_t* ram) {
        if (menu_owner(ram) != Owner::item_list) {
            return 0;
        }
        const ItemDialog dialog = read_item_dialog(ram);
        if (!dialog.is_known || dialog.page != Page::sort || !dialog.is_settled) {
            return 0;
        }
        const auto item = viewer_shop::Ram{ram}.u32(viewer_shop::selected_item_addr);
        return item < viewer_shop::item_name_count ? item : 0;
    }

    bool has_abilities_page() const { return page == Page::abilities || page == Page::help; }

    static bool is_message(Page page) { return page == Page::hint || page == Page::sort || page == Page::help; }

    void follow_entry(bool is_item_list, bool returned_to_roster) {
        if (is_item_list && !was_item_list && visible && slide > 0) {
            reset(); // opened again before the page of the last visit had left
        }
        if (is_item_list && !was_item_list && !visible && !is_dismissed) {
            is_entering = true;
        }
        was_item_list = is_item_list;
        if (!is_item_list) {
            is_entering = false;
            hold_previous_parent = false;
        }
        if (is_entering && visible && page != Page::none && !returned_to_roster) {
            is_entering = false;
        }
    }

    // On the way in: how many rows the game's list is under its place, -1 if it is not there.
    int find_rows_below_place(Screen lower, const PageOnScreen& shown) const {
        return shown.is_item_list() && page == Page::none ? find_list_slide(lower) : -1;
    }

    // The parts of the Item List can outlive their screens. A named roster, or its actual bare floor after the old
    // tracker closes, wins even while the Item List is still there in memory.
    bool is_roster_back(const GamePicture& game, const PageOnScreen& shown) const {
        if (shown.owner == Owner::roster) {
            return true;
        }
        if (is_entering) {
            return false;
        }
        const bool has_bare_floor = visible && page != Page::none && !game.shop.active && is_roster_floor(game.lower);
        return game.returned_to_roster || has_bare_floor ||
               (is_roster(game.upper, game.lower) && find_rows_below_place(game.lower, shown) < 0);
    }

    void dismiss(bool is_item_list) {
        const bool had_page = visible || is_dismissed;
        reset();
        was_item_list = is_item_list;
        is_dismissed = had_page && is_item_list;
    }

    void keep_bar(Screen lower, const PageOnScreen& shown) {
        if (!shown.is_item_list() || has_whole_list) {
            return;
        }
        bool is_free_of_box = false;
        const int rim_y = find_bar_rim(lower, &is_free_of_box);
        if (rim_y >= 0 && is_free_of_box) {
            bar_picture = copy_bar(lower, rim_y);
            is_bar_picture_whole = is_bar_whole(rim_y);
        }
    }

    // A message box that opens or closes has the size of the game's. False: the picture is finished with that.
    bool follow_moving_message(const GamePicture& game, const PageOnScreen& shown, MessageOnScreen& message) {
        const bool can_be_help = message.dialog.page == Page::none && message.dialog.is_known && message.window.scale &&
                                 !info_picture.empty() && has_abilities_page() && !shown.has_any_list();
        message.is_help_moving =
            waiting_words.box(can_be_help ? message.window : viewer_prompt::Prompt{}, message.has_words);
        if (!message.is_moving || !visible) {
            if (message.is_help_moving) {
                message.take_size_of_window();
            }
            return true;
        }
        hits.pieces.clear();
        if (!message.window.scale) { // nothing drawn yet, or the last picture of the closing box
            count_unread_picture();
            return false;
        }
        message.take_size_of_window();
        messages.add(message.window.window);
        // Once the list could be read it stays so: a letter of the description on its way in may lie on one of the
        // places that tell the dimming, and the card that is up is dimmed already.
        const bool has_list_under_message = !list_picture.empty() && (page == Page::hint || message.dialog.is_closing);
        if (has_whole_list || has_list_under_message || is_page_dimmed(game.lower)) {
            return true;
        }
        open_message_over_card(game, message);
        return false;
    }

    // The first hint comes before any clear list: its box opens over the card that is up.
    void open_message_over_card(const GamePicture& game, const MessageOnScreen& message) {
        const WayIn way_in = read_way_in(game.lower);
        if ((way_in.is_moving() || !title_row.is_at_full_light()) && !rows_on_way_in.empty()) {
            draw_way_in(game, way_in);
            card_under_message = canvas;
        }
        if (card_under_message.empty()) {
            card_under_message = canvas;
        }
        canvas = card_under_message;
        Painter{canvas, hits, game.assets}.draw_message(game.lower, message.box, message.dialog.page,
                                                        message.dialog.cursor, message.size, true);
        hits.pieces.clear();
    }

    Page choose_page(Screen lower, const PageOnScreen& shown, const MessageOnScreen& message) {
        if (message.is_help_moving) {
            return Page::help;
        }
        if (message.dialog.page != Page::none) {
            return !message.is_moving || visible ? message.dialog.page : Page::none;
        }
        if (!shown.can_have_page) {
            return Page::none;
        }
        if (shown.has_any_list()) {
            return choose_page_with_list(shown, message);
        }
        if (message.box.w && is_help_over_abilities(lower)) {
            return message.has_words ? Page::help : Page::none;
        }
        return shown.has_info ? Page::abilities : Page::none;
    }

    Page choose_page_with_list(const PageOnScreen& shown, const MessageOnScreen& message) const {
        constexpr int highest_hint = 40;
        if (shown.has_dimmed_list) {
            if (!message.has_words || message.dialog.is_known) {
                return Page::none;
            }
            return message.box.h > highest_hint ? Page::sort : Page::hint;
        }
        const bool is_first_page = shown.is_item_list() && page == Page::none;
        if (shown.has_item_above || shown.has_jobs || !list_motion.is_at_rest_without_table() || is_first_page) {
            return shown.has_jobs ? Page::jobs : Page::list;
        }
        return Page::none;
    }

    bool is_help_over_abilities(Screen lower) {
        const bool has_abilities = has_abilities_under_box(lower);
        if (!has_abilities && (info_picture.empty() || !has_abilities_page())) {
            return false;
        }
        if (info_picture.empty()) {
            info_picture.assign(lower, lower + ds_pixels);
        }
        return true;
    }

    // Nothing of this picture can be shown as a page: the list is on its way, or the page that is up stays.
    void wait_for_page(const GamePicture& game, const PageOnScreen& shown) {
        hits.pieces.clear();
        if (!shown.is_item_list()) {
            unsigned pictures_left = max_pictures_without_page;
            if (viewer_unit_pages::is_in_battle({game.ram})) {
                slide = whole_way_down;
                pictures_left = pictures_to_leave_battle;
            }
            if (!visible || ++pictures_without_page > pictures_left) {
                reset();
            }
            return;
        }
        const int rows_below = find_rows_below_place(game.lower, shown);
        if (rows_below >= 0 && (visible || can_cover_button_line(game, rows_below))) {
            show_list_coming_up(game, rows_below);
        }
        if (is_entering && !visible) {
            hold_previous_parent = true;
        }
        list_moving = visible;
        pictures_without_page = 0;
        follow_way_out(game);
        if (rows_below > 0) {
            unread_pictures = 0; // it is seen moving
        } else {
            count_unread_picture();
        }
    }

    // The line "L R Item Info" comes in as well, at the bottom of the screen. Over a battle the first pictures still have
    // it in them (viewer_unit_info::Presenter::slide_over_field), so our page waits until it is high enough to hide it.
    static bool can_cover_button_line(const GamePicture& game, int rows_below) {
        constexpr int highest = 150; // rows below its place: the page's rim is then above the line's first row, 173
        return rows_below <= highest || !viewer_unit_pages::is_in_battle({game.ram});
    }

    // The page before and the game's list are both moving. The page before stays until the list has a rim. Our card
    // then comes up with it, its rows on their final places: each can be read before the card has brought it in.
    void show_list_coming_up(const GamePicture& game, int rows_below) {
        list_picture = copy_rows_coming_up(game.lower, rows_below);
        rows_on_way_in = list_picture;
        draw_way_in(game, read_way_in(game.lower));
        coming = rows_below;
        visible = true;
        hits.pieces.clear();
        hold_previous_parent = false;
    }

    void follow_way_out(const GamePicture& game) {
        if (!visible) {
            return;
        }
        const viewer_shop::Ram memory{game.ram};
        const auto item_list = viewer_unit_pages::items(memory);
        const bool is_battle = viewer_unit_pages::is_in_battle(memory);
        // B can come before the page stands. Only a battle's list says then that it goes: the menu's parts look the same
        // on the way in.
        const bool has_list_page = has_whole_list && (page == Page::list || page == Page::jobs);
        const bool can_go = has_list_page || (is_battle && (page == Page::none || page == Page::list));
        // Only on the way back. For Item Info the game's list goes as well, ours stays beside it.
        if (can_go && (!item_list.open || item_list.leaving)) {
            const int rows = find_list_slide(game.lower);
            // Over the roster the window ends the way when the roster is back (viewer_unit_info::Presenter::update). In
            // a battle nothing says so before the X menu, and the page would stop with its last rows on the screen.
            const bool has_left_screen = is_battle && slide > 0 && rows < 0;
            slide = has_left_screen ? whole_way_down : std::max(slide, rows);
        }
        if (has_whole_list && item_list.changing && list_motion.is_at_rest_without_table()) {
            draw_empty_half(game);
        }
    }

    void count_unread_picture() {
        if (++unread_pictures <= max_unread_pictures) {
            return;
        }
        unread_pictures = max_unread_pictures;
        native_pair = true;
        visible = hold_previous_parent = list_moving = false;
    }

    void show_page(Page next, const GamePicture& game, const PageOnScreen& shown, const MessageOnScreen& message) {
        pictures_without_page = 0;
        unread_pictures = 0;
        slide = 0;
        visible = true;
        page = next;
        hold_previous_parent = false;
        card_under_message.clear();
        if (is_message(page)) {
            messages.add(viewer_prompt::find({game.ram}).window);
        }
        if (show_way_in(game, message)) {
            return;
        }
        keep_page(game, shown, message);
        draw_page(game);
        if (is_message(page)) {
            draw_message(game, shown, message);
        }
        constexpr int full_jobs_light = 246;
        if (page == Page::jobs && shown.jobs_light < full_jobs_light) {
            hits.pieces.clear();
        }
    }

    // The list stands, but the bar or the description is still coming. False: nothing is coming any more.
    bool show_way_in(const GamePicture& game, const MessageOnScreen& message) {
        if (has_whole_list || rows_on_way_in.empty() || (page != Page::list && page != Page::hint)) {
            return false;
        }
        const WayIn way_in = read_way_in(game.lower);
        if (!way_in.is_moving()) {
            return false;
        }
        draw_way_in(game, way_in);
        if (page == Page::hint && message.is_drawn_by_page) {
            Painter{canvas, hits, game.assets}.draw_message(game.lower, message.box, page, message.dialog.cursor,
                                                            message.size, message.is_waiting_for_words());
        }
        hits.pieces.clear();
        return true;
    }

    void keep_page(const GamePicture& game, const PageOnScreen& shown, const MessageOnScreen& message) {
        if (shown.has_list && (page == Page::list || page == Page::jobs)) {
            keep_list(game.lower, game.shop.shown_id);
        }
        const bool keeps_list = message.dialog.is_closing && !list_picture.empty();
        if (page == Page::hint && !has_whole_list && !keeps_list) {
            list_picture = copy_list_under_hint(game.lower, message.box, bar_picture, rows_on_way_in);
        }
        const bool shows_abilities_under_help = page == Page::help && are_abilities_in_sight(game.lower, message.box);
        if (page == Page::abilities || shows_abilities_under_help) {
            info_picture.assign(game.lower, game.lower + ds_pixels);
        }
    }

    void keep_list(Screen lower, int item) {
        const int rows_taller = std::max(0, find_panel_growth(lower));
        rows_on_way_in.clear();
        bar_picture.clear();
        is_bar_picture_whole = false;
        if (is_description_in_place(lower, rows_taller)) {
            list_picture.assign(lower, lower + ds_pixels);
            move_to_english_places(list_picture, rows_taller);
            has_whole_list = true;
        } else { // the description is not there yet: that of the same item stays
            list_picture.resize(ds_pixels);
            std::copy_n(lower, description_top * ds_width, list_picture.begin());
            std::copy(lower + buttons_top * ds_width, lower + ds_pixels, list_picture.begin() + buttons_top * ds_width);
            if (pictured_item != item) {
                clear_description(list_picture);
            }
        }
        pictured_item = item;
    }

    void draw_page(const GamePicture& game) {
        const bool has_table =
            (!list_picture.empty() || has_abilities_page()) && !list_motion.is_at_rest_without_table();
        if (has_table) {
            turn_to(has_abilities_page() ? Half::abilities_beside_jobs : Half::list_beside_jobs);
        } else {
            turn_to(has_abilities_page() ? Half::abilities : Half::words);
        }
        hits.pieces.clear();
        viewer_clan::system_paper(game.parchment, canvas, viewer_clan::DrawData{game.assets}.language());
        if (has_table) {
            title_row.show_at_once(); // that page moves its row by itself
            draw_page_with_table(game);
        } else {
            title_row.next_picture();
            viewer_clan::shell(canvas);
            draw_page_without_table(game);
        }
    }

    Screen shown_list() const { return list_picture.empty() ? nullptr : list_picture.data(); }

    void draw_page_with_table(const GamePicture& game) {
        Painter painter{canvas, hits, game.assets};
        if (has_abilities_page()) {
            painter.draw_info_with_jobs(game.upper, shown_list(), info_picture.data(), game.lower, game.shop.item,
                                        list_motion);
        } else {
            painter.draw_list_with_jobs(game.upper, shown_list(), game.shop.item, list_motion);
        }
    }

    void draw_page_without_table(const GamePicture& game) {
        Painter painter{canvas, hits, game.assets};
        const Screen list = shown_list();
        if (has_abilities_page()) {
            if (list) {
                title_row.draw(painter, list, false);
            }
            painter.draw_chosen_item_or_rows(list, game.shop.item);
            hits.pieces.clear(); // the list is no touch surface on this page
            painter.draw_abilities(info_picture.data(), game.shop.item);
            painter.draw_footer(game.lower, true);
        } else if (list) {
            title_row.draw(painter, list);
            painter.draw_rows(list);
            painter.draw_description(list, game.shop.item);
            painter.draw_footer(list, false);
        } else if (is_message(page)) {
            // On the first visit the hint comes before the first undimmed list. The game has already supplied the
            // chosen item and its name.
            painter.draw_text(21, 24, painter.word(viewer_words::item), true);
            painter.draw_text(28, 62, game.shop.item.name, true);
        }
    }

    void draw_message(const GamePicture& game, const PageOnScreen& shown, const MessageOnScreen& message) {
        Painter painter{canvas, hits, game.assets};
        if (message.is_drawn_by_page) {
            painter.draw_message(game.lower, message.box, page, message.dialog.cursor, message.size,
                                 message.is_waiting_for_words());
        }
        if (page == Page::help) {
            const Painter::HelpButton button = Painter::find_help_button(game.lower);
            painter.map_touch({160, 178, 42, 12}, button.x, 184, button.width, 15);
        } else if (shown.is_item_list() && !message.dialog.is_known) {
            hits.pieces.clear();
        }
        if (message.is_moving || message.is_help_moving) {
            hits.pieces.clear();
        }
    }

    static bool is_beside_jobs(Half half) {
        return half == Half::list_beside_jobs || half == Half::abilities_beside_jobs;
    }

    // Called before the finished page is drawn into the canvas.
    void turn_to(Half half) {
        const bool has_own_motion = is_beside_jobs(half) != is_beside_jobs(shown_half);
        if (half == Half::none || !visible || has_own_motion) {
            dissolve.stop();
        } else if (shown_half != Half::none && shown_half != half) {
            dissolve.start(dissolve.is_running() ? beside_canvas : canvas);
        }
        shown_half = half;
    }

    // R was pressed: what the right half had is on its way out, as on the DS, and the new one can not be read yet.
    void draw_empty_half(const GamePicture& game) {
        turn_to(Half::empty);
        viewer_clan::system_paper(game.parchment, canvas, viewer_clan::DrawData{game.assets}.language());
        viewer_clan::shell(canvas);
        Painter painter{canvas, hits, game.assets};
        title_row.next_picture();
        title_row.draw(painter, list_picture.data(), !has_abilities_page());
        if (has_abilities_page()) {
            painter.draw_chosen_item_or_rows(list_picture.data(), game.shop.item);
        } else {
            painter.draw_rows(list_picture.data());
        }
        painter.draw_footer(list_picture.data(), false);
        hits.pieces.clear();
    }
};

} // namespace viewer_item_cards
