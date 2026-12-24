#pragma once
// Did the player leave a page of ours, or did the page lose its way?
//
// Both look the same at first: the page goes and the bare scene of the game is there. The game's list of open parts
// (dev_page_parts.hpp) tells them apart. When the player leaves, those parts begin to move out or go out of the list. When
// our page lost its way, they stand as before. A part that only arrives, a question for instance, is no way out: a page
// that is lost just then would otherwise be told as left.
//
// Our page can also stay a little longer than the parts under it: the Shop's Buy page goes when its list is out of the
// game's list already. So what left shortly before the page went counts too.
//
// So far this only measures, with one line for each time a page goes. When the lines show that the list can be trusted
// for every page, dev_page_guard.hpp can keep the picture here too.
#include "dev_last_step.hpp"
#include "dev_page_parts.hpp"

#include <array>
#include <cstdint>
#include <cstdio>

namespace viewer_page_leaving {

// The game's open parts and what each is doing, as far as it matters for this question.
struct Parts {
    struct Entry {
        uint32_t object = 0;
        bool is_up = false;
        bool is_leaving = false;
    };

    std::array<Entry, viewer_parts::places> entries{};
    unsigned count = 0;
    bool is_readable = false;
    bool is_one_closing = false; // a sure sign that the player leaves; not every page of the game gives it

    bool is_there(uint32_t object) const {
        for (unsigned i = 0; i < count; ++i) {
            if (entries[i].object == object) return entries[i].is_up;
        }
        return false;
    }
};

inline Parts read_parts(const viewer_shop::Ram& memory) {
    Parts parts;
    const viewer_parts::OpenParts open = viewer_parts::open_parts(memory);
    parts.is_readable = open.readable;
    for (const viewer_parts::OpenPart& entry : open) {
        const viewer_parts::Part part = viewer_parts::part(memory, entry.object);
        parts.entries[parts.count++] = {entry.object, part.up, part.leaving};
        parts.is_one_closing |= part.closing;
    }
    return parts;
}

// Is a part on its way out, or gone since `before`?
inline bool has_one_left(const Parts& before, const Parts& now) {
    if (!now.is_readable) {
        return false; // nothing may be decided from it
    }
    for (unsigned i = 0; i < now.count; ++i) {
        if (now.entries[i].is_leaving) return true;
    }
    for (unsigned i = 0; i < before.count; ++i) {
        if (before.entries[i].is_up && !now.is_there(before.entries[i].object)) return true;
    }
    return now.is_one_closing;
}

enum class End : uint8_t {
    none,
    game_closed,   // the game closed a part while the page was up: the player left it
    moved_before,  // a part left shortly before the page went: the player left it, or went on within it
    game_moved,    // a part leaves while the bare scene is up: the player left the page
    page_returned, // the page came back and no part had left: it had lost its way
    other_view,    // something else came up and no part had left
    screen_dark,   // the page went under a black or white screen: the game changes the scene, and nobody sees it
    nothing,       // neither within the time given: this page cannot be judged by the list
};

inline const char* name(End end) {
    static const char* const names[] = {"none",          "game_closed", "moved_before", "game_moved",
                                        "page_returned", "other_view",  "screen_dark",  "nothing"};
    return names[static_cast<size_t>(end)];
}

struct Report {
    End end = End::none;
    viewer_last_step::Page page = viewer_last_step::Page::none;
    int pictures = 0; // how long the bare scene was up while no part left
};

class Watch {
public:
    static constexpr int longest_look = 30; // half a second
    static constexpr int shortly_before = 30;

    void forget() { *this = Watch{}; }

    // Once for each picture of the game, after every page has decided.
    // `is_screen_dark`: the game's own screens are black or white all over (viewer_last_step::Screens::blank).
    Report see(const viewer_last_step::View& view, const viewer_shop::Ram& memory, bool is_screen_dark) {
        using viewer_last_step::Kind;
        const Parts parts = read_parts(memory);
        if (!is_looking_) {
            if (view.kind == Kind::card) {
                see_page(view.page, parts);
                return {};
            }
            is_looking_ = has_page_ && view.kind == Kind::scene && !view.between;
            has_page_ = false;
            pictures_ = 0;
            if (!is_looking_) {
                return {};
            }
            if (since_closing_ < shortly_before) {
                return finish(End::game_closed);
            }
            if (since_leaving_ < shortly_before) {
                return finish(End::moved_before);
            }
        }
        if (has_one_left(parts_under_page_, parts)) {
            return finish(End::game_moved);
        }
        if (view.kind == Kind::card && view.page == page_) {
            return finish(End::page_returned);
        }
        if (view.kind != Kind::scene) {
            return finish(End::other_view);
        }
        if (is_screen_dark) {
            return finish(End::screen_dark);
        }
        if (++pictures_ == longest_look) {
            return finish(End::nothing);
        }
        return {};
    }

private:
    // The page is up: what do the parts under it do?
    void see_page(viewer_last_step::Page page, const Parts& parts) {
        if (!has_page_ || page != page_) {
            since_closing_ = since_leaving_ = shortly_before;
        } else if (has_one_left(parts_under_page_, parts)) {
            since_leaving_ = 0;
        } else if (since_leaving_ < shortly_before) {
            ++since_leaving_;
        }
        if (parts.is_one_closing) {
            since_closing_ = 0;
        } else if (since_closing_ < shortly_before) {
            ++since_closing_;
        }
        page_ = page;
        parts_under_page_ = parts;
        has_page_ = true;
    }

    Report finish(End end) {
        is_looking_ = false;
        return {end, page_, pictures_};
    }

    viewer_last_step::Page page_ = viewer_last_step::Page::none;
    Parts parts_under_page_;
    bool has_page_ = false;
    bool is_looking_ = false;
    int pictures_ = 0;
    int since_closing_ = shortly_before; // pictures of the page since a part was closing, or since one left;
    int since_leaving_ = shortly_before; // shortly_before: not lately
};

inline void print(std::FILE* file, const Report& report, uint64_t picture_number) {
    std::fprintf(file, "DEV_PAGE_LEFT page=%s end=%s pictures=%d frame=%llu\n", viewer_last_step::name(report.page),
                 name(report.end), report.pictures, static_cast<unsigned long long>(picture_number));
}

} // namespace viewer_page_leaving
