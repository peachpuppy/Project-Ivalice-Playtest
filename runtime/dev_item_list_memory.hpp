#pragma once
// What the game's memory says about the Item List: whether it is the page on the screens, and which of its two messages
// is open. Called by dev_item_cards.hpp.
#include "dev_unit_pages.hpp"
#include "dev_window_shop.hpp"

#include <cstdint>
#include <cstdlib>

namespace viewer_item_cards {

enum class Page { none, list, jobs, abilities, help, hint, sort };

enum class Owner { unknown, item_list, roster, equipment };

// Whose picture it is, from the parts of the menu's pages that are open (dev_unit_pages.hpp). Opened once, the list
// stays allocated behind the roster and behind every other page, with only 3 in +0x78; it has bit 4 from its first
// picture to its last, but not while Item Info (R) is over it. Change Equipment uses the same list for its
// inventory.
inline Owner menu_owner(const uint8_t* ram) {
    const viewer_shop::Ram memory{ram};
    if (!ram) {
        return Owner::unknown;
    }
    namespace pages = viewer_unit_pages;
    const auto parts = pages::read(memory);
    if (parts.ok) {
        // The button line changes from the equipment's (0x20) to the menu's (0x23) on the way back. The list stays
        // drawn and active during its first-use hint and sort question even though its selection loses focus.
        const bool menu = memory.u32(0x021326d4) == 0 && parts.line[pages::page_line] == 0x23;
        if (pages::items(memory, parts).open) {
            return Owner::item_list;
        }
        if (!menu && parts.open(pages::gear_slots)) {
            return Owner::equipment;
        }
        return parts.strange ? Owner::unknown : Owner::roster;
    }
    if (pages::items(memory).open) { // in a battle
        return Owner::item_list;
    }
    // Another menu with the same list: only while it is up.
    const auto list = viewer_parts::find(memory, pages::places[pages::item_list].type);
    return list.up ? Owner::item_list : Owner::unknown;
}

struct ItemDialog {
    Page page = Page::none;
    bool is_settled = false;
    int cursor = -1;
    bool is_known = false;
    bool is_closing = false;
};

// The Item List's own widget, on the standalone page and on Equipment's.
inline bool is_item_list_open(const viewer_shop::Ram& memory) {
    return viewer_parts::has_part(memory, viewer_unit_pages::places[viewer_unit_pages::item_list].type);
}

// The game keeps its message windows in a list, each with a link to the one before and the one after it. These are the
// places inside a window. They were found by comparing recordings of the hint, the question and other messages.
namespace message_window {
constexpr uint32_t manager = 0x021299ec; // points at the first window
constexpr uint32_t with_input = 0x021299f0;
constexpr uint32_t next = 4;
constexpr uint32_t x = 0x10, y = 0x12, box_width = 0x14;
constexpr uint32_t mode = 0x270;
constexpr uint32_t itself = 0x274; // a live window points at itself
constexpr uint32_t phase = 0x288;
constexpr uint32_t answers = 0x318, chosen_answer = 0x31c, first_answer = 0x320, second_answer = 0x322;
constexpr uint32_t is_hint = 0x350, first_text = 0x354;
constexpr uint32_t size = 0x358;
constexpr uint16_t no_text = 0xffff;
} // namespace message_window

// The game sizes a message box to its words, so another language's has another width and height: both boxes stand at
// row 16 in the middle of the screen, over the Item List.
inline bool is_box_in_place(const viewer_shop::Ram& memory, uint32_t window) {
    const int x = memory.u16(window + message_window::x);
    const int box_width = memory.u16(window + message_window::box_width);
    return memory.u16(window + message_window::y) == 16 && std::abs(2 * x + box_width - 256) <= 2;
}

// The question whether to sort the items. Its two answers have places given by the message manager: 3 and 4 at first,
// 12 and 13 after Change Equipment.
inline bool is_sort_question(const viewer_shop::Ram& memory, uint32_t window) {
    const uint32_t mode = memory.u32(window + message_window::mode);
    const uint16_t first_answer = memory.u16(window + message_window::first_answer);
    const uint16_t second_answer = memory.u16(window + message_window::second_answer);
    return (mode == 0x166 || mode == 0x176 || mode == 0x170) && memory.u8(window + message_window::answers) == 2 &&
           first_answer != message_window::no_text && second_answer != message_window::no_text &&
           first_answer != second_answer;
}

// The hint of the first visit.
inline bool is_sort_hint(const viewer_shop::Ram& memory, uint32_t window) {
    const uint32_t mode = memory.u32(window + message_window::mode);
    return (mode == 0x106 || mode == 0x100) && memory.u8(window + message_window::answers) == 0 &&
           memory.u16(window + message_window::first_answer) == message_window::no_text &&
           memory.u16(window + message_window::second_answer) == message_window::no_text &&
           memory.u32(message_window::with_input) != window && memory.u32(window + message_window::is_hint) == 1;
}

inline ItemDialog read_dialog_window(const viewer_shop::Ram& memory, uint32_t window) {
    ItemDialog dialog;
    if (!memory.ok(window, message_window::size) || memory.u32(window + message_window::itself) != window ||
        !is_box_in_place(memory, window)) {
        return dialog;
    }
    const uint32_t mode = memory.u32(window + message_window::mode);
    const uint32_t phase = memory.u32(window + message_window::phase);
    if (is_sort_question(memory, window)) {
        dialog.page = Page::sort;
        const int row = memory.u16(window + message_window::chosen_answer);
        if (phase == 7 && mode == 0x176 && memory.u32(message_window::with_input) == window && row < 2) {
            dialog.is_settled = true;
            dialog.cursor = row;
        }
    } else if (is_sort_hint(memory, window)) {
        dialog.page = Page::hint;
        // Its texts change their places after another menu has used the message manager, and are freed on Back.
        dialog.is_settled =
            phase == 2 && mode == 0x106 && memory.u16(window + message_window::first_text) != message_window::no_text;
    }
    dialog.is_closing = dialog.page != Page::none && phase >= 3 && phase != 7;
    return dialog;
}

// The hint or the question of the Item List. The help of an ability uses the same message box with another mode. The
// window tells which it is before its words are there and until it is gone. The whole list of windows has to be sound,
// with only one of the two in it, before any of it is believed.
inline ItemDialog read_item_dialog(const uint8_t* ram) {
    constexpr unsigned most_windows = 128;
    const viewer_shop::Ram memory{ram};
    const uint32_t manager = memory.u32(message_window::manager);
    if (manager % 4 || !memory.ok(manager, 4)) {
        return {};
    }
    const bool has_item_list = is_item_list_open(memory);
    ItemDialog found;
    uint32_t previous = 0;
    uint32_t window = memory.u32(manager);
    for (unsigned count = 0; window; ++count) {
        if (count >= most_windows || window % 4 || !memory.ok(window, 8) || memory.u32(window) != previous) {
            return {};
        }
        const ItemDialog dialog = has_item_list ? read_dialog_window(memory, window) : ItemDialog{};
        if (dialog.page != Page::none) {
            if (found.page != Page::none) {
                return {};
            }
            found = dialog;
        }
        previous = window;
        window = memory.u32(window + message_window::next);
    }
    found.is_known = true;
    return found;
}

} // namespace viewer_item_cards
