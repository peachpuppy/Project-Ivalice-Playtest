#pragma once
// Finds a page of ours that jumps: a large part of it is different from one picture to the next, and the pictures just
// before and after are calm. The Fitting Room did that when its jobs table closed: the page stood still for 25 pictures
// and then had its other form at once.
//
// A slide and a dissolve are no jumps. A slide changes much in every picture, and a dissolve changes each pixel only a
// little at a time.
//
// It only watches. Both windows (Windows and Linux) call it once for each picture, and every test run has its lines in
// the log: DEV_CARD_JUMP. A line is a question, not a verdict: the light goes down in one picture behind a message of the
// game too (kind=light), and there the DS does the same.
#include "dev_last_step.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace viewer_card_jump {

using Picture = std::vector<uint32_t>;
using viewer_last_step::Page;

enum class Kind : uint8_t {
    none,
    content, // something else stands there
    light,   // nearly the whole page became darker, or brighter
};

struct Jump {
    Kind kind = Kind::none;
    Page from = Page::none;
    Page to = Page::none;
    int percent = 0; // of the page that changed
    int stood = 0;   // pictures in which the page before the jump did not change at all
};

struct Change {
    int any = 0;    // pixels that are different
    int strong = 0; // more different than one step of a dissolve makes them
    int darker = 0; // of the strong ones
};

inline int brightness(uint32_t pixel) {
    return static_cast<int>((pixel >> 16 & 0xff) + (pixel >> 8 & 0xff) + (pixel & 0xff));
}

inline int largest_difference(uint32_t one, uint32_t other) {
    int largest = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        const int difference = static_cast<int>(one >> shift & 0xff) - static_cast<int>(other >> shift & 0xff);
        largest = std::max(largest, std::abs(difference));
    }
    return largest;
}

inline Change compare(const Picture& before, const Picture& now) {
    constexpr int step_of_dissolve = 40; // the shared dissolve takes eight pictures: 255 / 8, and some room
    Change change;
    for (size_t i = 0; i < now.size(); ++i) {
        const int difference = largest_difference(before[i], now[i]);
        change.any += difference > 0;
        if (difference > step_of_dissolve) {
            ++change.strong;
            change.darker += brightness(now[i]) < brightness(before[i]);
        }
    }
    return change;
}

class Watch {
public:
    void forget() { *this = Watch{}; }

    // `picture`: the page of ours that is shown now, or null when none is up. The answer is about the picture before:
    // whether it was a jump shows only when the next one is there.
    Jump see(Page page, const Picture* picture) {
        if (!picture || picture->empty() || picture->size() != last_.size()) {
            forget();
            if (picture) {
                last_ = *picture;
                page_ = page;
            }
            return {};
        }
        const Change change = compare(last_, *picture);
        const Jump found = judge(change.strong);

        const int stood_until_now = stood_;
        stood_ = change.any == 0 ? stood_ + 1 : 0;
        strong_before_ = candidate_strong_;
        candidate_strong_ = change.strong;
        candidate_ = describe(change, page, stood_until_now);
        last_ = *picture;
        page_ = page;
        return found;
    }

private:
    static constexpr int least_percent = 15; // of the page; another item with its texts in the Shop changes 13
    static constexpr int calm_part = 4;  // calm: less than a quarter of what the jump changed

    Jump judge(int strong_after) const {
        const bool is_large = candidate_strong_ * 100 > static_cast<int>(last_.size()) * least_percent;
        const bool was_calm = strong_before_ * calm_part < candidate_strong_;
        const bool is_calm_again = strong_after * calm_part < candidate_strong_;
        return is_large && was_calm && is_calm_again ? candidate_ : Jump{};
    }

    Jump describe(const Change& change, Page page, int stood) const {
        const int size = static_cast<int>(last_.size());
        if (size == 0) {
            return {};
        }
        const int one_way = std::max(change.darker, change.strong - change.darker);
        const bool is_nearly_whole_page = change.any * 10 > size * 9;
        const bool is_one_way = one_way * 20 > change.strong * 19;
        const Kind kind = is_nearly_whole_page && is_one_way ? Kind::light : Kind::content;
        return {kind, page_, page, change.strong * 100 / size, stood};
    }

    Picture last_;
    Page page_ = Page::none;
    int stood_ = 0;
    int strong_before_ = 0;    // two pictures ago
    int candidate_strong_ = 0; // in the last picture
    Jump candidate_;
};

// `picture_number`: the picture after the jump, in which it was recognised.
inline void print(std::FILE* file, const Jump& jump, uint64_t picture_number) {
    std::fprintf(file, "DEV_CARD_JUMP page=%s before=%s kind=%s changed=%d%% stood=%d frame=%llu\n",
                 viewer_last_step::name(jump.to), viewer_last_step::name(jump.from),
                 jump.kind == Kind::light ? "light" : "content", jump.percent, jump.stood,
                 static_cast<unsigned long long>(picture_number - 1));
}

} // namespace viewer_card_jump
