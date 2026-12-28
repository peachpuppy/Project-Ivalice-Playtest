// Authored tests for the portable viewer pacing: real time, no catch-up burst
// after a slow stretch, and fast-forward only while held.
#include "dev_window_pacing.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>

namespace {

struct FakeClock {
    using duration=std::chrono::nanoseconds;
    using rep=duration::rep;
    using period=duration::period;
    using time_point=std::chrono::time_point<FakeClock>;
    static constexpr bool is_steady=true;
    static inline time_point current{};
    static time_point now(){return current;}
};

int failures=0;
void check(bool ok,const char* what){if(!ok){std::fprintf(stderr,"FAIL %s\n",what);++failures;}}

using Pacer=viewer_pacing::Pacer<FakeClock>;
using std::chrono::microseconds;
using std::chrono::milliseconds;
constexpr auto period=viewer_pacing::frame_period;

// Present `frames` frames that each take `work` of host time, then wait as
// the viewer does. Returns wall time used.
FakeClock::duration run(Pacer& pacer,uint64_t& frame,uint64_t frames,FakeClock::duration work){
    const auto start=FakeClock::current;
    for(uint64_t i=0;i<frames;++i){
        FakeClock::current+=work;
        const auto due=pacer.deadline(++frame,FakeClock::current);
        if(FakeClock::current<due)FakeClock::current=due;
    }
    return FakeClock::current-start;
}

// Either control can keep fast-forward active until the last release or focus loss.
void check_fast_forward_holds() {
    Pacer pacer;
    const auto now = FakeClock::current;
    pacer.set_trigger(true);
    check(pacer.mode == Pacer::Mode::fast_forward, "R2 alone starts fast-forward");
    pacer.deadline(1, now);
    pacer.press();
    pacer.release();
    pacer.release();
    check(pacer.mode == Pacer::Mode::fast_forward, "repeated Tab releases leave R2 held");
    check(pacer.deadline(2, now) == now + viewer_pacing::fast_period, "overlap keeps the fast deadline");
    pacer.set_trigger(false);
    check(pacer.mode == Pacer::Mode::resume, "last trigger release resumes normal pacing");

    pacer.press();
    pacer.set_trigger(true);
    pacer.set_trigger(false);
    pacer.set_trigger(false);
    check(pacer.mode == Pacer::Mode::fast_forward, "controller disconnect leaves Tab held");
    pacer.release();
    check(pacer.mode == Pacer::Mode::resume, "last Tab release resumes normal pacing");

    pacer.press();
    pacer.set_trigger(true);
    pacer.clear_holds();
    check(pacer.mode == Pacer::Mode::resume, "focus loss cancels both holds");
    pacer.deadline(3, now);
    pacer.release();
    pacer.set_trigger(false);
    check(pacer.mode == Pacer::Mode::normal, "late releases leave the resumed timeline alone");
}

} // namespace

int main(){
    FakeClock::current=FakeClock::time_point{}+std::chrono::seconds(100);
    check_fast_forward_holds();
    {   // Fast host: exactly real time, no drift.
        Pacer pacer;pacer.origin=FakeClock::current;uint64_t frame=0;
        const auto used=run(pacer,frame,600,microseconds(2000));
        check(used==600*period,"fast host paces 600 frames at one frame period each");
        check(pacer.rebases==0,"fast host never drops schedule");
    }
    {   // Small jitter (sleep overshoot) stays on the absolute schedule.
        Pacer pacer;pacer.origin=FakeClock::current;uint64_t frame=0;
        FakeClock::current+=microseconds(3000); // one late present
        const auto used=run(pacer,frame,120,microseconds(1000));
        check(used==120*period-microseconds(3000),"sub-frame lateness is absorbed without drift");
        check(pacer.rebases==0,"sub-frame lateness keeps the schedule");
    }
    {   // Slow stretch, then fast host: must not run faster than real time.
        Pacer pacer;pacer.origin=FakeClock::current;uint64_t frame=0;
        run(pacer,frame,300,milliseconds(30)); // ~56% speed for 9 s
        check(pacer.rebases>0,"slow stretch drops the debt");
        const auto used=run(pacer,frame,600,microseconds(2000));
        // Old behavior caught up ~4 s of debt: 600 frames in ~1.2 s.
        check(used>=600*period-period,"after a slow stretch 600 frames take at least real time");
        check(used<=600*period,"after a slow stretch pacing returns to real time");
        // Any half-second window stays at or below real time (+1 frame jitter).
        Pacer p2;p2.origin=FakeClock::current;uint64_t f2=0;
        run(p2,f2,60,milliseconds(40));
        const auto window=run(p2,f2,30,microseconds(500));
        check(window>=30*period-period,"no catch-up burst right after a hitch");
    }
    {   // A single long hitch (loading) is not followed by a burst.
        Pacer pacer;pacer.origin=FakeClock::current;uint64_t frame=0;
        run(pacer,frame,60,microseconds(1000));
        FakeClock::current+=milliseconds(800);
        const auto used=run(pacer,frame,60,microseconds(1000));
        check(used>=60*period-period,"long hitch then 60 frames take ~one second");
    }
    {   // Fast-forward only while held; release resumes at real time.
        Pacer pacer;pacer.origin=FakeClock::current;uint64_t frame=0;
        pacer.press();
        const auto fast=run(pacer,frame,600,microseconds(2000));
        const auto cap=std::chrono::duration_cast<FakeClock::duration>(viewer_pacing::fast_period);
        check(fast>=599*cap && fast<=600*cap,"held fast-forward on a fast host is capped at 3x real time");
        check(3*fast>=600*period-period && 3*fast<=600*period+period,"600 capped frames take a third of their real time");
        const auto slow=run(pacer,frame,600,microseconds(8000));
        check(slow==600*microseconds(8000),"a host slower than 3x fast-forwards as fast as it can");
        pacer.release();
        const auto after=run(pacer,frame,600,microseconds(2000));
        check(after>=600*period-period && after<=600*period,"release returns to real time without burst");
    }
    {   // F8 in a restarted player can restore a frame minutes ahead.
        Pacer pacer;uint64_t frame=0;
        run(pacer,frame,30,microseconds(1000));
        const auto now=FakeClock::current;
        const uint64_t restored=frame+19300;
        pacer.snapshot_loaded();
        check(pacer.deadline(restored,now)==now,"forward F8 presents immediately");
        check(pacer.deadline(restored+1,now)==now+period,"next frame follows the restored timeline");
        check(pacer.deadline(restored+1,now)==now+period,"presenting the same frame preserves its deadline");
        pacer.snapshot_loaded();
        check(pacer.deadline(restored-100,now)==now,"backward F8 presents immediately");
        check(pacer.deadline(restored-99,now)==now+period,"backward F8 resumes at real time");
    }
    {   // A viewer started from a command-line snapshot first sees the restored frame.
        Pacer pacer;const auto now=FakeClock::current;
        pacer.snapshot_loaded();
        check(pacer.deadline(19300,now)==now,"an initial restored frame presents immediately");
    }
    {   // A player holding fast-forward during F8 stays unpaced until key-up.
        Pacer pacer;const auto now=FakeClock::current;
        pacer.press();pacer.snapshot_loaded();
        const auto cap=std::chrono::duration_cast<FakeClock::duration>(viewer_pacing::fast_period);
        check(pacer.deadline(19300,now)==now && pacer.deadline(19301,now)==now+cap,"F8 preserves held fast-forward (3x timeline)");
        pacer.snapshot_loaded();
        check(pacer.deadline(400,now)==now && pacer.deadline(401,now)==now+cap,"F8 during fast-forward restarts the fast timeline, no stall");
        pacer.release();
        check(pacer.deadline(19302,now)==now && pacer.deadline(19303,now)==now+period,"release after F8 resumes normal pacing");
    }
    {   // Frame numbers restarting (reload) rebase instead of stalling.
        Pacer pacer;pacer.origin=FakeClock::current;uint64_t frame=1000;
        run(pacer,frame,10,microseconds(1000));
        frame=0;
        const auto used=run(pacer,frame,60,microseconds(1000));
        check(used<=60*period && used>=59*period,"restarted frame numbers pace at real time");
    }
    { // present order switch: on unless the variable is exactly "0"
        check(viewer_pacing::present_on_time(nullptr),"present on time by default");
        check(viewer_pacing::present_on_time("1"),"present on time with 1");
        check(!viewer_pacing::present_on_time("0"),"0 selects the old order");
        check(viewer_pacing::present_on_time("00") && viewer_pacing::present_on_time(""),"only an exact 0 turns it off");
    }
    { // present order: quiet frames (5 ms) then an enemy-turn burst (13 ms) then quiet again,
      // 1 ms paint. Paint-then-wait shows the jump as one long gap; wait-then-paint keeps
      // every gap at one frame period. Both take the same wall time (same schedule).
        auto gaps=[](bool on_time,FakeClock::duration& worst,FakeClock::duration& used){
            Pacer pacer;pacer.origin=FakeClock::current;uint64_t frame=0;
            const auto start=FakeClock::current;FakeClock::time_point last{};bool have=false;worst={};
            for(int i=0;i<180;++i){
                const auto work=(i>=60 && i<120)?milliseconds(13):milliseconds(5);
                FakeClock::current+=work;++frame;
                auto pace=[&](){const auto due=pacer.deadline(frame,FakeClock::current);if(FakeClock::current<due)FakeClock::current=due;};
                if(on_time)pace();
                if(have && FakeClock::current-last>worst)worst=FakeClock::current-last;
                last=FakeClock::current;have=true;
                FakeClock::current+=milliseconds(1); // paint
                if(!on_time)pace();
            }
            used=FakeClock::current-start;
        };
        FakeClock::duration old_worst,old_used,new_worst,new_used;
        gaps(false,old_worst,old_used);gaps(true,new_worst,new_used);
        check(old_worst>=period+milliseconds(7),"paint-then-wait shows a burst start as a long gap");
        check(new_worst<=period,"wait-then-paint keeps every gap at one frame period");
        check(new_used>=old_used-period && new_used<=old_used+period,"both orders keep the same real-time schedule");
    }
    { // present order with frames that overrun: both orders drop debt the same way
        auto overruns=[](bool on_time){
            Pacer pacer;pacer.origin=FakeClock::current;uint64_t frame=0;
            for(int i=0;i<60;++i){
                FakeClock::current+=(i%10==5)?milliseconds(40):milliseconds(5);++frame;
                auto pace=[&](){const auto due=pacer.deadline(frame,FakeClock::current);if(FakeClock::current<due)FakeClock::current=due;};
                if(on_time)pace();
                FakeClock::current+=milliseconds(1);
                if(!on_time)pace();
            }
            return pacer.rebases;
        };
        check(overruns(true)==overruns(false) && overruns(true)>0,"overrunning frames rebase alike in both orders");
    }
    { // fast-forward drawing: about one picture per frame period, every frame otherwise
        using FastPaint=viewer_pacing::FastPaint<FakeClock>;
        FastPaint paint;
        int drawn=0;
        for(int i=0;i<60;++i){FakeClock::current+=milliseconds(16);if(paint.due(false,FakeClock::current))++drawn;}
        check(drawn==60 && paint.skipped==0,"normal speed draws every frame");
        // A screen limited to its refresh would hold each draw; fast-forward frames take 4 ms
        // of game work, so 250 run in one second, of which only every fifth is drawn.
        drawn=0;int frames=0;
        for(int i=0;i<250;++i){FakeClock::current+=milliseconds(4);++frames;if(paint.due(true,FakeClock::current))++drawn;}
        check(drawn>=45 && drawn<=61,"fast-forward draws at most about 60 pictures per second");
        check(paint.skipped==static_cast<uint64_t>(frames-drawn),"every undrawn fast-forward frame is counted");
        // Releasing fast-forward draws the very next frame.
        FakeClock::current+=milliseconds(1);
        check(paint.due(false,FakeClock::current),"releasing fast-forward draws the next frame at once");
    }
    if(failures){std::fprintf(stderr,"dev_window_pacing: %d failure(s)\n",failures);return EXIT_FAILURE;}
    std::puts("dev_window_pacing: all checks passed");
    return EXIT_SUCCESS;
}
