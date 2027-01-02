#pragma once
// The Change Jobs page of the 16:9 windows: the unit's page around the game's roster, with the list of jobs, its Help,
// the question before a change, or the animation of the change. Both windows (Windows and Linux) call State::update
// once for each picture; it reads the game's screens and memory and changes nothing in the game.
#include "dev_jobs_accept_card.hpp"
#include "dev_jobs_backdrop.hpp"
#include "dev_jobs_drawing.hpp"
#include "dev_jobs_fade.hpp"
#include "dev_jobs_list.hpp"
#include "dev_jobs_list_place.hpp"
#include "dev_jobs_messages.hpp"
#include "dev_jobs_row_marks.hpp"

#include <algorithm>
#include <array>
#include <cstdio>

namespace viewer_jobs_cards {

// The roster of Unit Info while no card of ours is up: before a card is ready, during a fade, or on a screen between
// two cards. It stands where every Unit Info card has it (viewer_jobs::roster_scene), not stretched over the window, so
// nothing moves when a card comes or goes. Only while the picture shows the roster's own floor. Taps reach the game at
// the same place.
struct PlainRoster {
    Canvas canvas;
    Layout hits;
    bool visible = false;

    void update(bool is_unit_menu, bool is_card_up, const uint32_t* wide, int stride) {
        hits.pieces.clear();
        visible = false;
        if (!is_unit_menu || is_card_up || !wide || stride <= 256 || !viewer_jobs::roster_floor(wide, stride)) {
            return;
        }
        viewer_jobs::roster_scene(canvas, wide, stride);
        hits.map({0, 0, 256, 192}, viewer_jobs::roster_x + (stride - 256) / 2, viewer_jobs::roster_y);
        visible = true;
    }
};

// One picture of the game: its two screens, the lower one also at its 16:9 width, and what is known about the unit.
struct GamePicture {
    const uint32_t* upper;
    const uint32_t* lower;
    const uint32_t* wide; // `stride` columns wide; the DS screen itself if there is none
    int stride;
    const Tracker& tracker;
    const viewer_law::Assets& assets;
    const viewer_shop::IconMemory& icons;
    const uint8_t* ram;

    bool shows_a_unit() const {
        return ram && lower && upper && tracker.active && tracker.unit_menu && tracker.unit.ok && tracker.unit.roster &&
               assets.font.ok() && assets.page_art.ok();
    }
};

struct State : FadingPage {
    // What the job change shows. The windows ask for accept_shown, and the log has a line for each step.
    static constexpr int accept_off = 0;
    static constexpr int accept_shown = 1;
    static constexpr int accept_not_possible = 2;

    Canvas list_pixels; // the list as drawn last, for the pictures in which the game's list comes or goes
    RowMarks row_marks; // the same for every unit, so nothing here forgets them
    viewer_parts::Seen<viewer_jobs_list::Place> list_place; // the game's list, as this picture shows it
    Layout hits;
    viewer_message_layer::ShownByPage messages; // the question and the help this page draws itself
    uint32_t record = 0;                        // the address of the unit in game memory
    int job_of_list = -1;                       // the unit's own job, which has a golden name in the list
    int last_choice = -1;                       // the marked answer of the question: 0 yes, 1 cancel
    bool visible = false;                       // the page is on the screen; if not, the window shows the game's own
    bool can_help = false;
    bool can_back = false;
    bool is_changing_job = false;
    dev_game_language::Language language = dev_game_language::Language::english; // of the card drawn last
    // The page cannot show this job change (dev_jobs_accept_card.hpp): the game's own screens are up until it is over.
    bool is_accept_card_off = false;
    int accept_phase = accept_off;
    // The player left the question with B. Its window closes the same way for every answer, and the mark can stand on
    // Yes, so only the buttons that the game holds as pressed tell that nothing changes.
    bool is_cancelled = false;
    static constexpr uint32_t held_buttons = 0x02125fe4;
    std::array<int, 8> shown_change{}; // the changes beside the numbers on the picture before

    void log_accept(int phase) {
        if (phase == accept_phase) {
            return;
        }
        accept_phase = phase;
        static const char* const names[] = {"off", "page", "none"};
        std::fprintf(stderr, "DEV_JOBS_ACCEPT phase=%s\n", names[phase]);
    }

    void reset() {
        leave_page();
        list_place.reset();
    }

    // Everything but the place of the game's list, which is read on every picture.
    void leave_page() {
        forget_card();
        log_accept(accept_off);
        is_accept_card_off = false;
        shown_change = {};
        is_cancelled = false;
        visible = can_help = can_back = is_changing_job = false;
        last_choice = -1;
        record = 0;
        hits.pieces.clear();
        forget_list();
    }

    void forget_list() { list_pixels.clear(); }

    void update_list_job(int job) {
        if (job != job_of_list) {
            forget_list();
            job_of_list = job;
        }
    }

    uint32_t key_at(int x, int y) const {
        if (!visible) {
            return 0;
        }
        if (can_help && help_button.contains(x, y)) {
            return DEV_BUTTON_Y;
        }
        if (can_back && back_place(language).contains(x, y)) {
            return DEV_BUTTON_B;
        }
        return 0;
    }

    void update(const uint32_t* upper, const uint32_t* lower, const uint32_t* wide, int stride, const Tracker& tracker,
                const viewer_law::Assets& assets, const viewer_shop::IconMemory& icons, const uint8_t* ram) {
        if (!wide || stride < 256) {
            wide = lower;
            stride = 256;
        }
        const GamePicture game{upper, lower, wide, stride, tracker, assets, icons, ram};
        const bool was_visible = visible;
        const auto messages_on_picture = messages;
        hits.pieces.clear();
        visible = can_help = can_back = false;
        messages.clear();
        list_place.step(viewer_jobs_list::read_place({ram}));
        if (!game.shows_a_unit()) {
            leave_page();
            return;
        }
        const Canvas picture_of_last_unit = follow_unit(tracker, was_visible);
        if (tracker.step != viewer_fitting_room::Step::change_job) {
            if (was_visible && is_list_on_its_way_out(tracker)) {
                visible = true;
                // B under Help: its words stay on this picture until its window has closed.
                messages = messages_on_picture;
            } else {
                leave_change_jobs();
            }
            return;
        }
        const Dialog message = dialog(viewer_shop::Ram{ram});
        messages.add(message.window);
        if (message.kind == Overlay::other) {
            visible = was_visible;
            if (!was_visible) {
                forget_card(); // no picture to keep: the game's own two screens until it is gone
            }
            return;
        }
        update_list_job(tracker.unit.job);
        follow_answer(game, message);
        if (is_changing_job) {
            draw_job_change(game);
        } else {
            log_accept(accept_off);
            draw_page(game, message, picture_of_last_unit);
        }
    }

    // Another unit by L or R: returns the picture with the old one's list, if that was on the screen.
    Canvas follow_unit(const Tracker& tracker, bool was_visible) {
        Canvas picture_of_last_unit;
        if (record != tracker.unit.record) {
            if (was_visible && shown_card == Card::list && tracker.step == viewer_fitting_room::Step::change_job) {
                picture_of_last_unit.swap(canvas);
            }
            leave_page();
            record = tracker.unit.record;
        }
        return picture_of_last_unit;
    }

    // B on the list: it still slides out over the Unit Menu. The last picture stays, without places to tap.
    bool is_list_on_its_way_out(const Tracker& tracker) const {
        return tracker.step == viewer_fitting_room::Step::choose_unit && !tracker.set_abilities &&
               list_place.now.is_on_screen;
    }

    void leave_change_jobs() {
        forget_list();
        is_changing_job = false;
        last_choice = -1;
        log_accept(accept_off);
        forget_card();
    }

    // Has the player accepted a job? Then the list is gone until the change is over.
    void follow_answer(const GamePicture& game, const Dialog& message) {
        const auto& page = game.tracker.menu_state;
        const bool has_cursor = page.page == UnitMenuPage::jobs;
        const bool is_standing = list_place.now.is_standing;
        if (page.page == UnitMenuPage::job_confirmation) {
            last_choice = page.choice;
        }
        if (message.kind == Overlay::confirm) {
            follow_question(viewer_shop::Ram{game.ram}, message);
        }
        if ((has_cursor && is_standing) || (is_changing_job && list_place.now.is_on_screen)) {
            is_changing_job = false;
            last_choice = -1;
            is_cancelled = false;
        }
        const bool is_list_gone = message.kind == Overlay::none && !has_cursor && !is_standing;
        const bool has_accepted = last_choice == 0 && !is_cancelled;
        // A saved state can begin inside the animation, with no question before it.
        const bool begins_now = game.tracker.restored_job_change || (has_accepted && !is_changing_job);
        if (is_list_gone && begins_now) {
            is_changing_job = true;
            is_accept_card_off = false;
            shown_change = {};
        }
    }

    void follow_question(const viewer_shop::Ram& memory, const Dialog& question) {
        constexpr uint32_t button_a = 1;
        constexpr uint32_t button_b = 2;
        const uint32_t held = memory.u16(held_buttons);
        if (question.ready && !held) {
            is_cancelled = false; // nothing answered yet
        }
        if ((held & button_b) && !(held & button_a)) {
            is_cancelled = true; // B: the question closes without a change
        }
        // The game's list goes away for the question. It comes back with its highlight on the unit's own job, not
        // on the one that was refused, so no picture of the old list may stand in for it.
        list_pixels.clear();
    }

    // The game's whole animation after Yes, with the unit's page around it.
    void draw_job_change(const GamePicture& game) {
        hits.pieces.clear();
        if (!is_accept_card_off) {
            const auto sheet = accept::from_tracker(game.tracker, game.upper, &shown_change);
            shown_change = sheet.change;
            begin(Card::accept);
            is_accept_card_off = !accept::draw(canvas, DrawData{&game.assets}, sheet, game.upper, game.wide,
                                               game.stride, game.icons, &roster_marks);
        }
        if (is_accept_card_off) {
            log_accept(accept_not_possible);
            forget_card();
            return;
        }
        dissolve();
        visible = true;
        log_accept(accept_shown);
    }

    // The unit's page with the list of jobs, the question or neither.
    void draw_page(const GamePicture& game, const Dialog& message, const Canvas& picture_of_last_unit) {
        const DrawData data{&game.assets};
        const auto sheet = accept::from_tracker(game.tracker, game.upper);
        language = data.language();
        if (game.stride <= 256 || !accept::fits_all(data, sheet, game.upper)) {
            forget_card();
            return;
        }
        const bool is_question = message.kind == Overlay::confirm;
        const bool is_list_live =
            game.tracker.menu_state.page == UnitMenuPage::jobs && list_place.now.is_standing && !is_question;
        // The list can be read only while it stands. For the pictures after that the one drawn last is kept, so it
        // fades and does not go away at once.
        const bool is_list_shown = !is_question && (is_list_live || !list_pixels.empty());
        begin(is_question ? Card::question : is_list_shown ? Card::list : Card::without_list);
        visible = true;
        accept::scene(canvas, game.wide, game.stride, &roster_marks);
        const Rect message_area = message.kind == Overlay::none ? Rect{} : viewer_item_cards::message_box(game.lower);
        const bool covers_skills = is_question || (message.kind == Overlay::help && message_area.w);
        accept::panels(canvas, data, sheet, game.upper, game.icons, covers_skills);
        if (is_list_live) {
            draw_live_list(game, message);
        } else if (!is_question) {
            draw_kept_list();
        }
        draw_message(game, sheet, message, message_area);
        if (!is_question) {
            draw_buttons(game, message, is_list_live);
        }
        if (!is_list_shown && picture_of_last_unit.size() == canvas.size()) {
            fade_list_out(picture_of_last_unit, language);
        }
        dissolve();
    }

    // The cursor also moves while Help is open, so the list is always drawn anew.
    void draw_live_list(const GamePicture& game, const Dialog& message) {
        const auto& page = game.tracker.menu_state;
        const viewer_shop::Ram memory{game.ram};
        const int rows = visible_jobs(page);
        const int first_column = mark_column(dev_game_language::read(game.ram));
        row_marks.follow(game.lower, rows, first_column, help_window(memory, message));
        const auto jobs = viewer_jobs_list::read_jobs(memory, game.tracker.text.charset, page.first, rows);
        const bool takes_touch = message.kind != Overlay::help;
        draw_list(canvas, DrawData{&game.assets}, hits, page, jobs, row_marks, takes_touch);
        list_pixels.resize(list_pixels_count);
        for (int y = 0; y < list_area.h; ++y) {
            const auto* row = canvas.data() + (list_area.y + y) * width + list_area.x;
            std::copy_n(row, list_area.w, list_pixels.data() + list_area.w * y);
        }
    }

    void draw_kept_list() {
        if (list_pixels.size() != list_pixels_count) {
            return;
        }
        for (int y = 0; y < list_area.h; ++y) {
            auto* row = canvas.data() + (list_area.y + y) * width + list_area.x;
            std::copy_n(list_pixels.data() + list_area.w * y, list_area.w, row);
        }
    }

    // The question covers the place of the abilities, so they move up if there is room over it.
    void draw_message(const GamePicture& game, const accept::Sheet& sheet, const Dialog& message, Rect area) {
        const accept::ListPlaces lists = accept::list_places(sheet);
        const int top = area.w ? draw_dialog(canvas, hits, game.lower, area, message, lists.pitch)
                               : question_box_top(message.rows, lists.pitch);
        if (message.kind == Overlay::confirm && lists.question_skills_end() < top) {
            unit_page::skills(canvas, DrawData{&game.assets}, sheet, lists.question_skills, 1, true, lists.pitch, true);
        }
    }

    // Help and Back. After L or R the list loses its cursor two pictures before it goes: until then both buttons stay,
    // but take no taps.
    void draw_buttons(const GamePicture& game, const Dialog& message, bool is_list_live) {
        const bool is_waiting_for_unit = list_place.now.is_standing && game.tracker.unit_wait && !list_pixels.empty();
        if (!is_list_live && !is_waiting_for_unit) {
            return;
        }
        const DrawData data{&game.assets};
        const bool is_help_open = message.kind == Overlay::help;
        help_pill(canvas, data, game.lower, is_help_open);
        back_pill(canvas, data, back_place(language));
        can_help = can_back = is_list_live && (!is_help_open || message.ready);
    }
};

} // namespace viewer_jobs_cards
