#pragma once
// A message of the game that stands over the rows of a list: "I'm sorry, but you haven't enough gil." in the Shop, "Only
// one of these items is available for purchase." in the Fitting Room. The page keeps its rows whole under it.
// Called by dev_shop_card_state.hpp and dev_fitting_cards.hpp. The messages at the top of the screen are found by
// dev_prompt_motion.hpp.
#include "dev_message_layer.hpp"
#include "dev_message_windows.hpp"

#include <cstdint>
#include <vector>

namespace viewer_page_under_message {

using viewer_clan::Rect;
using viewer_message_windows::MessageWindow;

// Size 0: there is none.
inline MessageWindow find_message_over_rows(const viewer_shop::Ram& memory) {
    constexpr int first_row_y = 40;
    for (const MessageWindow& window : viewer_message_windows::read_message_windows(memory)) {
        if (!window.has_answers && window.box.y >= first_row_y) {
            return window;
        }
    }
    return {};
}

// The place of the words: the window without its frame.
inline Rect inside_of(const MessageWindow& window) {
    constexpr int frame = 2;
    return {window.box.x + frame, window.box.y + frame, window.box.w - 2 * frame, window.box.h - 2 * frame};
}

// Keeps the lower screen from before a message. The screens show the memory of one picture before, so a message is on
// the screen from the picture after it appears in memory to the one after it has gone.
class PageUnderMessage {
public:
    // What to draw the page from.
    const uint32_t* follow(const uint32_t* lower, const viewer_shop::Ram& memory) {
        on_screen = in_memory;
        in_memory = find_message_over_rows(memory);
        if (on_screen.size == 0 && in_memory.size == 0) {
            before.assign(lower, lower + 256 * 192);
        }
        return before.empty() ? lower : before.data();
    }
    // Size 0: there is none.
    const MessageWindow& message() const { return on_screen; }
    // What the page tells the layer of messages: it shows this one itself, from the picture in which it opens.
    viewer_message_layer::ShownByPage names() const {
        viewer_message_layer::ShownByPage result;
        result.add(on_screen.address);
        result.add(in_memory.address);
        return result;
    }
    void reset() { *this = {}; }

private:
    std::vector<uint32_t> before;
    MessageWindow in_memory;
    MessageWindow on_screen;
};

} // namespace viewer_page_under_message
