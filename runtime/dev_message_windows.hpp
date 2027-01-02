#pragma once
// The message windows the game has open right now, read from its memory: where each will stand once it is whole, and
// how far it has opened. Used by the Pub's pages (dev_pub_cards.hpp), by the text bar of the Save and Load pages
// (dev_slot_message_bar.hpp) and by the layer over all pages (dev_message_layer.hpp). A window is never recognised by
// its words or colours.
#include "dev_prompt_motion.hpp"
#include "dev_window_clan.hpp"
#include "dev_window_shop.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

// What a window is doing is known from the low four bits of its mode, its phase and its size together. Measured in 1700
// memory pictures, most of them of the English game:
//   - Messages and questions keep the low bits at 6 for as long as the window has any size. In the picture after that
//     they can be 0, with the window gone.
//   - The page's own help (modes 0x1066 and 0x3066) changes to 7 while it closes. Nothing else was seen with a 7.
//   - The phase, a word at +0x288:
//       0  opens; its words come in the picture after this phase
//       1  its letters are being written
//       2  a message that waits for a button; a description (see below); a question for a few pictures before its
//          pointer comes
//       3  one or two pictures between 2 and 4
//       4  most windows while they close; those of Save and Load stay in 2, or in 8, as they were
//       7  a question that takes an answer
//       8  a text that no button ends: Config's help, "Select a slot to save data.", the speech behind the menu of an
//          Auction House
//   - A window without answers and with bit 0x40 is a description of the chosen row, which waits for nothing: a unit's
//     command (0x1066), a law or a clan privilege (0x46), a setting of Config (0x66). Messages that wait for a button
//     do not have the bit (0x006, 0x106). True of all 722 recorded windows without answers.
//   - A speech balloon is a message window without an ordinary box, so the layer over our pages cannot find it. One
//     that waits for a button over a page that does not show it brings both DS screens. The page of a chosen unit
//     shows the farewell of a dismissed one and names it; no other place with such a balloon over a page is known.
//   - A window with bit 0x100 darkens the screen it lies on, in one step, in each picture that shows any of its box.
//     Seen on the Item List's hint (0x106) and sort question (0x166). The windows of Save and Load (0x006 to 0x056)
//     do not have the bit, and the screen behind them stays as it is.
// So a window that is not whole is opening in phase 0 and closing in any other phase. The pages that use this file only
// need its size.
namespace viewer_message_windows {

// Points to the manager of all windows; the manager's first word is the first window of a doubly linked list.
// Known from memory pictures of the English, French and Spanish game taken while windows were open.
constexpr uint32_t window_manager_pointer = 0x021299ec;

// Where a window keeps what we read. The first two words are the window before it and the one after it.
constexpr uint32_t next_window_offset = 0x004;
constexpr uint32_t box_offset = 0x010;    // left, top, width, height, 16 bits each, of the whole window
constexpr uint32_t size_offset = 0x1a8;   // how far it is open; viewer_prompt::full is whole
constexpr uint32_t mode_offset = 0x270;   // see above
constexpr uint32_t self_offset = 0x274;   // a message window points to itself here
constexpr uint32_t phase_offset = 0x288;  // see above
constexpr uint32_t answers_offset = 0x320; // the answers of a question
constexpr uint32_t bytes_read = 0x324;

constexpr uint32_t no_answers = 0xffffffff;
constexpr uint32_t low_bits_of_mode = 15;
constexpr uint32_t mode_darkens_page = 0x100;
constexpr uint32_t mode_describes = 0x40; // in a window without answers
constexpr uint32_t window_in_use = 6;
constexpr uint32_t help_is_closing = 7;
// The phases of a window. Its words come with the first picture after phase 0. A question takes an answer, and has its
// pointer beside one, in phase 7 only.
constexpr uint32_t phase_opening = 0;
constexpr uint32_t phase_message = 2;
constexpr uint32_t phase_question_closing = 4;
constexpr uint32_t phase_question = 7;

constexpr int smallest_side = 16;
constexpr unsigned most_windows = 128; // a longer list is one that is being changed

struct MessageWindow {
    viewer_clan::Rect box{};
    int size = 0; // 1 to viewer_prompt::full
    bool has_answers = false;
    uint32_t phase = phase_opening;
    uint32_t address = 0; // in the game's memory; a page names a window by it
    bool darkens_page = false;
    bool is_description = false;

    bool is_open() const { return size > 0; }
    bool is_whole() const { return size == viewer_prompt::full; }
    bool shows_words() const { return is_whole() && phase != phase_opening; }
    // The game can stand still until the player answers it.
    bool can_wait_for_player() const {
        return is_whole() && !is_description && (phase == phase_message || phase == phase_question);
    }
    bool takes_an_answer() const { return is_whole() && has_answers && phase == phase_question; }
};

inline bool is_on_the_screen(const viewer_clan::Rect& box) {
    return box.x >= 0 && box.y >= 0 && box.x + box.w <= 256 && box.y + box.h <= 192;
}

inline bool is_partly_on_the_screen(const viewer_clan::Rect& box) {
    return box.x < 256 && box.y < 192 && box.x + box.w > 0 && box.y + box.h > 0;
}

// Is there a message window in this place of the list, and is any of it open?
inline bool read_window(const viewer_shop::Ram& memory, uint32_t window, MessageWindow& result) {
    if (!memory.ok(window, bytes_read) || memory.u32(window + self_offset) != window) {
        return false;
    }
    const uint32_t mode = memory.u32(window + mode_offset);
    const uint32_t use = mode & low_bits_of_mode;
    if (use != window_in_use && use != help_is_closing) {
        return false;
    }
    result.address = window;
    result.darkens_page = (mode & mode_darkens_page) != 0;
    const auto side = [&](uint32_t index) { return static_cast<int16_t>(memory.u16(window + box_offset + 2 * index)); };
    result.box = {side(0), side(1), side(2), side(3)};
    const int size = static_cast<int16_t>(memory.u16(window + size_offset));
    result.size = std::clamp(size, 0, viewer_prompt::full);
    result.phase = memory.u32(window + phase_offset);
    result.has_answers = memory.u32(window + answers_offset) != no_answers;
    result.is_description = !result.has_answers && (mode & mode_describes) != 0;
    const bool has_sides = result.box.w >= smallest_side && result.box.h >= smallest_side;
    return result.size > 0 && has_sides && is_partly_on_the_screen(result.box);
}

// Calls take(window) with the address of every window in the game's list. False: the list cannot be trusted, because the
// game is just changing it, and what was taken so far says nothing.
template <class Take>
bool for_each_window(const viewer_shop::Ram& memory, Take take) {
    const uint32_t manager = memory.p ? memory.u32(window_manager_pointer) : 0;
    if (manager == 0 || manager % 4 || !memory.ok(manager, 4)) {
        return false;
    }
    uint32_t previous = 0;
    uint32_t window = memory.u32(manager);
    for (unsigned count = 0; window; ++count) {
        const bool is_readable = count < most_windows && window % 4 == 0 && memory.ok(window, 8);
        if (!is_readable || memory.u32(window) != previous) {
            return false;
        }
        take(window);
        previous = window;
        window = memory.u32(window + next_window_offset);
    }
    return true;
}

// Also those that are on their way: a speech balloon slides in from the side, 24 columns a picture.
// Empty as well when the list cannot be trusted.
inline std::vector<MessageWindow> read_windows_in_sight(const viewer_shop::Ram& memory) {
    std::vector<MessageWindow> result;
    const bool is_sound = for_each_window(memory, [&](uint32_t window) {
        MessageWindow message;
        if (read_window(memory, window, message)) {
            result.push_back(message);
        }
    });
    return is_sound ? result : std::vector<MessageWindow>{};
}

// Those that stand wholly on the DS screen.
inline std::vector<MessageWindow> read_message_windows(const viewer_shop::Ram& memory) {
    std::vector<MessageWindow> result = read_windows_in_sight(memory);
    std::erase_if(result, [](const MessageWindow& window) { return !is_on_the_screen(window.box); });
    return result;
}

// For pages that never have more than one. Two at once give no window rather than the wrong one.
inline MessageWindow only_window(const viewer_shop::Ram& memory) {
    const auto windows = read_message_windows(memory);
    return windows.size() == 1 ? windows.front() : MessageWindow{};
}

} // namespace viewer_message_windows
