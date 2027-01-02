#pragma once
// For screens that show fewer pictures a second than the game makes: a Steam Deck at 40 Hz, a laptop at 50 Hz, a frame
// limit that saves the battery. Where handing over a picture waits for the screen, the game would run at the speed of
// the screen. SlowScreen notices such a screen and leaves pictures out, so that the game keeps its own speed.
// Both windows use it in dev_window_present_wide(). At 60 Hz and above it leaves nothing out.
#include "dev_window_pacing.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace viewer_pacing {

template <class Clock = std::chrono::steady_clock>
class SlowScreen {
public:
    using time_point = typename Clock::time_point;
    using duration = typename Clock::duration;
    static time_point now() { return Clock::now(); }

    // True while the screen is known to be slower than the game. A finished picture is then shown at once, because the
    // screen itself decides when it can be seen, and the game waits for its time afterwards.
    bool found() const { return refresh_ > duration::zero(); }
    duration refresh() const { return refresh_; }
    uint64_t left_out() const { return left_out_; }

    // The windows answer with screen_is(). Asking takes time, so it is only done when the pictures alone do not tell.
    bool asks_for_screen() const { return asks_for_screen_; }
    // What the system says about the screen, 0 if it says nothing. A frame limit is not in it, so it is not enough.
    void screen_is(double refresh_hz) {
        const std::chrono::duration<double> refresh(refresh_hz > 0 ? 1.0 / refresh_hz : 0.0);
        named_refresh_ = std::chrono::duration_cast<duration>(refresh);
        asks_for_screen_ = false;
        pictures_since_answer_ = 0;
    }

    // The game's own work for one picture lies between these two.
    void frame_started(time_point now) { frame_started_ = now; }
    void frame_finished(time_point now) {
        work_before_ = work_;
        work_ = now - frame_started_;
    }

    // Right before and right after the call that may wait for the screen.
    void picture_given(time_point now) {
        given_ = now;
        if (is_drawing_) {
            drawing_ = now - drawing_started_;
            is_drawing_ = false;
        }
    }
    void picture_taken(time_point now) {
        const duration since_last = now - taken_;
        const bool has_waited = now - given_ >= shortest_wait && since_last < longest_refresh;
        const bool was_in_time = is_for_next_refresh(given_ - taken_, since_last);
        if (found()) {
            see_if_early(now);
        }
        taken_ = now;
        if (has_waited && was_in_time) {
            intervals_[interval_count_ % intervals_.size()] = since_last;
            ++interval_count_;
            measure();
        }
        if (early_pictures_ >= early_until_fast) {
            forget(); // the limit is off, or the window is on another screen
        }
    }

    // Whether the picture that is just finished is not drawn. `due`: when the game may go on.
    bool leaves_out(time_point due, time_point now) {
        if (!found()) {
            return false;
        }
        const duration work = std::max(work_, work_before_); // many scenes work harder for every second picture
        const time_point next_given = std::max(now, due) + work + drawing_ + margin;
        const bool next_is_in_time = !is_early_ && next_given < next_refresh(now + drawing_ + hand_over);
        const bool must_catch_up = now - due > longest_delay && work < frame_period;
        const bool is_overdue = now - taken_ > most_refreshes_without_a_picture * refresh_;
        if ((next_is_in_time || must_catch_up) && !is_overdue) {
            ++left_out_;
            return true;
        }
        is_drawing_ = true;
        drawing_started_ = now;
        return false;
    }

    // For Pacer::max_debt. What the screen took from the game is caught up, not given up.
    duration max_debt() const { return frame_period + refresh_; }

    // For the log, when the window closes.
    void report() const {
        const double refresh_hz = found() ? 1.0 / std::chrono::duration<double>(refresh_).count() : 0.0;
        std::fprintf(stderr, "DEV_WINDOW_SLOW_SCREEN refresh_hz=%.1f left_out=%llu\n", refresh_hz,
                     static_cast<unsigned long long>(left_out_));
    }

private:
    static constexpr std::chrono::milliseconds longest_refresh{100}; // anything longer is a hold-up, not a screen
    static constexpr std::chrono::milliseconds shortest_wait{1};     // a shorter call has not waited for the screen
    static constexpr std::chrono::milliseconds time_to_spare{3};     // compositors want a picture before the refresh
    static constexpr std::chrono::milliseconds margin{2};            // for the difference between two pictures
    static constexpr std::chrono::milliseconds hand_over{1};
    static constexpr std::chrono::milliseconds longest_delay{8};
    static constexpr int most_refreshes_without_a_picture = 3;
    static constexpr unsigned early_until_fast = 30;
    static constexpr unsigned pictures_between_looks = 60;
    static constexpr unsigned pictures_between_answers = 120; // the window can go to another screen

    // A few pictures show a screen of 50 Hz. One of 59 Hz takes a longer look, or 60 Hz with an uneven clock would
    // be taken for it.
    static constexpr std::size_t few = 9;
    static constexpr std::size_t many = 64;
    static constexpr std::chrono::microseconds clearly_longer{1500};
    static constexpr std::chrono::microseconds slightly_longer{80};

    time_point next_refresh(time_point after) const {
        const auto passed = std::max<typename duration::rep>(0, (after - taken_) / refresh_);
        return taken_ + (passed + 1) * refresh_;
    }

    // The mean of the newest intervals, without those in which the screen has shown a picture twice.
    duration usual_interval(std::size_t count) const {
        std::array<duration, many> newest{};
        for (std::size_t i = 0; i < count; ++i) {
            newest[i] = intervals_[(interval_count_ - 1 - i) % intervals_.size()];
        }
        std::sort(newest.begin(), newest.begin() + static_cast<std::ptrdiff_t>(count));
        const duration longest = newest[count / 2] * 5 / 4;
        duration sum{};
        int used = 0;
        for (std::size_t i = 0; i < count && newest[i] <= longest; ++i) {
            sum += newest[i];
            ++used;
        }
        return sum / used;
    }

    // Only a picture that was there in time for the very next refresh tells how long the screen takes. After a later
    // one (a busy scene) two refreshes of 100 Hz look like one of 50 Hz.
    bool is_for_next_refresh(duration own_time, duration since_last) {
        ++pictures_since_answer_;
        if (own_time + time_to_spare < since_last / 2) {
            return true;
        }
        if (since_last > frame_period + clearly_longer && pictures_since_answer_ > pictures_between_answers) {
            asks_for_screen_ = true;
        }
        return !asks_for_screen_ && own_time + time_to_spare < named_refresh_;
    }

    void see_if_early(time_point now) {
        is_early_ = now < next_refresh(given_) - margin;
        early_pictures_ = is_early_ ? early_pictures_ + 1 : 0;
        // Every second refresh of 60 Hz looks like 30 Hz. So now and then the screen gets the next picture in any case.
        if (++pictures_since_look_ >= pictures_between_looks) {
            pictures_since_look_ = 0;
            is_early_ = true;
        }
    }

    void measure() {
        if (interval_count_ < few) {
            return;
        }
        const duration latest = usual_interval(few);
        const bool is_exact = interval_count_ >= many;
        const duration refresh = is_exact ? usual_interval(many) : latest;
        const bool is_slower = latest > frame_period && refresh > frame_period + slightly_longer;
        if (latest > frame_period + clearly_longer) {
            refresh_ = latest;
        } else if (is_slower && (is_exact || found())) {
            refresh_ = refresh;
        } else if (found()) {
            forget();
        }
    }

    void forget() {
        refresh_ = duration::zero();
        interval_count_ = 0;
        early_pictures_ = 0;
        is_early_ = false;
    }

    duration refresh_{};       // zero: not a slow screen
    duration named_refresh_{}; // zero: unknown
    bool asks_for_screen_ = false;
    unsigned pictures_since_answer_ = pictures_between_answers;
    time_point frame_started_{};
    duration work_{};
    duration work_before_{};
    time_point drawing_started_{};
    duration drawing_{}; // from the decision to picture_given()
    bool is_drawing_ = false;
    time_point given_{};
    time_point taken_{};
    bool is_early_ = false; // the last picture did not wait until the refresh: there is room for the next one
    unsigned early_pictures_ = 0;
    unsigned pictures_since_look_ = 0;
    std::array<duration, many> intervals_{};
    std::size_t interval_count_ = 0;
    uint64_t left_out_ = 0;
};

// dev_window_present_wide() has several ways out. After each of them the game goes on with its next frame.
template <class Screen>
struct GameGoesOn {
    Screen& screen;
    explicit GameGoesOn(Screen& slow_screen) : screen(slow_screen) {}
    GameGoesOn(const GameGoesOn&) = delete;
    GameGoesOn& operator=(const GameGoesOn&) = delete;
    ~GameGoesOn() { screen.frame_started(Screen::now()); }
};

// For both windows: whether they do not draw this frame. Recorded test pictures come from a run that draws everything.
template <class Window, class TimePoint>
bool leaves_picture_out(Window& window, uint64_t frame, TimePoint now) {
    return window.captures.pending.empty() &&
           window.slow_screen.leaves_out(window.pacing.planned_end(frame, now), now);
}

} // namespace viewer_pacing
