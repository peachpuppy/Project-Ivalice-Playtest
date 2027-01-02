#pragma once
// The two messages that the Change Jobs page shows itself: the Help of a job and the question before a job change.
// Finds them in game memory and draws them with the game's own letters. Any other message is shown by
// dev_message_layer.hpp.
#include "dev_jobs_drawing.hpp"
#include "dev_message_layer.hpp"
#include "dev_message_text.hpp"
#include "dev_message_windows.hpp"
#include "dev_question_rows.hpp"

#include <algorithm>
#include <vector>

namespace viewer_jobs_cards {

// One question needs a third row here in French and Spanish. This has to be known before its words are on the screen:
// the box opens without them, and must not grow once they appear.
constexpr int question_group = 52;
constexpr int cannot_change_back = 9; // "The unit will not be able to change back to this job ..."

constexpr int rows_of_cannot_change_back(dev_game_language::Language language) {
    return language == dev_game_language::Language::english ? 2 : 3;
}

// other: a message of the game that these pages do not know. The layer over all pages shows it (dev_message_layer.hpp).
// On the DS it lies over the rows that a page reads, so the page keeps its last picture until it is gone.
enum class Overlay { none, help, confirm, other };

// rows: how many rows the words of a question need (draw_question); 0: not known, the usual two are expected.
// whole_height: how high the inside of the game's own box is once it is whole.
// window: its address in memory, for a help or a question.
struct Dialog {
    Overlay kind = Overlay::none;
    bool ready = false;
    int rows = 0;
    int whole_height = 0;
    uint32_t window = 0;
};

// What the game writes into the mode of these windows (dev_message_windows.hpp).
constexpr uint32_t mode_help_stands = 0x1066; // also while it opens
constexpr uint32_t mode_help_closes = 0x1067;
constexpr uint32_t mode_question_opens = 0x66;
constexpr uint32_t mode_question_is_gone = 0x70;

// Is any part of this message window on the screen? What its mode and size say: dev_message_windows.hpp.
inline bool is_message_on_screen(const viewer_shop::Ram& memory, uint32_t window) {
    const uint32_t mode =
        memory.u32(window + viewer_message_windows::mode_offset) & viewer_message_windows::low_bits_of_mode;
    const bool is_in_use =
        mode == viewer_message_windows::window_in_use || mode == viewer_message_windows::help_is_closing;
    return is_in_use && viewer_prompt::scale(memory, window) > 0;
}

// The place of the Help window on the lower screen once it is whole. Nothing outside of it is covered on its way there.
inline Rect help_window(const viewer_shop::Ram& memory, const Dialog& message) {
    if (message.kind != Overlay::help) {
        return {};
    }
    const uint32_t box = message.window + viewer_message_windows::box_offset;
    return {memory.u16(box), memory.u16(box + 2), memory.u16(box + 4), memory.u16(box + 6)};
}

// The page's own Help: a window without answers that does not have the buttons.
inline bool is_help(const viewer_shop::Ram& memory, uint32_t window) {
    const uint32_t mode = memory.u32(window + viewer_message_windows::mode_offset);
    return memory.u8(window + viewer_jobs::answer_count_offset) == 0 &&
           memory.u16(window + viewer_jobs::first_answer_offset) == viewer_jobs::no_line &&
           memory.u16(window + viewer_jobs::second_answer_offset) == viewer_jobs::no_line &&
           (mode == mode_help_stands || mode == mode_help_closes) &&
           window != memory.u32(viewer_jobs::active_window_pointer);
}

inline Dialog read_question(const viewer_shop::Ram& memory, uint32_t window) {
    namespace windows = viewer_message_windows;
    constexpr uint32_t height_offset = windows::box_offset + 6;
    constexpr int borders = 4; // the inside is that much smaller than the window (dev_prompt_motion.hpp)
    Dialog question{Overlay::confirm};
    question.window = window;
    question.ready = memory.u32(window + windows::mode_offset) == viewer_jobs::mode_question_stands &&
                     memory.u32(window + windows::phase_offset) == windows::phase_question &&
                     memory.u32(viewer_jobs::active_window_pointer) == window &&
                     memory.u16(window + viewer_jobs::chosen_answer_offset) < 2;
    question.whole_height = memory.u16(window + height_offset) - borders;
    if (viewer_message::shows(memory, window, question_group, cannot_change_back)) {
        question.rows = rows_of_cannot_change_back(dev_game_language::read(memory.p));
    }
    return question;
}

// A help or a question of these pages. None: the window shows another message.
inline Dialog read_known_message(const viewer_shop::Ram& memory, uint32_t window) {
    namespace windows = viewer_message_windows;
    const uint32_t mode = memory.u32(window + windows::mode_offset);
    if (is_help(memory, window)) {
        const bool is_ready =
            mode == mode_help_stands && memory.u32(window + windows::phase_offset) == windows::phase_message;
        return {Overlay::help, is_ready, 0, 0, window};
    }
    const bool is_question =
        viewer_jobs::is_question_with_two_answers(memory, window) &&
        (mode == mode_question_opens || mode == mode_question_is_gone || mode == viewer_jobs::mode_question_stands);
    return is_question ? read_question(memory, window) : Dialog{};
}

// Goes through all message windows that the game has open.
inline Dialog dialog(const viewer_shop::Ram& memory) {
    namespace windows = viewer_message_windows;
    const auto manager = memory.u32(windows::window_manager_pointer);
    if (manager % 4 || !memory.ok(manager, 4)) {
        return {};
    }
    const bool knows_messages = !viewer_message_layer::do_pages_know_nothing();
    Dialog found;
    bool has_other = false;
    uint32_t previous_window = 0;
    uint32_t window = memory.u32(manager);
    for (unsigned count = 0; window; ++count) {
        if (count >= windows::most_windows || window % 4 || !memory.ok(window, 8) ||
            memory.u32(window) != previous_window) {
            return {};
        }
        if (memory.ok(window, windows::bytes_read) && memory.u32(window + windows::self_offset) == window) {
            const Dialog known = knows_messages ? read_known_message(memory, window) : Dialog{};
            if (known.kind != Overlay::none) {
                found = known;
            } else {
                has_other |= is_message_on_screen(memory, window);
            }
        }
        previous_window = window;
        window = memory.u32(window + windows::next_window_offset);
    }
    return found.kind == Overlay::none && has_other ? Dialog{Overlay::other} : found;
}

// The letters and marks of a help or a question.
inline bool dialog_ink(uint32_t colour) {
    return colour == 0xcfe7df || colour == 0x1c243c || colour == 0xff4d0c || colour == 0xffcf6d || colour == 0xfff7b6 ||
           colour == 0xff8600 || colour == 0xdf4500 || colour == 0xffcf55 || colour == 0xffffa6 || colour == 0x002445 ||
           colour == 0x00456d || colour == 0x00345d;
}

// The question stands at the lower right: every stat, its change, HP and MP stay in sight. It covers the abilities and
// Back. Its last row, the second answer, ends here whatever its height.
constexpr int question_foot = 209;
constexpr int question_width = 219;
constexpr int question_frame = 2;  // above and below the words
constexpr int question_margin = 4; // the least space beside the words
constexpr int question_answers_height = 2 * viewer_question::row_height + 2;
constexpr int usual_question_rows = 2;
constexpr int usual_question_height = question_answers_height + usual_question_rows * viewer_question::row_height + 2;
constexpr int question_top = question_foot - usual_question_height - question_frame;

// The rows of EQUIPMENT beside the question, as unit_page::slot_at places them. `slot_height` is from one to the next.
constexpr int first_slot_top = 51;
constexpr int usual_slot_height = 16;

// The top of the whole box for a question with this many rows of words. A higher box than the usual one covers a slot
// of EQUIPMENT completely or not at all.
constexpr int question_box_top(int rows, int slot_height = usual_slot_height) {
    const int slots_end = first_slot_top + viewer_fitting_room::equipment_slots * slot_height;
    const int extra_rows = std::max(0, rows - usual_question_rows);
    const int top = question_top - extra_rows * viewer_question::row_height;
    if (top >= slots_end || top < first_slot_top) {
        return top;
    }
    return top - (top - first_slot_top) % slot_height;
}

// The words of a question that is wider than our box. `room` is the place above the answers; what it is higher than the
// words is shared out above and below them.
inline void question_words(Canvas& canvas, const uint32_t* lower, const std::vector<viewer_question::Word>& words,
                           const viewer_question::Arrangement& text, Rect room) {
    const int text_y = room.y + (room.h - text.rows * viewer_question::row_height) / 2;
    for (size_t i = 0; i < words.size(); ++i) {
        const int word_y = text_y + text.places[i].row * viewer_question::row_height;
        viewer_shop_cards::ink(lower, canvas, words[i].place, room.x + text.places[i].x, word_y,
                               viewer_question::is_letter);
    }
}

// The question with its two answers. `source` is the inside of the game's own box on the lower screen. While the box
// opens and closes it is smaller, and ours is smaller by as much.
inline int draw_question(Canvas& canvas, Layout& hits, const uint32_t* lower, Rect source, const Dialog& question,
                         int slot_height) {
    const int box_width = std::min(source.w, question_width);
    const int x = 375 - box_width;
    const int answers = std::max(0, source.h - question_answers_height);
    const int answers_y = question_foot - source.h + answers;

    std::vector<viewer_question::Word> words;
    viewer_question::Arrangement text;
    const int first_line = answers % viewer_question::row_height;
    if (source.w > question_width) {
        words = viewer_question::find_words(lower, {source.x, source.y + first_line, source.w, answers - first_line});
        text = viewer_question::arrange(words, box_width * 4 / 5, box_width - 2 * question_margin, usual_question_rows);
    }
    int box_height = source.h + 2 * question_frame;
    const int rows = std::max(question.rows, text.rows);
    if (rows > usual_question_rows) {
        const int whole_height = question_foot + question_frame - question_box_top(rows, slot_height);
        const int whole_source = std::max(source.h, question.whole_height);
        box_height = whole_height * source.h / whole_source;
    }
    const int box_top = question_foot + question_frame - box_height;
    box(canvas, x - 2, box_top, box_width + 4, box_height, 0x123449, 0x75dfd7, 0x247d86);

    if (source.w > question_width) {
        const int margin = words.empty() ? 0 : words.front().place.x - source.x;
        const int text_top = box_top + question_frame + first_line;
        question_words(canvas, lower, words, text, {x + margin, text_top, box_width - margin, answers_y - text_top});
        viewer_shop_cards::ink(lower, canvas, {source.x, source.y + answers, box_width, source.h - answers}, x,
                               answers_y, dialog_ink);
    } else {
        viewer_shop_cards::ink(lower, canvas, source, x, question_foot - source.h, dialog_ink);
    }
    if (question.ready && source.h >= 60) {
        for (int i = 0; i < 2; ++i) {
            const int row = i * viewer_question::row_height;
            hits.map({source.x + 4, source.y + answers + row, box_width - 8, viewer_question::row_height}, x + 4,
                     answers_y + row);
        }
    }
    // For the caller: the room the question needs once it is whole, also while it opens.
    return std::min(box_top, question_box_top(rows, slot_height));
}

// Draws the help or the question and returns the top of its box. Help takes the place of the abilities, below the list.
// On the DS it lies over the first rows of the list.
inline int draw_dialog(Canvas& canvas, Layout& hits, const uint32_t* lower, Rect source, const Dialog& message,
                       int slot_height = usual_slot_height) {
    if (message.kind == Overlay::confirm) {
        return draw_question(canvas, hits, lower, source, message, slot_height);
    }
    constexpr int left = 126;
    constexpr int right = 383;
    constexpr int bottom = 213;
    constexpr int text_bottom = help_button.y - 3;
    const int top = std::min(help_top, text_bottom - source.h - 2);
    const int x = left + (right - left - source.w) / 2;
    const int y = top + 2 + (text_bottom - top - 2 - source.h) / 2;
    box(canvas, left, top, right - left, bottom - top, 0x123449, 0x75dfd7, 0x247d86);
    viewer_shop_cards::ink(lower, canvas, source, x, y, dialog_ink);
    return top;
}

} // namespace viewer_jobs_cards
