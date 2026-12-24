#pragma once
// Shows every message of the game that the page of ours on the screen does not show itself.
//
// A page of ours replaces both DS screens. When the game says or asks something the page does not know, the player
// would see a page that takes no buttons. So this layer lies over every page: it cuts the game's own box out of the DS
// picture and puts it over the page, at its size and in its place on the DS. Both windows (Windows and Linux) call it
// once for each picture, after the pages are drawn. A page that shows a message itself says so (ShownByPage).
#include "dev_message_windows.hpp"
#include "dev_picture_limits.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <vector>

namespace viewer_message_layer {

using viewer_clan::Layout;
using viewer_clan::Rect;
using viewer_message_windows::MessageWindow;
using Picture = std::vector<uint32_t>;

constexpr int ds_width = 256;
constexpr int ds_height = 192;
// Where the DS screen begins when its middle lies on the middle of our page.
constexpr int left_of_ds = (viewer_clan::width - ds_width) / 2;
constexpr int top_of_ds = (viewer_clan::height - ds_height) / 2;

// Cards that lie over the live scene have this where the scene shows.
constexpr uint32_t not_drawn = 0xffffffffu;

// QA only (IVALICE_DEV_NO_PAGE_MESSAGES): every page acts as if it knew no message at all. A test run shows with it that
// this layer alone is enough.
inline bool do_pages_know_nothing() {
    static const bool is_asked_for = std::getenv("IVALICE_DEV_NO_PAGE_MESSAGES") != nullptr;
    return is_asked_for;
}

// What a page tells the layer, anew for each picture. Rules for a page:
//   - Name a message from the first picture in which its box opens to the last one in which it closes.
//   - Name it only when its words are drawn. A message that the page does not know is not named; the layer shows it.
class ShownByPage {
public:
    void clear() { *this = ShownByPage{}; }
    void add(uint32_t window_address) {
        if (window_address) {
            windows_.push_back(window_address);
        }
    }
    void add(const ShownByPage& other) {
        windows_.insert(windows_.end(), other.windows_.begin(), other.windows_.end());
        has_all_ = has_all_ || other.has_all_;
    }
    // Takes the page out of the net. Write the reason beside each use.
    void add_all() { has_all_ = true; }

    bool has(uint32_t window_address) const {
        return has_all_ || std::find(windows_.begin(), windows_.end(), window_address) != windows_.end();
    }

private:
    std::vector<uint32_t> windows_;
    bool has_all_ = false;
};

// One of the two DS screens as it is now.
struct Screen {
    const uint32_t* pixels = nullptr;
    uint32_t at(int x, int y) const { return picture_limits::ds_pixel(pixels, x, y); }
};

// The game draws a box with a black outline, a light line inside it at the left and at the top, and one ground colour.
// The ground is read from the picture, because it differs from page to page and changes while the picture gets dark.
struct Box {
    Rect place{}; // on the DS screen, with a pixel or two around the box; no width: not there
    uint32_t ground = 0;
    uint32_t light = 0;

    bool is_there() const { return place.w > 0; }
    bool is_edge(uint32_t pixel) const { return pixel == 0 || pixel == ground || pixel == light; }
};

constexpr int edge_width = 5; // the most columns from the window's side to the first column of its ground
constexpr int smallest_width = 4;
constexpr int smallest_height = 1;

// The two kinds of box, as the DS shows them undarkened.
constexpr uint32_t teal_ground = 0x247d86;
constexpr uint32_t teal_light = 0x75dfd7;
constexpr uint32_t red_ground = 0x963c2c;
constexpr uint32_t red_light = 0xef6545;

// The columns of the box in one row. The corners are round, so they differ from row to row.
struct Span {
    int first = 0;
    int last = -1;
    bool is_empty() const { return first > last; }
};

inline Span span_in_row(const Screen& screen, const Box& box, int y) {
    const Rect& place = box.place;
    const int edge = std::min(edge_width, place.w / 2);
    Span span{place.x, place.x + place.w - 1};
    const int first_limit = place.x + edge;
    const int last_limit = span.last - edge;
    while (span.first < first_limit && !box.is_edge(screen.at(span.first, y))) {
        ++span.first;
    }
    while (span.last > last_limit && !box.is_edge(screen.at(span.last, y))) {
        --span.last;
    }
    const bool has_edges = box.is_edge(screen.at(span.first, y)) && box.is_edge(screen.at(span.last, y));
    return has_edges ? span : Span{};
}

// The game makes its screens black or white between two of its pages.
inline bool is_blank_at(const Screen& screen, const Rect& box) {
    constexpr uint32_t nearly_white = 0xe0e0e0;
    const uint32_t middle = screen.at(box.x + box.w / 2, box.y + box.h / 2);
    return middle == 0 || (middle & nearly_white) == nearly_white;
}

// A box that stands has its black outline at both sides. The first column and row of its window do not belong to it.
inline Box find_standing_box(const Screen& screen, const Rect& window) {
    const Rect place{window.x + 1, window.y + 1, window.w - 1, window.h - 1};
    const int middle = place.y + place.h / 2;
    const int first_word = place.x + edge_width; // words begin further in than this
    Box box{place, screen.at(first_word, middle), 0};
    bool has_outline_left = false;
    for (int x = first_word; x >= place.x && !has_outline_left; --x) {
        const uint32_t pixel = screen.at(x, middle);
        has_outline_left = pixel == 0;
        if (!has_outline_left && pixel != box.ground) {
            box.light = pixel;
        }
    }
    bool has_outline_right = false;
    for (int x = place.x + place.w - edge_width; x < place.x + place.w; ++x) {
        has_outline_right = has_outline_right || screen.at(x, middle) == 0;
    }
    return box.ground != 0 && has_outline_left && has_outline_right ? box : Box{};
}

// The DS makes a moving box smaller by leaving out pixels, sometimes the whole outline or the light line. But it has no
// words then, so its middle row is all ground. It can stand a pixel or two beside the place that its size says.
inline Box find_moving_box(const Screen& screen, const Rect& grown) {
    constexpr int margin = 1;
    const Rect place = Rect{grown.x - margin, grown.y - margin, grown.w + 2 * margin + 1, grown.h + 2 * margin};
    if (place.x < 0 || place.y < 0 || place.x + place.w > ds_width || place.y + place.h > ds_height) {
        return {};
    }
    const int middle = grown.y + grown.h / 2;
    const uint32_t ground = screen.at(grown.x + grown.w / 2, middle);
    const int edge = std::min(edge_width, grown.w / 2);
    for (int x = grown.x + edge; x < grown.x + grown.w - edge; ++x) {
        if (screen.at(x, middle) != ground) {
            return {};
        }
    }
    const uint32_t light = ground == teal_ground ? teal_light : ground == red_ground ? red_light : ground;
    return ground != 0 ? Box{place, ground, light} : Box{};
}

// Looks for the window's box on one of the DS screens.
inline Box find_box(const Screen& screen, const MessageWindow& window) {
    const Rect grown = viewer_prompt::grown(window.box, window.size);
    if (grown.w < smallest_width || grown.h < smallest_height || !screen.pixels) {
        return {};
    }
    return window.is_whole() ? find_standing_box(screen, grown) : find_moving_box(screen, grown);
}

inline void copy_box(const Screen& screen, const Box& box, Picture& page) {
    for (int y = box.place.y; y < box.place.y + box.place.h; ++y) {
        const Span span = span_in_row(screen, box, y);
        if (span.is_empty()) {
            continue;
        }
        const int row = (y + top_of_ds) * viewer_clan::width;
        for (int x = span.first; x <= span.last; ++x) {
            page[static_cast<size_t>(row + x + left_of_ds)] = screen.at(x, y);
        }
    }
}

inline bool do_overlap(const Rect& one, const Rect& other) {
    return one.x < other.x + other.w && other.x < one.x + one.w && one.y < other.y + other.h && other.y < one.y + one.h;
}

class MessageLayer {
public:
    // A box that is on neither DS screen for so long will not come any more: half a second.
    static constexpr int longest_search = 30;
    // A page can miss a picture between two of its own. Its message is not taken over before this many.
    static constexpr int patience_with_page = 4;

    void forget() { *this = MessageLayer{}; }

    // Once for each picture of the game. `page`: the picture of our page, or null when none is up. `hits`: its places
    // for clicks. The game's memory is one picture ahead of its screens, so what is drawn is what memory said last time.
    void update(const viewer_shop::Ram& memory, const ShownByPage& shown, const Picture* page, const Layout* hits,
                Screen upper, Screen lower) {
        const std::vector<Known> on_the_screens = std::move(known_);
        const size_t drawn_before = drawn_.size();
        known_ = look_at_windows(memory, shown, on_the_screens);
        drawn_.clear();
        has_new_message_ = false;
        picture_.clear();
        hits_.pieces.clear();
        const bool has_page = page && page->size() == static_cast<size_t>(viewer_clan::width * viewer_clan::height);
        if (!has_page) {
            return;
        }
        darken_page(on_the_screens, *page, hits);
        for (const Known& window : on_the_screens) {
            if (!is_for_layer(window)) {
                continue;
            }
            const bool is_on_lower = draw(window.window, lower, *page, hits, true);
            const bool is_drawn = is_on_lower || draw(window.window, upper, *page, hits, false);
            count_search(window.window, is_drawn, is_blank_at(lower, window.window.box));
        }
        has_new_message_ = drawn_.size() > drawn_before;
    }

    // Our page with the messages over it, or null when there is none to show.
    const Picture* picture() const { return picture_.empty() ? nullptr : &picture_; }
    const Layout& hits() const { return hits_; }
    const std::vector<MessageWindow>& drawn() const { return drawn_; }
    bool has_new_message() const { return has_new_message_; } // one more than in the last picture

    // The game waits for the player with a message that could not be found on its screens. Both DS screens must come up,
    // or nobody would know why no button does anything. A text that waits for nothing is not worth that: the watcher
    // (dev_hidden_window.hpp) tells when one is missing.
    bool has_unreadable_message() const {
        return std::any_of(known_.begin(), known_.end(), [](const Known& window) {
            return !window.is_of_page && window.is_given_up();
        });
    }

    // Is this place of our page under one of the messages?
    bool covers(int x, int y) const {
        return std::any_of(drawn_.begin(), drawn_.end(), [&](const MessageWindow& window) {
            return on_page(viewer_prompt::grown(window.box, window.size)).contains(x, y);
        });
    }

private:
    struct Known {
        MessageWindow window;
        bool is_of_page = false;
        int pictures_without_page = patience_with_page; // since the page named it; at once for one never named
        int pictures_searched = 0;

        bool is_given_up() const { return pictures_searched >= longest_search; }
    };

    std::vector<Known> known_; // the windows memory has now
    std::vector<MessageWindow> drawn_;
    bool has_new_message_ = false;
    Picture picture_;
    Layout hits_;

    static Rect on_page(const Rect& on_ds) { return {on_ds.x + left_of_ds, on_ds.y + top_of_ds, on_ds.w, on_ds.h}; }

    static std::vector<Known> look_at_windows(const viewer_shop::Ram& memory, const ShownByPage& shown,
                                              const std::vector<Known>& before) {
        std::vector<Known> result;
        for (const MessageWindow& window : viewer_message_windows::read_message_windows(memory)) {
            Known known{window};
            const auto old = std::find_if(before.begin(), before.end(), [&](const Known& other) {
                return other.window.address == window.address;
            });
            if (old != before.end()) {
                known.is_of_page = old->is_of_page;
                known.pictures_without_page = old->pictures_without_page + 1;
                known.pictures_searched = old->pictures_searched;
            }
            // Once both DS screens are up for a message they stay until it closes. What stands under a page changes with
            // them, and a page that then claims the message would come back, lose it and call for them again.
            if (shown.has(window.address) && !known.is_given_up()) {
                known.is_of_page = true;
                known.pictures_without_page = 0;
            }
            // A page that showed the message may leave while its box closes. The box must not jump to our place then.
            const bool is_closing = old != before.end() && window.size < old->window.size;
            if (!is_closing && window.is_whole() && known.pictures_without_page >= patience_with_page) {
                known.is_of_page = false;
            }
            result.push_back(known);
        }
        return result;
    }

    // `window` is what memory said last time. The page may have named it only now.
    bool is_for_layer(const Known& window) const {
        const auto now = std::find_if(known_.begin(), known_.end(), [&](const Known& other) {
            return other.window.address == window.window.address;
        });
        return !window.is_of_page && (now == known_.end() || !now->is_of_page);
    }

    void start_with(const Picture& page, const Layout* page_hits) {
        if (picture_.empty()) {
            picture_ = page;
            hits_ = page_hits ? *page_hits : Layout{};
        }
    }

    // The DS keeps the page dark in every picture with any of the box, even one too small for us to find. Our page has
    // the contents of both DS screens on it, so all of it gets dark.
    void darken_page(const std::vector<Known>& windows, const Picture& page, const Layout* page_hits) {
        const bool is_dark = std::any_of(windows.begin(), windows.end(), [&](const Known& window) {
            return window.window.darkens_page && !window.is_given_up() && is_for_layer(window);
        });
        if (!is_dark) {
            return;
        }
        start_with(page, page_hits);
        for (uint32_t& pixel : picture_) {
            if (pixel != not_drawn) {
                pixel = viewer_prompt::darkened(pixel);
            }
        }
    }

    bool draw(const MessageWindow& window, const Screen& screen, const Picture& page, const Layout* page_hits,
              bool takes_clicks) {
        const Box box = find_box(screen, window);
        if (!box.is_there()) {
            return false;
        }
        start_with(page, page_hits);
        copy_box(screen, box, picture_);
        drawn_.push_back(window);
        if (takes_clicks) {
            map_clicks(box.place);
        }
        return true;
    }

    // A click on the box reaches the game's box. A click beside it must not: a page's own place can stand for one on
    // the DS that lies under the box now.
    void map_clicks(const Rect& box) {
        auto& pieces = hits_.pieces;
        const auto is_under_box = [&](const auto& piece) { return do_overlap(piece.source, box); };
        pieces.erase(std::remove_if(pieces.begin(), pieces.end(), is_under_box), pieces.end());
        const Rect place = on_page(box);
        hits_.map(box, place.x, place.y);
    }

    void count_search(const MessageWindow& window, bool is_found, bool is_screen_blank) {
        for (Known& known : known_) {
            if (known.window.address != window.address) {
                continue;
            }
            if (is_found || !window.can_wait_for_player()) {
                known.pictures_searched = 0;
            } else if (!is_screen_blank) {
                ++known.pictures_searched;
            }
        }
    }
};

// One line for each message a page of ours did not know. It names what is worth adding to that page.
inline void print(std::FILE* file, const MessageLayer& messages, const char* page_name, uint64_t picture) {
    const MessageWindow& window = messages.drawn().back();
    std::fprintf(file, "DEV_MESSAGE_LAYER page=%s box=%d,%d,%d,%d question=%d frame=%llu\n", page_name, window.box.x,
                 window.box.y, window.box.w, window.box.h, window.has_answers ? 1 : 0,
                 static_cast<unsigned long long>(picture));
}

} // namespace viewer_message_layer
