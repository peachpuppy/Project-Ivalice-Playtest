#pragma once
// Keeps the last finished picture on the screen while a page of ours is not sure of itself.
//
// A page that cannot read the game's state asks for both DS screens. Often it is sure again a few pictures later, and
// the player has seen the old DS menus flash up. This guard stands behind every page and serves both windows (Windows
// and Linux). A doubt that lasts longer still brings up both DS screens, so the player can always go on.
//
// It repairs no page. Each doubt is written to the log, by the watcher (dev_last_step.hpp) and by `print` below.
#include "dev_last_step.hpp"

#include <cstdint>
#include <cstdio>

namespace viewer_page_guard {

struct Picture {
    uint64_t number = 0;
    viewer_last_step::View view;    // what the pages want to show
    bool has_blank_screens = false; // the game itself shows black or white
    bool has_last_picture = false;  // the window still has a finished picture it can keep
};

struct Report {
    bool is_finished = false;     // a doubt has just ended
    bool has_shown_both = false;  // it lasted too long: both DS screens come up now
    int held_pictures = 0;
    viewer_last_step::Page page = viewer_last_step::Page::none;
};

class Guard {
public:
    // A fifth of a second: too short to look like a stopped game.
    static constexpr int patience_pictures = 12;

    void forget() { *this = Guard{}; }

    // Once for each picture of the game, after every page has decided.
    Report see(const Picture& picture) {
        if (picture.number == last_number_) {
            return {}; // the same picture once more
        }
        if (picture.number < last_number_) {
            forget(); // the player loaded a saved state
        }
        last_number_ = picture.number;

        if (picture.view.kind == viewer_last_step::Kind::card) {
            last_card_ = picture.view.page;
        }
        if (!is_doubt(picture)) {
            const Report report{is_holding_, false, held_pictures_, page_};
            is_holding_ = has_given_up_ = false;
            held_pictures_ = 0;
            return report;
        }
        if (has_given_up_) {
            return {};
        }
        if (held_pictures_ == patience_pictures) {
            is_holding_ = false;
            has_given_up_ = true;
            return {true, true, held_pictures_, page_};
        }
        is_holding_ = true;
        // The page that asks is not always known by name. The one that was up before is the next best answer.
        const bool has_name = picture.view.page != viewer_last_step::Page::other;
        page_ = has_name ? picture.view.page : last_card_;
        ++held_pictures_;
        return {};
    }

    // The window draws nothing and takes no click while this is true.
    bool is_holding() const { return is_holding_; }

private:
    static bool is_doubt(const Picture& picture) {
        const bool wants_both = picture.view.kind == viewer_last_step::Kind::both;
        return wants_both && !picture.view.user && !picture.has_blank_screens && picture.has_last_picture;
    }

    uint64_t last_number_ = 0;
    int held_pictures_ = 0;
    bool is_holding_ = false;
    bool has_given_up_ = false;
    viewer_last_step::Page page_ = viewer_last_step::Page::none;
    viewer_last_step::Page last_card_ = viewer_last_step::Page::none;
};

inline void print(std::FILE* file, const Report& report, uint64_t picture_number) {
    std::fprintf(file, "DEV_PAGE_GUARD page=%s held=%d then=%s frame=%llu\n", viewer_last_step::name(report.page),
                 report.held_pictures, report.has_shown_both ? "both" : "page",
                 static_cast<unsigned long long>(picture_number));
}

} // namespace viewer_page_guard
