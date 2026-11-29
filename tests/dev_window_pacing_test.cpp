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

} // namespace

int main(){
    FakeClock::current=FakeClock::time_point{}+std::chrono::seconds(100);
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
        check(fast==600*microseconds(2000),"held fast-forward runs unpaced");
        pacer.release();
        const auto after=run(pacer,frame,600,microseconds(2000));
        check(after>=600*period-period && after<=600*period,"release returns to real time without burst");
    }
    {   // Frame numbers restarting (reload) rebase instead of stalling.
        Pacer pacer;pacer.origin=FakeClock::current;uint64_t frame=1000;
        run(pacer,frame,10,microseconds(1000));
        frame=0;
        const auto used=run(pacer,frame,60,microseconds(1000));
        check(used<=60*period && used>=59*period,"restarted frame numbers pace at real time");
    }
    if(failures){std::fprintf(stderr,"dev_window_pacing: %d failure(s)\n",failures);return EXIT_FAILURE;}
    std::puts("dev_window_pacing: all checks passed");
    return EXIT_SUCCESS;
}
