#pragma once
// From an open trial straight to an open quest, and back.
//
// In Current Quests an accepted trial stands beside accepted quests, and L / R turns from one notice to the next. The
// DS changes the page at once. In 16:9 the two have different pages: the trial's fills the picture, the quest's lies
// over the room. So the trial's page is a sheet on top of the quest's: it slides in from the right, where the talents
// always come from, and out the same way.
#include "dev_pub_drawing.hpp"

#include <algorithm>
#include <cstddef>

namespace viewer_pub_change {

using viewer_pub_cards::Canvas;
using viewer_pub_cards::height;
using viewer_pub_cards::width;

struct PageChange {
    static constexpr int last_step = 8;
    // The room without the game's own pieces takes two pictures to arrive (State::bare in dev_pub_cards.hpp). Until
    // then the trial's page goes on covering everything.
    static constexpr int covered_pictures = 2;

    // A trial's page as it stands, for the case that a quest comes next.
    void keep_trial(const Canvas& page) {
        trial = page;
        step = last_step;
        waiting = covered_pictures;
    }

    bool has_trial() const { return !trial.empty(); }

    // Some steps of the trial's page have been shown and it is not there yet.
    bool is_between() const { return has_trial() && step > 0 && step < last_step; }

    // One picture further in. False: the trial's page has arrived. `quest_page`: the card under it, asked for once.
    bool slide_in(const Canvas& trial_page, const Canvas& quest_page) {
        if (!is_between()) {
            quest = quest_page;
            step = 0;
        }
        trial = trial_page;
        waiting = 0;
        ++step;
        return step < last_step;
    }

    // One picture further out. False: only the quest's page is left.
    bool slide_out(const Canvas& quest_page) {
        quest = quest_page;
        if (waiting) {
            --waiting;
        } else {
            --step;
        }
        if (step <= 0) {
            reset();
            return false;
        }
        return true;
    }

    // The quest's page with the trial's page over it.
    void draw(Canvas& canvas) const {
        const size_t whole = static_cast<size_t>(width) * height;
        if (trial.size() != whole || quest.size() != whole) {
            return;
        }
        canvas = quest;
        const int left = width - width * step / last_step;
        for (int y = 0; y < height; ++y) {
            const auto row = static_cast<std::ptrdiff_t>(y) * width;
            std::copy_n(trial.begin() + row, width - left, canvas.begin() + row + left);
        }
    }

    void reset() { *this = {}; }

private:
    int step = 0; // 0: only the quest's page, last_step: only the trial's
    int waiting = 0;
    Canvas trial;
    Canvas quest;
};

} // namespace viewer_pub_change
