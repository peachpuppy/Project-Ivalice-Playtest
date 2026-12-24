#pragma once
// Finds a page of ours that hides a window of the game: the game asks a question or says something, and nothing of it
// appears because the page does not know that window. The player then sees a page that takes no buttons.
//
// It only watches and changes nothing on the screen. Both windows (Windows and Linux) call it once for each picture, and
// every test run has its lines in the log: DEV_HIDDEN_WINDOW. The rules need no knowledge of any page. When a window of the
// game has opened completely,
//   1. some of our page must have changed, and
//   2. a word of the window must have come up on our page. The first rule alone let a page pass that made room for the
//      Shop's "you haven't enough gil" but did not write it.
#include "dev_message_windows.hpp"
#include "dev_word_on_page.hpp"

#include <cstdint>
#include <cstdio>
#include <utility>
#include <vector>

namespace viewer_hidden_window {

using viewer_clan::Rect;
using viewer_message_windows::MessageWindow;
using Picture = std::vector<uint32_t>;

// The page may show a window a little later than the game's memory has it.
constexpr int patient_pictures = 8;
// Of the window's own size on the DS. A page may show the words alone, without the box; a unit walking on the spot
// changes far fewer pixels.
constexpr int least_changed_part = 8;

inline int changed_pixels(const Picture& one, const Picture& other) {
    int count = 0;
    for (size_t i = 0; i < one.size(); ++i) {
        count += ((one[i] ^ other[i]) & 0xffffffu) != 0;
    }
    return count;
}

enum class Missing : uint8_t { nothing, window, words };

struct Finding {
    bool is_hidden = false;
    Missing missing = Missing::nothing;
    MessageWindow window;
    int changed = 0; // pixels of our page since the window began to open
};

class Watch {
public:
    void forget() {
        page_before_.clear();
        known_windows_ = 0;
        waited_ = 0;
        is_waiting_for_words_ = false;
    }

    // `page`: the picture of our page that is shown now, or null when no page of ours is up. `lower_screen`: the DS's.
    Finding see(const viewer_shop::Ram& memory, const Picture* page, const uint32_t* lower_screen) {
        if (!page || page->empty()) {
            forget();
            return {};
        }
        const auto windows = viewer_message_windows::read_message_windows(memory);
        const Picture& last_seen = is_waiting_for_words_ ? page_while_waiting_ : page_before_;
        const bool is_first_look = last_seen.size() != page->size();
        if (is_waiting_for_words_ && !is_first_look && windows.size() == known_windows_) {
            page_while_waiting_ = *page;
            return look_for_words(*page, lower_screen);
        }
        if (is_waiting_for_words_ && !is_first_look) {
            remember(page_while_waiting_, known_windows_); // the next window is compared with the page as it is now
        }
        is_waiting_for_words_ = false;
        if (is_first_look && !windows.empty() && newest_of(windows).size == viewer_prompt::full) {
            // The window was open before our page came up. There is nothing to compare with, but its words must be there.
            page_before_.clear();
            wait_for_words({false, Missing::nothing, newest_of(windows)}, *page, windows.size());
            return {};
        }
        if (is_first_look || windows.size() <= known_windows_) {
            remember(*page, windows.size());
            return {};
        }
        const MessageWindow& newest = newest_of(windows);
        if (newest.size < viewer_prompt::full) {
            waited_ = 0;
            return {};
        }
        if (++waited_ < patient_pictures) {
            return {};
        }
        Finding result;
        result.window = newest;
        result.changed = changed_pixels(*page, page_before_);
        result.is_hidden = result.changed * least_changed_part < newest.box.w * newest.box.h;
        if (result.is_hidden) {
            result.missing = Missing::window;
            remember(*page, windows.size());
            return result;
        }
        // Something came up. Whether the words are there is judged once they stand still on the DS screen.
        wait_for_words(result, *page, windows.size());
        return {};
    }

private:
    Picture page_before_; // the last picture before the window that is being judged
    size_t known_windows_ = 0;
    int waited_ = 0;

    bool is_waiting_for_words_ = false;
    Picture page_while_waiting_; // the last one
    Finding judged_;             // the window whose words are awaited
    viewer_word::Word word_;     // the one that is looked for

    void wait_for_words(const Finding& window, const Picture& page, size_t window_count) {
        judged_ = window;
        known_windows_ = window_count;
        waited_ = 0;
        word_ = {};
        page_while_waiting_ = page;
        is_waiting_for_words_ = true;
    }

    // Letters in a colour that dev_word_on_page.hpp does not know give no word, and no judgement.
    Finding look_for_words(const Picture& page, const uint32_t* lower_screen) {
        viewer_word::Word word = viewer_word::widest_of_first_line(lower_screen, judged_.window.box);
        if (word.is_empty() || !(word == word_)) {
            word_ = std::move(word); // the game writes its words letter by letter
            waited_ = 0;
            return {};
        }
        if (++waited_ < patient_pictures) {
            return {};
        }
        Finding result;
        if (!viewer_word::has_come_up(word_, {page_before_, viewer_clan::width}, {page, viewer_clan::width})) {
            result = judged_;
            result.is_hidden = true;
            result.missing = Missing::words;
        }
        remember(page, known_windows_);
        is_waiting_for_words_ = false;
        return result;
    }

    void remember(const Picture& page, size_t window_count) {
        page_before_ = page;
        known_windows_ = window_count;
        waited_ = 0;
    }

    // A window that is still opening, else the last one in the game's list.
    static const MessageWindow& newest_of(const std::vector<MessageWindow>& windows) {
        for (const MessageWindow& window : windows) {
            if (window.size < viewer_prompt::full) {
                return window;
            }
        }
        return windows.back();
    }
};

inline void print(std::FILE* file, const Finding& finding, const char* page_name, uint64_t picture) {
    const Rect& box = finding.window.box;
    const char* missing = finding.missing == Missing::words ? "words" : "window";
    std::fprintf(file, "DEV_HIDDEN_WINDOW page=%s missing=%s box=%d,%d,%d,%d question=%d changed=%d frame=%llu\n",
                 page_name, missing, box.x, box.y, box.w, box.h, finding.window.has_answers ? 1 : 0, finding.changed,
                 static_cast<unsigned long long>(picture));
}

} // namespace viewer_hidden_window
