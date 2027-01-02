#pragma once
// A message of the game that stands over the rows of a list: "I'm sorry, but you haven't enough gil." in the Shop, "Only
// one of these items is available for purchase." in the Fitting Room. The page keeps its rows whole under it.
// Called by dev_shop_card_state.hpp and dev_fitting_cards.hpp. The messages at the top of the screen are found by
// dev_prompt_motion.hpp.
#include "dev_message_layer.hpp"
#include "dev_message_windows.hpp"
#include "dev_page_resume.hpp"

#include <cstdint>
#include <utility>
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
    // What to draw the page from. `frame` is 0 where no state is saved or loaded.
    const uint32_t* follow(const uint32_t* lower, const viewer_shop::Ram& memory, uint64_t frame = 0) {
        if (frame) {
            restore(frame);
        }
        on_screen = in_memory;
        in_memory = find_message_over_rows(memory);
        if (on_screen.size == 0 && in_memory.size == 0) {
            before.assign(lower, lower + screen_pixels);
        } else if (frame && !before.empty()) {
            remember(frame);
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
    static constexpr size_t screen_pixels = 256 * 192;

    // A state saved under a message: the rows are not on the game's screen, and the message is there from the start.
    struct Windows {
        uint32_t frame; // the lower half of the saved picture's number
        MessageWindow on_screen;
        MessageWindow in_memory;
    };

    void remember(uint64_t frame) const {
        page_resume::Words words = page_resume::to_words(Windows{static_cast<uint32_t>(frame), on_screen, in_memory});
        words.insert(words.end(), before.begin(), before.end());
        page_resume::under_message.remember(page_resume::Kind::under_message, frame, std::move(words));
    }

    void restore(uint64_t frame) {
        const page_resume::Words words = page_resume::under_message.take(page_resume::Kind::under_message, frame);
        constexpr size_t window_words = page_resume::words_in<Windows>;
        if (words.size() != window_words + screen_pixels) {
            return;
        }
        Windows windows;
        page_resume::from_words(words, windows);
        // A running game shows the saved picture again, a new one the picture after it.
        in_memory = windows.frame == static_cast<uint32_t>(frame) ? windows.on_screen : windows.in_memory;
        before.assign(words.begin() + window_words, words.end());
    }

    std::vector<uint32_t> before;
    MessageWindow in_memory;
    MessageWindow on_screen;
};

} // namespace viewer_page_under_message
