#pragma once
/* Original, portable real-time pacing for the development viewers.
 * Host-side only: it decides how long the viewer waits after presenting a
 * completed frame. Guest clocks, devices and headless runs never call it.
 *
 * Frames are scheduled on an absolute timeline (origin + n * frame period) so
 * that small sleep overshoots do not accumulate into a slow drift. When the
 * game falls further behind than `max_debt` (a slow scene, a load, a hitch),
 * the schedule is rebased on the current frame instead of being "caught up":
 * a player should never see the game run faster than real time unless they
 * are holding the fast-forward key. */
#include <chrono>
#include <cstdint>

namespace viewer_pacing {

// One DS frame (59.8261 Hz) rounded to whole microseconds.
constexpr std::chrono::microseconds frame_period{16715};
// Fast-forward speed limit (owner, 2026-12-09: "3x then"). A whole multiple keeps motion even:
// at 60 pictures a second every picture advances exactly 3 game frames. Slower hosts (Legion
// about 2.4x) simply run as fast as they can.
constexpr int fast_forward_max=3;
constexpr std::chrono::nanoseconds fast_period{16715000/fast_forward_max};

template<class Clock=std::chrono::steady_clock>
struct Pacer {
    enum class Mode { normal, fast_forward, resume };
    Mode mode=Mode::normal;
    typename Clock::time_point origin=Clock::now();
    uint64_t origin_frame=0;
    // Lateness tolerated before the schedule is dropped. One frame absorbs
    // sleep/present jitter while allowing at most one frame of catch-up.
    typename Clock::duration max_debt=frame_period;
    uint64_t rebases=0; // schedule drops after falling behind (diagnostic)
    // Fast-forward has its own timeline at fast_period per frame (capped speed).
    typename Clock::time_point fast_origin{};
    uint64_t fast_origin_frame=0;
    bool fast_rebase=true;

    // A trigger release (including a disconnect) must leave a held Tab in control, and vice versa.
    bool tab_held = false;
    bool trigger_held = false;

    void update_fast_forward() {
        if (tab_held || trigger_held) {
            if (mode != Mode::fast_forward) fast_rebase = true;
            mode = Mode::fast_forward;
        } else if (mode == Mode::fast_forward) {
            mode = Mode::resume;
        }
    }
    void press() {
        tab_held = true;
        update_fast_forward();
    }
    void release() {
        tab_held = false;
        update_fast_forward();
    }
    void set_trigger(bool held) {
        trigger_held = held;
        update_fast_forward();
    }
    void clear_holds() {
        trigger_held = false;
        release();
    }
    // Restoring guest time invalidates the old deadline. A held fast-forward
    // key remains in control and its eventual release also starts a new timeline.
    void snapshot_loaded(){fast_rebase=true;if(mode!=Mode::fast_forward)mode=Mode::resume;}

    // The same time as deadline(), but only looked up: the schedule stays as it is. `now` where a new one begins.
    typename Clock::time_point planned_end(uint64_t frame, typename Clock::time_point now) const {
        const bool is_fast = mode == Mode::fast_forward;
        const uint64_t first = is_fast ? fast_origin_frame : origin_frame;
        if (frame < first || mode == Mode::resume || (is_fast && fast_rebase)) {
            return now;
        }
        const std::chrono::nanoseconds period = is_fast ? fast_period : frame_period;
        return (is_fast ? fast_origin : origin) +
               std::chrono::duration_cast<typename Clock::duration>(static_cast<int64_t>(frame - first) * period);
    }

    // Time at which `frame` may be followed by the next one. `now` is the
    // time the frame finished presenting. Returns `now` when no wait applies.
    typename Clock::time_point deadline(uint64_t frame,typename Clock::time_point now){
        if(mode==Mode::fast_forward){
            // Capped at fast_forward_max times real time. A frame ID jump (reload) or a
            // host that cannot keep up starts a new fast timeline instead of stalling or
            // bursting.
            if(fast_rebase || frame<fast_origin_frame){
                fast_origin=now;fast_origin_frame=frame;fast_rebase=false;return now;
            }
            const auto due=fast_origin+std::chrono::duration_cast<typename Clock::duration>(
                static_cast<int64_t>(frame-fast_origin_frame)*fast_period);
            if(now-due>fast_period || due-now>frame_period){
                fast_origin=now;fast_origin_frame=frame;return now;
            }
            return due;
        }
        if(mode==Mode::resume || frame<origin_frame){
            // The message pump can deliver key-up before this frame is
            // installed, and a reload can restart frame numbers. Rebase on
            // the actual presented frame, even if its ID jumped.
            rebase(frame,now);
            mode=Mode::normal;
            return now;
        }
        const auto due=origin+std::chrono::duration_cast<typename Clock::duration>(
            static_cast<int64_t>(frame-origin_frame)*frame_period);
        if(now-due>max_debt){
            // Behind schedule by more than the tolerance: forget the debt so
            // the following frames are paced at real time, not faster.
            rebase(frame,now);
            ++rebases;
            return now;
        }
        return due;
    }

private:
    void rebase(uint64_t frame,typename Clock::time_point now){origin=now;origin_frame=frame;}
};

// Fast-forward drawing (owner, Legion, 2026-12-09: holding R2 muted the game but it did
// not run faster). While fast-forward is held the viewer still drew every frame; when
// the screen accepts pictures only at its refresh rate (SteamOS / gamescope, vsync) each
// draw waits for the screen, so the game stayed at normal speed. Now a fast-forwarded
// frame is drawn only when one frame period of real time has passed since the last
// drawn picture: the game runs ahead between pictures, the screen still updates about
// 60 times a second. Outside fast-forward every frame is drawn, exactly as before.
template<class Clock=std::chrono::steady_clock>
struct FastPaint {
    typename Clock::time_point last{};
    uint64_t skipped=0; // frames not drawn during fast-forward (diagnostic)
    bool due(bool fast_forward,typename Clock::time_point now){
        if(fast_forward && now-last<frame_period){++skipped;return false;}
        last=now;
        return true;
    }
};

// Present order (speed-969, docs/DEV_LOG_SPEED_969_20261130.md). On (default): a
// viewer waits for deadline(frame) first and then shows the frame, so pictures are
// evenly spaced even when emulation time changes from frame to frame (enemy turns).
// Off: show the frame as soon as it is ready, then wait (the order before v0.4.0).
// The schedule is the same either way. IVALICE_DEV_PRESENT_ON_TIME=0 selects off;
// unset or any other value keeps it on. `value` is the variable's text or null.
inline bool present_on_time(const char* value){
    return !(value && value[0]=='0' && value[1]=='\0');
}

} // namespace viewer_pacing
