#pragma once
// The Pub's quest list and its open quests in 16:9. Both windows (Windows and Linux) call State::update() for each game
// picture and draw State::canvas over the room.
//
// The game goes on handling selection, paging, prices, sorting, acceptance, Back and all timing. While one of these
// pages is open the 16:9 picture is drawn without the game's own pieces (State::bare), and everything the card shows,
// the controls at the bottom included, is read from the DS lower screen.
//
//   dev_pub_memory.hpp       which page is open, from the game's memory
//   dev_pub_noticeboard.hpp  the quest list, with dev_pub_tabs.hpp, dev_pub_quest_note.hpp and
//                            dev_pub_ledger.hpp
//   dev_pub_open_quest.hpp   an open quest
//   dev_pub_messages.hpp     the game's messages over it
//   dev_pub_footers.hpp      the buttons in the lower corners, with dev_pub_back_button.hpp
//   dev_pub_drawing.hpp      colours, boxes, copying pixels
//
// Clan Trials has a card of its own (dev_pub_trials.hpp).
#include "dev_message_layer.hpp"
#include "dev_page_parts.hpp"
#include "dev_pub_memory.hpp"
#include "dev_pub_back_button.hpp"
#include "dev_pub_messages.hpp"
#include "dev_pub_noticeboard.hpp"
#include "dev_pub_open_quest.hpp"
#include "dev_quest_numbers.hpp"

namespace viewer_pub_cards {

enum class Page { none, list, notice, held, moving };

struct State {
    bool visible = false;
    Page page = Page::none;
    Canvas canvas;
    Ledger roster_ledger;
    bool is_question_open = false;
    Note note;
    Tabs tabs;
    uint64_t title_hash = 0; // hash_title in the last picture of an open quest
    int question_step = 0;   // how far the Accept question is open, 0 to question_steps
    Layout hits;
    int row = -1;
    unsigned held_pictures = 0;
    unsigned idle_pictures = 0;
    bool is_visiting = false; // the list card was shown: its quest notices follow in the same style
    // The 16:9 picture is wanted without the game's own pieces. Asked from the moment the Pub's menu and speech have
    // left (is_page_coming), two pictures before the page's first pixel: as long as the request takes. Between two
    // pages the room stays bare for `visit_frames` at most, so nothing else can go missing.
    bool bare = false;
    QuestPage quest = QuestPage::none;
    unsigned pictures_without_page = 0;
    // The game shows the bare room now: memory says that one page has gone and the next has not begun to come in. Never
    // set because nothing was recognised (dev_last_step.hpp counts that as a fault).
    bool between = false;
    // A settled card that is suddenly not recognised keeps its last picture (no stylus targets)
    // for this long, a little longer while game memory says the list or notice is still open. The controller works on
    // the game's page all the time, so the player must not be shown an old one for long: if the page is still open
    // after that, both DS screens are shown until the settled list or notice is recognised again or the page is closed
    // (`native_pair`). A card on its way is limited too (`slide_limit`): if only a part is recognised, such as the
    // footers alone, it would stay "moving" for as long as the page is open. The longest slide recorded takes 9
    // pictures, the two slides from one settled page to the next 16 together. A piece that slid away leaves nothing
    // behind (the room shows, as on the DS). The visit ends after `visit_frames` without any list or notice piece on
    // screen.
    bool native_pair = false;
    static constexpr unsigned short_hold = 6;
    static constexpr unsigned long_hold = 10;
    static constexpr unsigned slide_limit = 30;
    static constexpr unsigned visit_frames = 30;
    unsigned slide_pictures = 0; // pictures on the way since the last settled page
    BackButton back_button; // it looks the same for as long as the game runs, so reset() leaves it alone
    MessagesOverPage over_page;
    viewer_message_layer::ShownByPage messages;                // those this page draws itself, and the Accept question
    viewer_parts::Seen<Board> board;                           // the quest list
    viewer_parts::Seen<NoticeParts> notice;                    // the open quest
    viewer_parts::Seen<bool> quest_parts;                      // has_quest_parts
    viewer_parts::Seen<dev_quest_numbers::ListInView> numbers; // the quests in view

    void reset() {
        board.reset();
        notice.reset();
        quest_parts.reset();
        numbers.reset();
        over_page.reset();
        visible = false;
        is_visiting = false;
        page = Page::none;
        canvas.clear();
        bare = between = false;
        quest = QuestPage::none;
        pictures_without_page = 0;
        roster_ledger.valid = is_question_open = false;
        hits.pieces.clear();
        row = note.row = -1;
        title_hash = 0;
        tabs.forget();
        question_step = 0;
        held_pictures = idle_pictures = slide_pictures = 0;
        native_pair = false;
    }

    // A loaded window has no preceding frame to tell it about the question already on screen.
    void prepare_for_loaded_state(const uint8_t* ram) {
        if (quest_page(ram) != QuestPage::none) {
            over_page.next.read(ram);
        }
    }

    void update(const uint32_t* lower, const uint8_t* ram, const BoardData& data = {}, uint64_t frame = 0) {
        if (!lower) {
            reset();
            return;
        }
        read_memory(ram);
        const uint32_t* page_picture =
            back_button.uncover(over_page.page_under_them(lower, quest != QuestPage::none), frame);
        BoardData page_data = data;
        page_data.list = numbers.now;
        page_data.is_current = board.now.list == QuestList::current;
        page_data.tabs = read_tab_words(ram, board.now);
        page_data.clan_name = dev_clan_name::read({ram});
        follow(page_picture, page_data);
        if (over_page.now.count) {
            show_messages(lower);
        }
        over_page.next.read(ram);
        name_messages();
        const bool is_ours = quest != QuestPage::none || is_page_coming(ram);
        pictures_without_page = visible || native_pair || !is_ours ? 0 : pictures_without_page + 1;
        bare = visible || native_pair || (is_ours && pictures_without_page <= visit_frames);
        between = bare && !visible && !native_pair && !over_page.now.count && !quest_parts.now;
    }

    // Stylus mapping. `covered` is true when the point lies on a drawn card pixel.
    viewer_layout::Point touch(int w, int h, int x, int y, bool& covered) const {
        covered = false;
        if (!visible || x < 0 || y < 0 || x >= w || y >= h || canvas.size() != static_cast<size_t>(width) * height) {
            return {};
        }
        const int card_x = static_cast<int>(int64_t(x) * width / w);
        const int card_y = static_cast<int>(int64_t(y) * height / h);
        covered = canvas[static_cast<size_t>(card_y) * width + card_x] != clear;
        if (!covered) {
            return {};
        }
        return viewer_clan::touch(hits, w, h, x, y);
    }

private:
    void read_memory(const uint8_t* ram) {
        quest = quest_page(ram);
        if (quest == QuestPage::none) {
            native_pair = false;
        }
        board.step(read_board(ram));
        notice.step(find_notice_parts({ram}));
        quest_parts.step(has_quest_parts(ram));
        numbers.step(quest == QuestPage::list ? dev_quest_numbers::read_pub_list({ram})
                                              : dev_quest_numbers::ListInView{});
    }

    // The page waits for as long as the message stands. Only a page that is not recognised under it still runs out.
    void show_messages(const uint32_t* lower) {
        if (visible) {
            slide_pictures = 0;
        } else if (!native_pair && ++slide_pictures < slide_limit) {
            canvas.assign(static_cast<size_t>(width) * height, clear);
            visible = true;
            page = Page::moving;
        } else {
            native_pair = true;
        }
        if (visible) {
            over_page.draw(lower, canvas, hits);
        }
    }

    void name_messages() {
        messages.clear();
        if (!visible || quest == QuestPage::none) {
            return;
        }
        over_page.add_names_to(messages);
        if (page == Page::notice) {
            messages.add(over_page.now.question.address);
            messages.add(over_page.next.question.address);
        }
    }

    // Finds out which page the DS screen shows and draws it.
    void follow(const uint32_t* lower, const BoardData& data) {
        const DsPicture ds{lower};
        if (quest == QuestPage::none && !visible) {
            slide_pictures = 0;
        }
        // Too long on the way, or both DS screens are up: from here on only a settled page counts, no single piece of
        // one.
        const bool settled_only = native_pair || slide_pictures >= slide_limit;
        if (follow_list(ds, data, settled_only) || follow_notice(ds, data.upper, settled_only) ||
            follow_footers(lower, settled_only)) {
            return;
        }
        ++idle_pictures;
        if (visible && !hold_picture()) {
            leave_page(settled_only);
        }
        const bool is_over = idle_pictures > visit_frames || (settled_only && quest == QuestPage::none);
        if (is_visiting && !native_pair && !visible && is_over) {
            end_visit();
        }
    }

    void show(Page new_page) {
        visible = true;
        native_pair = false;
        page = new_page;
        held_pictures = idle_pictures = 0;
        slide_pictures = new_page == Page::moving ? slide_pictures + 1 : 0;
    }

    bool follow_list(const DsPicture& ds, const BoardData& data, bool settled_only) {
        const Board& place = board.now;
        if (quest != QuestPage::list || !place.on || (settled_only && !place.rest)) {
            return false;
        }
        const Offset bar{true, 0, -place.bar_rows_to_go};
        const Offset panel{true, 0, place.panel_rows_to_go};
        const int selected_row = find_selected_row(ds, panel);
        if (selected_row >= 0 || place.rest) {
            row = selected_row;
        }
        if (place.rest) {
            roster_ledger.read(data.upper);
            is_question_open = false;
            title_hash = 0;
        } else {
            read_moving_ledger(data.upper);
        }
        draw_board(ds, canvas, hits, row, bar, panel, data, note, tabs, roster_ledger);
        is_visiting = true;
        show(place.rest ? Page::list : Page::moving);
        return true;
    }

    // The clan sheet stays on the upper screen while the list moves. If it is not there, the last one read counts.
    void read_moving_ledger(const uint32_t* upper) {
        Ledger live;
        live.read(upper);
        if (live.valid) {
            roster_ledger = live;
        }
    }

    // Dispatch lasts longer than a visit: the quest it was opened from comes back without the list. Game memory says it
    // is a quest (QuestPage::notice), so other pages that only look like one stay native.
    bool follow_notice(const DsPicture& ds, const uint32_t* upper, bool settled_only) {
        if (!is_visiting && !native_pair && quest != QuestPage::notice) {
            return false;
        }
        const NoticeParts& place = notice.now;
        // The header alone (after Dispatch) is no quest: its black last row can look the same over a dark room.
        if (is_notice_page(ds) && place.rest()) {
            show_settled_notice(ds, upper);
            return true;
        }
        if (settled_only || place.rest() || !place.shown()) {
            return false;
        }
        is_visiting = true;
        forget_ledger_of_question();
        draw_notice(ds, canvas, hits, place.header, place.text);
        show(Page::moving);
        return true;
    }

    void show_settled_notice(const DsPicture& ds, const uint32_t* upper) {
        is_visiting = true;
        // Turned to another quest: the list comes back with another row, so neither the old row nor its note holds.
        const uint64_t new_title = hash_title(ds);
        if (title_hash && title_hash != new_title) {
            row = note.row = -1;
        }
        title_hash = new_title;

        const Message& question = over_page.now.question;
        const Rect& box = question.box;
        const bool takes_answer = question.size == viewer_prompt::full;
        const Rect touch_box = takes_answer ? Rect{box.x + 1, box.y + 1, box.w - 1, box.h - 1} : Rect{};
        draw_notice(ds, canvas, hits, {true, 0, 0}, {true, 0, 0}, NoticeHeader::quest, touch_box);

        // The box beside it opens and closes in step with the question.
        question_step = question.size * question_steps / viewer_prompt::full;
        if (question_step) {
            Ledger live;
            live.read(upper);
            draw_ledger(live.valid ? live : roster_ledger, canvas, true, 0, question_step);
            is_question_open = true;
            note.row = -1; // the list may be another one afterwards
        } else {
            forget_ledger_of_question();
        }
        show(Page::notice);
    }

    // After an answer the numbers of the clan sheet can be others.
    void forget_ledger_of_question() {
        if (is_question_open) {
            roster_ledger.valid = false;
            is_question_open = false;
        }
    }

    // The footers come in before a page and may leave after it: they are shown on their own, never over a held card.
    // Those of the quest list wait for the board (draw_board): alone they would be there for one picture and go again.
    bool follow_footers(const uint32_t* lower, bool settled_only) {
        if (quest == QuestPage::none || settled_only || (visible && page != Page::moving)) {
            return false;
        }
        canvas.assign(static_cast<size_t>(width) * height, clear);
        hits.pieces.clear();
        if (!draw_footers(lower, canvas, nullptr)) {
            return false;
        }
        if (quest == QuestPage::list) {
            std::fill(canvas.begin(), canvas.end(), clear);
        }
        show(Page::moving);
        return true;
    }

    // A settled page that is not recognised keeps its picture for a moment. False: not this one, or not any longer.
    bool hold_picture() {
        const unsigned longest = quest != QuestPage::none ? long_hold : short_hold;
        if (page == Page::moving || page == Page::none || ++held_pictures > longest) {
            return false;
        }
        // A held picture never forwards a click to a row that may have moved.
        hits.pieces.clear();
        page = Page::held;
        return true;
    }

    void leave_page(bool settled_only) {
        native_pair = quest != QuestPage::none && (page == Page::held || settled_only);
        visible = false;
        canvas.clear();
        hits.pieces.clear();
        page = Page::none;
    }

    void end_visit() {
        is_visiting = false;
        roster_ledger.valid = false;
        is_question_open = false;
        row = note.row = -1;
        tabs.forget();
    }
};

} // namespace viewer_pub_cards
