#pragma once
// What the game's memory says about the Bazaar: which page is there, how far its parts have come in, what is marked
// and which message windows stand over it. Nothing is drawn here. State::update() in dev_bazaar_cards.hpp asks once
// for each picture.
#include <algorithm>
#include <array>
#include <cstdint>

#include "dev_message_windows.hpp"
#include "dev_page_parts.hpp"
#include "dev_prompt_motion.hpp"
#include "dev_window_page_memory.hpp"

namespace viewer_bazaar {

using viewer_clan::Rect;

enum class Page { none, transition, recipes, materials, question, unknown_message };

// A message window over the page that is not one of the page's two questions: the instructions on a first visit, and
// any other that the game may show.
struct Notice {
    Rect box{};
    int size = 0;        // how far it has opened (dev_prompt_motion.hpp)
    uint32_t window = 0; // its address
};

struct Notices {
    std::array<Notice, 3> all{};
    int count = 0;
};

// How far the game has the parts of the page on their way in or out: 0 is away, `in_place` is where they stand.
struct Slide {
    static constexpr int in_place = viewer_parts::in_place;
    int list = in_place;
    int words = in_place; // the description under the list, and the category above it
    int back = in_place;  // the button "Back"
    bool is_leaving = false;
    int remove = in_place; // the button "Remove", only while it leaves: it goes before the list does

    bool is_still() const { return list == in_place && words == in_place && back == in_place; }
};

struct Reading {
    Page page = Page::none;
    int marked_answer = -1;
    bool takes_buttons = false;
    Rect question_box{};
    int question_size = 0;
    int loot_kinds = 3;
    Notices notices{};
    Slide slide{};
    int slot = -1;                // which of the recipe's kinds of loot the player chooses, from 0; -1: none
    uint32_t question_window = 0; // the address of the question's window
};

// The materials page has two questions: whether to buy, and "Clear selections and return to the shop?". Their windows
// are as wide as their words, and otherwise the same. A wider one would not fit into ours.
inline bool is_question_box(Rect box) {
    return box.h == 56 && box.w >= 100 && box.w <= 199 && box.x + box.w <= 256 && box.y >= 56 && box.y <= 80;
}

// The materials page is there as long as its list is. Its other parts leave the game's list of parts before that.
constexpr uint32_t materials_list_part = 0x0210ba24u;
constexpr uint32_t materials_words_part = 0x0210b2c0u; // the description, with the category above it

// The part with the category's name also knows which of the recipe's kinds of loot that category is.
inline int read_slot_being_filled(const viewer_parts::Ram& ram) {
    constexpr uint32_t slot_in_part = 0x1c9;
    constexpr int max_kinds = 3;
    const viewer_parts::Part words = viewer_parts::find(ram, materials_words_part);
    if (!words.object || !ram.ok(words.object, slot_in_part + 1)) {
        return -1;
    }
    const int slot = ram.u8(words.object + slot_in_part);
    return slot < max_kinds ? slot : -1;
}

constexpr uint32_t back_button_text = 0x4a;
constexpr uint32_t remove_button_text = 0x4b;

inline viewer_parts::Part find_button(const viewer_parts::Ram& ram, uint32_t text) {
    constexpr uint32_t button_part = 0x020deb14u;
    viewer_parts::Part found;
    for (const auto& [object, kind] : viewer_parts::open_parts(ram)) {
        if (kind == button_part && ram.u32(object + 0x7c) == text) {
            found = viewer_parts::part(ram, object);
        }
    }
    return found;
}

inline Slide read_slide(const viewer_parts::Ram& ram, Page page) {
    if (page == Page::transition) {
        return {0, 0, 0, true};
    }

    const int back = find_button(ram, back_button_text).way;
    if (page == Page::recipes) {
        const viewer_parts::Part box = viewer_parts::find(ram, viewer_page_memory::list_box);
        return {box.way, box.way, back, box.closing};
    }
    const viewer_parts::Part list = viewer_parts::find(ram, materials_list_part);
    const bool is_leaving = list.leaving || !list.up;
    const viewer_parts::Part remove = find_button(ram, remove_button_text);
    const int remove_progress = remove.leaving ? remove.way : Slide::in_place;
    return {list.way, viewer_parts::find(ram, materials_words_part).way, back, is_leaving, remove_progress};
}

// Where a part of a page and the list in it keep what we read. The list's rows are an object of their own.
constexpr uint32_t part_state_offset = 0x78;
constexpr uint32_t part_is_moving = 0x100;
constexpr uint32_t part_stands = 7;
constexpr uint32_t part_rows_offset = 8;
constexpr uint32_t rows_kind = 0x020b31e8u;
constexpr uint32_t rows_state_offset = 0x78;
constexpr uint32_t rows_take_buttons = 0x10;

inline Page find_page(const viewer_page_memory::Widgets& parts) {
    namespace page_memory = viewer_page_memory;
    if (parts.has(page_memory::loot_list) && parts.has(materials_list_part)) {
        return Page::materials;
    }
    const bool has_recipes = parts.has(page_memory::list_box) && !parts.has(page_memory::loot_picker) &&
                             !parts.has(page_memory::loot_list);
    return has_recipes ? Page::recipes : Page::transition;
}

// The list answers to the buttons once it stands. The game waits for the words around it as well.
inline bool list_takes_buttons(const viewer_page_memory::Mem& memory, const viewer_page_memory::Widgets& parts,
                               Page page) {
    if (page == Page::transition) {
        return false;
    }
    const uint32_t list_part = page == Page::recipes ? viewer_page_memory::list_box : materials_list_part;
    bool takes_buttons = false;
    for (unsigned i = 0; i < parts.n; ++i) {
        const uint32_t part = parts.obj[i];
        const uint32_t kind = parts.cls[i];
        const uint32_t state = memory.u32(part + part_state_offset);
        const bool is_words = kind == materials_words_part || kind == viewer_page_memory::loot_owner;
        if (is_words && (state & part_is_moving)) {
            return false;
        }
        if (kind == list_part && state == part_stands) {
            const uint32_t rows = memory.u32(part + part_rows_offset);
            takes_buttons |= memory.u32(rows) == rows_kind &&
                             (memory.u32(rows + rows_state_offset) & rows_take_buttons) != 0;
        }
    }
    return takes_buttons;
}

// Points to the message window that takes the player's buttons.
constexpr uint32_t active_window_pointer = 0x021299f0u;

// Where a question keeps its answers; the rest is in dev_message_windows.hpp.
constexpr uint32_t answer_count_offset = 0x318;
constexpr uint32_t marked_answer_offset = 0x31c;

// The modes that the windows of the page's two questions were seen in: while one asks, and on its way open and shut.
// The answer sets one bit more.
constexpr uint32_t mode_asks = 0x16;
constexpr std::array<uint32_t, 3> question_modes{mode_asks, 0x06, 0x10};
constexpr uint32_t is_answered = 0x40;

// Whether the window is one of the page's two questions: its size, two different answers, and a mode that we know.
inline bool is_question(const viewer_page_memory::Mem& memory, uint32_t window, Rect box) {
    namespace windows = viewer_message_windows;
    constexpr uint32_t no_answer = 0xffff;
    const uint32_t answers = memory.u32(window + windows::answers_offset);
    const uint32_t first_answer = answers & 0xffff;
    const uint32_t second_answer = answers >> 16;
    const bool has_two_answers = (memory.u32(window + answer_count_offset) & 0xff) == 2 && first_answer != no_answer &&
                                 second_answer != no_answer && first_answer != second_answer;
    const uint32_t mode = memory.u32(window + windows::mode_offset) & ~is_answered;
    const bool is_known_mode = std::find(question_modes.begin(), question_modes.end(), mode) != question_modes.end();
    return is_question_box(box) && has_two_answers && is_known_mode;
}

// A window that is not a question is shown over the page as it is, if it lies on the screen.
inline bool can_be_shown(Rect box) {
    constexpr int smallest_side = viewer_message_windows::smallest_side;
    return box.w >= smallest_side && box.h >= smallest_side && box.x + box.w <= 256 && box.y + box.h <= 192;
}

inline Notice read_message_window(const viewer_page_memory::Mem& memory, uint32_t window) {
    namespace windows = viewer_message_windows;
    const uint32_t corner = memory.u32(window + windows::box_offset);
    const uint32_t sides = memory.u32(window + windows::box_offset + 4);
    const Rect box{int(corner & 0xffff), int(corner >> 16), int(sides & 0xffff), int(sides >> 16)};
    const int size = static_cast<int16_t>(memory.u32(window + windows::size_offset) & 0xffff);
    return {box, std::clamp<int>(size, 0, viewer_prompt::full), window};
}

struct OpenWindows {
    bool is_known = false; // false: the list is being changed, or has a window that the page cannot show
    Notice question{};     // without an address when nothing is asked
    Notices notices{};
};

inline OpenWindows read_open_windows(const viewer_page_memory::Mem& memory, Page page) {
    namespace windows = viewer_message_windows;
    const uint32_t manager = memory.u32(windows::window_manager_pointer);
    if (!memory.ok(manager, 4) || (manager & 3u)) {
        return {};
    }
    OpenWindows open;
    uint32_t previous = 0;
    uint32_t window = memory.u32(manager);
    for (unsigned count = 0; window; ++count) {
        const bool is_in_list = memory.ok(window, 8) && !(window & 3u) && memory.u32(window) == previous;
        if (count >= windows::most_windows || !is_in_list) {
            return {};
        }
        const bool is_message = memory.ok(window, windows::bytes_read) &&
                                memory.u32(window + windows::self_offset) == window;
        if (is_message) {
            const Notice found = read_message_window(memory, window);
            if (page == Page::materials && !open.question.window && is_question(memory, window, found.box)) {
                open.question = found;
            } else if (open.notices.count < int(open.notices.all.size()) && can_be_shown(found.box)) {
                open.notices.all[size_t(open.notices.count++)] = found;
            } else {
                return {};
            }
        }
        previous = window;
        window = memory.u32(window + windows::next_window_offset);
    }
    open.is_known = true;
    return open;
}

// The question counts as the page only while it waits for an answer. Before and after that it opens or closes, and
// nothing can be chosen.
inline Reading read_question(const viewer_page_memory::Mem& memory, const Notice& question) {
    namespace windows = viewer_message_windows;
    const uint32_t window = question.window;
    const int marked_answer = int(memory.u32(window + marked_answer_offset) & 0xffff);
    const bool is_asking = memory.u32(window + windows::mode_offset) == mode_asks &&
                           memory.u32(window + windows::phase_offset) == windows::phase_question &&
                           memory.u32(active_window_pointer) == window && marked_answer < 2;
    Reading result = is_asking ? Reading{Page::question, marked_answer, true} : Reading{Page::transition};
    result.question_box = question.box;
    result.question_size = question.size;
    result.question_window = window;
    return result;
}

inline Reading read_list(const viewer_page_memory::Mem& memory, const viewer_page_memory::Widgets& parts, Page page) {
    Reading result{page, -1, list_takes_buttons(memory, parts, page)};
    result.slide = read_slide({memory.p}, page);
    // The picker takes the player's choice. Without it the page still stands for a picture, but is left.
    const bool is_left = page == Page::materials && !parts.has(viewer_page_memory::loot_picker);
    result.takes_buttons &= !result.slide.is_leaving && !is_left;
    return result;
}

inline Reading read(const uint8_t* ram) {
    const viewer_page_memory::Mem memory{ram};
    viewer_page_memory::Widgets parts;
    if (!viewer_page_memory::read_widgets(memory, parts)) {
        return {};
    }
    const viewer_page_memory::BazaarVisit visit = viewer_page_memory::bazaar_visit(memory, parts);
    if (!visit.open) {
        return {};
    }
    const Page page = find_page(parts);
    const OpenWindows windows = read_open_windows(memory, page);
    if (!windows.is_known) {
        return {Page::unknown_message};
    }

    Reading result = windows.question.window ? read_question(memory, windows.question)
                                             : read_list(memory, parts, page);
    result.loot_kinds = visit.kinds;
    result.notices = windows.notices;
    if (page == Page::materials) {
        result.slot = read_slot_being_filled({ram});
    }
    return result;
}

} // namespace viewer_bazaar
