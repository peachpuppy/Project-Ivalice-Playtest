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

    void press(){mode=Mode::fast_forward;}
    void release(){if(mode==Mode::fast_forward)mode=Mode::resume;}
    // Restoring guest time invalidates the old deadline. A held fast-forward
    // key remains in control and its eventual release also starts a new timeline.
    void snapshot_loaded(){if(mode!=Mode::fast_forward)mode=Mode::resume;}

    // Time at which `frame` may be followed by the next one. `now` is the
    // time the frame finished presenting. Returns `now` when no wait applies.
    typename Clock::time_point deadline(uint64_t frame,typename Clock::time_point now){
        if(mode==Mode::fast_forward)return now;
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
