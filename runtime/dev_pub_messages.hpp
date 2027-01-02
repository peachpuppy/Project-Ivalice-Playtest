#pragma once
// The game's message windows over an open quest page, also when the Clan Menu shows one (dev_clan_transition.hpp).
#include <array>

#include "dev_message_layer.hpp"
#include "dev_message_windows.hpp"
#include "dev_prompt_motion.hpp"
#include "dev_pub_drawing.hpp"

namespace viewer_pub_cards {

// The game's message windows over an open quest page: "You can dispatch clan members ...", "This quest cannot be
// completed by dispatch.", "You can only accept 15 quests at a time ..." and the others of its Pub text file. Never
// known by their words or colours: the game keeps a list of its open windows with the place, the size (4096: whole) and
// the answers of each. The Accept question has answers and lies on the notice as part of its picture, so it is kept
// apart.
struct Message {
    Rect box{};
    int size = 0;
    uint32_t address = 0;
};

struct Messages {
    std::array<Message, 4> all{};
    int count = 0;
    Message question{}; // the Accept question; size 0: closed

    void read(const uint8_t* ram) {
        count = 0;
        question = {};
        for (const auto& window : viewer_message_windows::read_message_windows({ram})) {
            if (window.has_answers) {
                question = {window.box, window.size, window.address};
            }
            const bool has_room = count < static_cast<int>(all.size());
            if (!window.has_answers && has_room) {
                all[static_cast<size_t>(count++)] = {window.box, window.size, window.address};
            }
        }
    }
};

// Such a window as it stands on the DS lower screen now, whole, in the middle of the 16:9 picture. Its corners are
// round: each row goes from its first to its last pixel of the window's edge.
constexpr int message_x = (width - 256) / 2;
constexpr int message_y = (height - 192) / 2;

inline void draw_message(const uint32_t* lower, Canvas& canvas, Layout& hits, const Message& message) {
    const Rect place = viewer_prompt::grown(message.box, message.size);
    const auto is_edge = [&](int x, int y) {
        const uint32_t pixel = lower[static_cast<size_t>(y) * 256 + x] & 0xffffffu;
        return !pixel || pixel == 0x963c2c || pixel == 0xef6545;
    };
    for (int y = std::max(place.y, 0); y < std::min(place.y + place.h, 192); ++y) {
        int first_x = std::max(place.x, 0);
        int last_x = std::min(place.x + place.w, 256) - 1;
        const int left = first_x;
        const int right = last_x;
        while (first_x < right && first_x < left + 5 && !is_edge(first_x, y)) {
            ++first_x;
        }
        while (last_x > left && last_x > right - 5 && !is_edge(last_x, y)) {
            --last_x;
        }
        if (first_x == left + 5 && last_x == right - 5) {
            continue; // above or below it
        }
        for (int x = first_x; x <= last_x; ++x) {
            picture_limits::set_page_pixel(canvas, x + message_x, y + message_y, picture_limits::ds_pixel(lower, x, y));
        }
    }
    hits.map(place, place.x + message_x, place.y + message_y);
}

// The messages over an open page, and the page as it is without them.
struct MessagesOverPage {
    Messages now;                 // as they are on the DS lower screen now
    Messages next;                // game memory is one picture ahead of that screen
    std::vector<uint32_t> before; // the screen before the messages came
    std::vector<uint32_t> page;   // the one now, without them

    void reset() {
        now = next = Messages{};
        before.clear();
    }

    // The picture to read the page from: what the messages cover is as it was before they came.
    const uint32_t* page_under_them(const uint32_t* lower, bool page_is_open) {
        now = next;
        if (!page_is_open) {
            reset();
            return lower;
        }
        if (!now.count) {
            before.assign(lower, lower + 256 * 192);
            return lower;
        }
        page.assign(lower, lower + 256 * 192);
        if (before.size() != page.size()) {
            return page.data();
        }
        for (int i = 0; i < now.count; ++i) {
            const Rect& box = now.all[static_cast<size_t>(i)].box;
            for (int y = box.y; y < box.y + box.h; ++y) {
                const auto first = before.begin() + y * 256 + box.x;
                std::copy_n(first, box.w, page.begin() + y * 256 + box.x);
            }
        }
        return page.data();
    }

    // The messages drawn here, also one whose box opens with the next picture: the layer over all pages leaves them
    // out.
    void add_names_to(viewer_message_layer::ShownByPage& shown) const {
        for (const Messages* messages : {&now, &next}) {
            for (int i = 0; i < messages->count; ++i) {
                shown.add(messages->all[static_cast<size_t>(i)].address);
            }
        }
    }

    void draw(const uint32_t* lower, Canvas& canvas, Layout& hits) const {
        hits.pieces.clear();
        for (int i = 0; i < now.count; ++i) {
            draw_message(lower, canvas, hits, now.all[static_cast<size_t>(i)]);
        }
    }
};

} // namespace viewer_pub_cards
