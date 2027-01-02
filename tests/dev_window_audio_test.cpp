// No hardware endpoint exists in this fixture. All samples, device state and
// time are authored: a fake endpoint drains at the nominal rate while a fake
// guest mixer produces a tone at a chosen fraction of real time.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "dev_window_audio.hpp"
#include <cmath>
#include <cstdlib>
#include <vector>

#define CHECK(x) do {if(!(x)){std::fprintf(stderr,"window audio check failed at %d: %s\n",__LINE__,#x);std::exit(1);}} while(0)
enum class Failure { none,open,padding,write,start,clear };
struct FakeOutput {
    Failure failure=Failure::none;
    UINT32 capacity=6545,queued=0;
    unsigned opens=0,starts=0,clears=0,closes=0,writes=0;
    bool running=false,record=false;
    HRESULT open_error=S_OK, padding_error=S_OK;
    std::vector<int16_t> last,played;
    HRESULT open(const WAVEFORMATEX& fmt,UINT32& frames){
        ++opens;
        CHECK(fmt.wFormatTag==WAVE_FORMAT_PCM && fmt.nChannels==2 && fmt.wBitsPerSample==16);
        CHECK(fmt.nSamplesPerSec==32728 && fmt.nAvgBytesPerSec==130912 && fmt.nBlockAlign==4 && !fmt.cbSize);
        frames=capacity;
        return failure==Failure::open?E_FAIL:open_error;
    }
    bool has_replacement() const{return false;}
    HRESULT padding(UINT32& frames){frames=queued;return failure==Failure::padding?E_FAIL:padding_error;}
    HRESULT write(const int16_t* data,UINT32 frames){
        const UINT32 ending=viewer_audio::Stretcher::sequence; // suspend() finishes the present block and fades
        CHECK(frames && queued+frames<=capacity && queued+frames<=2048+ending);
        if(failure==Failure::write)return E_FAIL;
        last.assign(data,data+2*frames);queued+=frames;++writes;
        if(record)played.insert(played.end(),data,data+2*frames);
        return S_OK;
    }
    HRESULT start(){if(failure==Failure::start)return E_FAIL;CHECK(!running);running=true;++starts;return S_OK;}
    HRESULT clear(){if(failure==Failure::clear)return E_FAIL;running=false;queued=0;++clears;return S_OK;}
    void close(){running=false;queued=0;++closes;}
};

struct TestClock {
    using time_point=std::chrono::steady_clock::time_point;
    inline static time_point current{};
    static time_point now(){return current;}
};
using Player=viewer_audio::Playback<FakeOutput,TestClock>;
constexpr double rate=32728.0,pi=3.14159265358979323846;

// Fake guest mixer: a continuous 440 Hz tone, `pending` frames available.
static unsigned pending,reads;
static unsigned long long phase;
static unsigned read_pcm(int16_t* out,unsigned limit){
    CHECK(limit==8192);++reads;
    const unsigned count=std::min(pending,limit);
    for(unsigned i=0;i<count;++i,++phase){
        const auto v=static_cast<int16_t>(std::lround(12000*std::sin(2*pi*440*static_cast<double>(phase)/rate)));
        out[2*i]=v;out[2*i+1]=static_cast<int16_t>(-v);
    }
    pending-=count;return count;
}

// Advance authored wall time in 4 ms viewer polls. The endpoint consumes at
// the nominal rate; the guest produces `speed` times real time, optionally in
// whole-frame bursts (about 547 frames per guest frame).
struct Simulation {
    FakeOutput device;
    Player player{device};
    double produced=0,consumed=0;
    unsigned burst=0;
    double burst_pending=0;
    double hitch_every=0,hitch=0,clock=0; // optional periodic production pauses
    bool trace=false;std::vector<double> tempos; // governor tempo after each 4 ms poll
    unsigned empty_polls=0,starving_polls=0;     // polls with the endpoint empty / nearly empty
    explicit Simulation(){player.enable(read_pcm);}
    explicit Simulation(const viewer_audio::TempoTuning& tuning) : player(device,tuning){player.enable(read_pcm);}
    void run(double seconds,double speed){
        const auto tick=std::chrono::milliseconds(4);
        for(double t=0;t<seconds;t+=0.004){
            clock+=0.004;
            const bool paused=hitch_every>0 && std::fmod(clock,hitch_every)<hitch;
            TestClock::current+=tick;
            if(device.running){
                consumed+=rate*0.004;
                const auto take=static_cast<UINT32>(consumed);consumed-=take;
                device.queued-=std::min(device.queued,take);
            }
            if(!paused)produced+=rate*0.004*speed;
            const auto whole=static_cast<unsigned>(produced);produced-=whole;
            if(burst){
                burst_pending+=whole;
                while(burst_pending>=burst){pending+=burst;burst_pending-=burst;}
            }else pending+=whole;
            player.present(true);
            if(trace)tempos.push_back(player.governor().tempo());
            if(device.running && device.queued==0)++empty_polls; // the listener hears silence
            if(device.running && device.queued<128)++starving_polls;
        }
    }
};

// Longest run of near-silent output frames (a gap the listener hears). The
// test tone crosses zero in under one frame, so >= 8 quiet frames is a gap.
static size_t longest_quiet(const std::vector<int16_t>& stereo){
    size_t longest=0,run=0;
    for(size_t i=0;2*i<stereo.size();++i){
        run=std::abs(stereo[2*i])<500?run+1:0;
        longest=std::max(longest,run);
    }
    return longest;
}
static double largest_tempo_change(const std::vector<double>& tempos){
    double largest=0;
    for(size_t i=1;i<tempos.size();++i)largest=std::max(largest,std::abs(tempos[i]-tempos[i-1]));
    return largest;
}

static double frequency(const std::vector<int16_t>& stereo,size_t first){
    unsigned crossings=0;size_t frames=stereo.size()/2-first;
    for(size_t i=first+1;i<first+frames;++i)if(stereo[2*(i-1)]<0 && stereo[2*i]>=0)++crossings;
    return crossings*rate/frames;
}
static int largest_step(const std::vector<int16_t>& stereo){
    int largest=0;
    for(size_t i=1;2*i<stereo.size();++i)largest=std::max(largest,std::abs(stereo[2*i]-stereo[2*(i-1)]));
    return largest;
}

static void check_speed(double speed,unsigned burst){
    pending=0;
    Simulation sim;sim.burst=burst;
    sim.run(3,speed);  // settle the rate estimate
    const auto before=sim.player.stats();
    sim.device.record=true;
    sim.run(20,speed);
    const auto& after=sim.player.stats();
    std::printf("speed %.2f burst %u: underruns %u->%u fades %u->%u drops %u->%u rate %.3f\n",speed,burst,
                before.underruns,after.underruns,before.fades,after.fades,before.drops,after.drops,sim.player.rate_ratio());
    // Smooth: the endpoint never ran dry and nothing faded or was skipped,
    // including while the rate estimate converged at the start.
    CHECK(after.underruns==0 && after.fades==0 && after.drops==0);
    // The endpoint received real-time output for the whole period.
    const double written=static_cast<double>(after.output-before.output);
    CHECK(std::abs(written-20*rate)<0.01*20*rate);
    // Bounded latency: retained input stayed near its target (no drift).
    const double steps=after.steps-before.steps;
    const double mean=(after.tempo_sum-before.tempo_sum)/steps;
    CHECK(std::abs(mean-speed)<0.02*speed+0.005);
    CHECK(std::abs(sim.player.rate_ratio()-speed)<(burst?0.2*speed:0.05)); // bursts make the estimate noisy
    // Same pitch, no clicks: a 440 Hz tone moves at most 1013 per sample.
    CHECK(std::abs(frequency(sim.device.played,0)-440)<3);
    CHECK(largest_step(sim.device.played)<1600);
    std::printf("speed %.2f burst %u: tempo %.3f, %u steps, 0 underruns\n",speed,burst,mean,static_cast<unsigned>(steps));
}

static void check_speed_changes(){
    // Field (56 fps) -> battle (34 fps) -> heavy moment -> field, in whole
    // guest frames: the estimate follows without gaps, fades or skips.
    pending=0;
    Simulation sim;sim.burst=547;
    sim.device.record=true;
    for(double speed:{0.94,0.57,0.40,0.57,0.94,1.0})sim.run(4,speed);
    const auto& stats=sim.player.stats();
    CHECK(stats.underruns==0 && stats.fades==0 && stats.drops==0);
    CHECK(largest_step(sim.device.played)<1600);
    CHECK(std::abs(frequency(sim.device.played,32728)-440)<3);
}

static void check_hitches(){
    // A loaded machine: 28 fps in whole guest frames, with a 250 ms frame
    // hitch every 2 s. The first hitches fade; the cushion then grows until
    // they are covered, and latency stays bounded.
    pending=0;
    Simulation sim;sim.burst=547;sim.hitch_every=2.0;sim.hitch=0.25;
    sim.run(20,28/59.83);
    const auto early=sim.player.stats();
    CHECK(early.fades>=1 && early.fades<=6 && early.underruns==0);
    sim.device.record=true;
    sim.run(20,28/59.83);
    const auto& late=sim.player.stats();
    std::printf("hitches: fades %u then %u, drops %u\n",early.fades,late.fades-early.fades,late.drops);
    CHECK(late.fades-early.fades<=1 && late.underruns==0 && late.drops==0);
    CHECK(largest_step(sim.device.played)<1600);
}

static void check_stall(){
    pending=0;
    Simulation sim;
    sim.run(3,0.6);
    CHECK(sim.player.stats().underruns==0 && sim.player.stats().fades==0);
    sim.device.record=true;
    sim.run(1.5,0);   // guest stops producing (for example a long load)
    const auto& stalled=sim.player.stats();
    CHECK(stalled.fades==1 && stalled.underruns==0);
    // The sound faded to silence instead of stopping mid-wave.
    const auto& tail=sim.device.played;
    CHECK(tail.size()>=2 && std::abs(tail[tail.size()-2])<=12000/256+2);
    CHECK(largest_step(tail)<1600);
    sim.run(5,0.6);   // production resumes: rebuffer, fade in, continue
    const auto& resumed=sim.player.stats();
    CHECK(resumed.fades==1 && resumed.underruns==0 && resumed.drops==0);
    CHECK(largest_step(sim.device.played)<1600);
}

static void check_drift_bound(){
    // A guest faster than the endpoint (or a slow endpoint clock) cannot
    // grow latency without bound: tempo rises above 1 and input stays capped.
    pending=0;
    Simulation sim;
    sim.run(10,1.08);
    CHECK(sim.player.stats().drops==0 && sim.player.stats().underruns==0);
    CHECK(sim.player.stats().tempo_max>1.05);
    // A sudden flood (e.g. a long viewer pause with the mixer ring full) is
    // trimmed back to the target instead of being played late.
    pending=8192;TestClock::current+=std::chrono::milliseconds(4);sim.player.present(true);
    pending=8192;TestClock::current+=std::chrono::milliseconds(4);sim.player.present(true);
    CHECK(sim.player.stats().drops>=1);
}

static void check_endpoint_recovery(){
    pending=0;
    FakeOutput device;
    Player player(device);
    player.enable(read_pcm);player.present(true);
    pending=4096;player.present(true);CHECK(device.running);

    device.padding_error=AUDCLNT_E_DEVICE_INVALIDATED;
    pending=64;player.present(true);
    CHECK(player.enabled() && device.closes==1 && !device.running);
    device.padding_error=S_OK;
    device.open_error=HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    const unsigned before=reads;
    for(unsigned i=0;i<10;++i)player.present(true);
    CHECK(device.opens==1 && reads==before);
    TestClock::current+=std::chrono::seconds(1);
    player.present(true);player.present(true);
    CHECK(device.opens==2 && device.closes==2 && reads==before);

    device.open_error=S_OK;
    TestClock::current+=std::chrono::seconds(1);
    player.present(false);
    CHECK(device.opens==2);
    pending=8192;player.present(true);
    CHECK(device.opens==3 && reads==before+1 && !device.queued && !pending); // stale ring dropped
    pending=4096;player.present(true);
    CHECK(device.running && device.starts==2);
    player.close();player.close();CHECK(device.closes==3);
}

// Any error of an output that has played: silence for a second, then sound again, never silence for good.
static void check_recovery_after_playing(Failure failure){
    pending=0;
    FakeOutput device;
    Player player(device);
    player.enable(read_pcm);player.present(true);
    pending=4096;player.present(true);CHECK(device.running);

    device.failure=failure;
    device.queued=0; // all played: the next call has to write
    pending=4096;player.present(true);player.suspend();
    device.queued=0;player.present(false); // the fade has been played: the device is stopped
    CHECK(player.enabled() && device.closes==1 && !device.running);
    device.failure=Failure::open; // the new output is not ready yet
    TestClock::current+=std::chrono::seconds(1);
    player.present(true);
    CHECK(player.enabled() && device.opens==2 && device.closes==2);

    device.failure=Failure::none;
    TestClock::current+=std::chrono::seconds(1);
    player.present(true); // what was mixed meanwhile is dropped
    pending=4096;player.present(true);
    CHECK(device.opens==3 && device.running && device.queued);
}

static void check_lifecycle(){
    pending=0;
    FakeOutput device;
    {
        Player player(device);
        pending=99;player.present(true);player.suspend();
        CHECK(!reads && !device.opens && pending==99);
        player.enable(read_pcm);player.present(true); // discard the pre-focus ring
        CHECK(reads==1 && !device.queued && !pending);
        pending=3000;player.present(true);
        CHECK(!device.queued && !device.running);     // still buffering input (start needs ~103 ms)
        pending=2000;player.present(true);
        CHECK(device.queued>=1024 && device.queued<=2048 && device.running && device.starts==1);
        CHECK(std::abs(device.last.front())<=12000 && device.last.front()==-device.last[1]);
        pending=8192;player.present(true);CHECK(device.queued==2048); // endpoint never overfilled
        const unsigned writes=device.writes;
        player.present(true);CHECK(device.writes==writes);           // full: nothing written
        player.present(false);player.suspend();CHECK(!device.clears && device.queued>2048 && device.running); // the fade
        device.queued=0;player.present(false);CHECK(device.clears==1 && !device.running);
        const unsigned ended=device.writes;
        pending=8192;player.present(false);CHECK(pending==8192);
        player.present(true);CHECK(!pending && !device.queued && device.writes==ended);
        pending=4096;player.present(true);CHECK(device.running && device.starts==2);
    }
    CHECK(device.closes==1 && !device.queued && !device.running);

    FakeOutput small_device;small_device.capacity=128;
    Player low_capacity(small_device);
    low_capacity.enable(read_pcm);low_capacity.present(true);
    pending=4096;low_capacity.present(true);CHECK(small_device.queued==128 && small_device.running);
    low_capacity.close();low_capacity.close();CHECK(small_device.closes==1);

    for(Failure failure:{Failure::open,Failure::padding,Failure::write,Failure::start}){
        FakeOutput bad;bad.failure=failure;
        Player player(bad);
        player.enable(read_pcm);player.present(true);pending=4096;player.present(true);player.suspend();
        unsigned before=reads;player.present(true);player.close();
        CHECK(!player.enabled() && reads==before && bad.opens==1 && bad.closes==1 && !bad.running);
    }
}

// The owner's case: 60 fps -> 42 fps (70% speed) for one second -> 60 fps,
// produced in whole guest frames. The sound should only slow down slightly:
// no fade, no gap, no click, no extreme stretch, gentle tempo changes.
static void check_dip(double speed,double seconds){
    pending=0;
    Simulation sim;sim.burst=547;
    sim.run(4,1.0);
    const auto before=sim.player.stats();
    sim.device.record=true;sim.trace=true;
    sim.run(seconds,speed);
    sim.run(5,1.0);
    const auto& after=sim.player.stats();
    const double low=*std::min_element(sim.tempos.begin(),sim.tempos.end());
    const double high=*std::max_element(sim.tempos.begin(),sim.tempos.end());
    std::printf("dip to %.2f for %.1f s: tempo %.3f..%.3f, largest change per 4 ms %.4f, fades %u, longest quiet %zu frames, "
                "retained %.0f ms\n",speed,seconds,low,high,largest_tempo_change(sim.tempos),after.fades-before.fades,
                longest_quiet(sim.device.played),1000.0*sim.player.retained()/rate);
    CHECK(after.fades==before.fades && after.underruns==0 && after.drops==before.drops);
    CHECK(sim.empty_polls==0);              // continuous: the endpoint never ran dry
    CHECK(low>=0.88*speed && low<=0.95);   // it slows down, at most the normal correction below the game
    CHECK(high<=1.12);                      // gentle catch-up afterwards
    CHECK(largest_tempo_change(sim.tempos)<0.03);
    CHECK(longest_quiet(sim.device.played)<8);
    CHECK(largest_step(sim.device.played)<1600);
    CHECK(std::abs(frequency(sim.device.played,0)-440)<3);
}

// Short production spikes (frame hitches) at full speed are covered by the
// cushion without a fade or gap. A 50 ms hitch barely moves the tempo; a
// 90 ms one nearly empties the 100 ms cushion and briefly slows to ~0.75.
static void check_spikes(double hitch,double lowest){
    pending=0;
    Simulation sim;sim.burst=547;sim.hitch_every=1.5;sim.hitch=hitch;
    sim.run(3,1.0);
    const auto before=sim.player.stats();
    sim.device.record=true;sim.trace=true;
    sim.run(15,1.0);
    const auto& after=sim.player.stats();
    const double low=*std::min_element(sim.tempos.begin(),sim.tempos.end());
    std::printf("%.0f ms spikes every 1.5 s: tempo min %.3f, fades %u, longest quiet %zu frames\n",1000*hitch,low,
                after.fades-before.fades,longest_quiet(sim.device.played));
    CHECK(after.fades==before.fades && after.underruns==0 && sim.empty_polls==0);
    CHECK(low>=lowest);
    CHECK(longest_quiet(sim.device.played)<8 && largest_step(sim.device.played)<1600);
}

// Hitches from the very first second: start-up (warm-up) must not be yanked
// to a deep stretch by one window that happened to contain a hitch.
static void check_hitches_from_start(double hitch,double lowest){
    pending=0;
    Simulation sim;sim.burst=547;sim.hitch_every=1.5;sim.hitch=hitch;
    sim.device.record=true;
    sim.run(10,1.0);
    const auto& stats=sim.player.stats();
    std::printf("%.0f ms hitches from start: tempo %.3f..%.3f, fades %u\n",1000*hitch,stats.tempo_min,stats.tempo_max,stats.fades);
    CHECK(stats.fades==0 && stats.underruns==0 && stats.tempo_min>=lowest);
    CHECK(largest_step(sim.device.played)<1600);
}

// A long stall cannot be bridged. The old controller first stretched the last
// 60 ms of sound toward 0.2x (garbled); now the tempo stays near normal, the
// sound fades out once, stays silent, and comes back soon after production
// resumes, without clicks.
static void check_long_stall(){
    pending=0;
    Simulation sim;sim.burst=547;
    sim.run(4,1.0);
    const auto before=sim.player.stats();
    sim.device.record=true;sim.trace=true;
    sim.run(1.5,0);
    const double low=*std::min_element(sim.tempos.begin(),sim.tempos.end());
    sim.empty_polls=0;
    sim.run(4,1.0);
    const auto& after=sim.player.stats();
    // Silence after production resumes, in wall time (4 ms polls with an empty endpoint).
    const double gap_ms=4.0*sim.empty_polls;
    std::printf("1.5 s stall: tempo min before the fade %.3f, fades %u, sound back %.0f ms after production resumed\n",low,
                after.fades-before.fades,gap_ms);
    CHECK(after.fades-before.fades==1 && after.underruns==0);
    CHECK(low>=0.8);              // no extreme stretching before the fade
    CHECK(gap_ms<=150);           // short rebuffer: about the resume share of the cushion
    CHECK(largest_step(sim.device.played)<1600);
}

static void check_tuning(){
    viewer_audio::TempoTuning t;
    std::string error;
    CHECK(t.parse("cushion_ms=120,min_tempo=0.4,slew_up_per_s=0.2",&error));
    CHECK(t.cushion_ms==120 && t.min_tempo==0.4 && t.slew_up_per_s==0.2 && t.max_tempo==1.5);
    CHECK(!t.parse("cushion_ms=120,bogus=1",&error) && error=="bogus=1" && t.cushion_ms==120);
    CHECK(!t.parse("min_tempo=0.05",&error) && t.min_tempo==0.4);       // below the stretcher's floor
    CHECK(!t.parse("cushion_ms=abc",&error) && !t.parse("cushion_ms",&error));
    CHECK(t.parse("",&error) && t.parse(nullptr,&error));
    viewer_audio::TempoTuning u;CHECK(u.parse(t.describe().c_str()) && u.describe()==t.describe());
    // Governor: slew-limited estimate, bounded correction, per-step smoothing.
    viewer_audio::TempoGovernor warm;                                  // start-up: first value direct, then fast slew
    warm.observe(1.0,0.1);warm.observe(0.5,0.1);CHECK(std::abs(warm.speed()-0.8)<1e-9);
    warm.observe(0.5,0.1);CHECK(std::abs(warm.speed()-0.6)<1e-9);
    viewer_audio::TempoTuning settled;CHECK(settled.parse("warmup_observations=0"));
    viewer_audio::TempoGovernor g(settled);
    g.observe(1.0,0.1);CHECK(g.speed()==1.0);
    g.observe(0.5,0.1);CHECK(std::abs(g.speed()-0.95)<1e-9);          // -0.5/s for 0.1 s
    g.observe(1.5,0.1);CHECK(std::abs(g.speed()-0.985)<1e-9);         // +0.35/s for 0.1 s
    double tempo=0;for(int i=0;i<200;++i)tempo=g.next(-1.0);           // nearly empty, game speed known
    CHECK(std::abs(tempo-0.985*0.92)<1e-6 && g.at_risk());            // only -8%, never toward 0.2
    for(int i=0;i<200;++i)tempo=g.next(+3.0);
    CHECK(std::abs(tempo-0.985*1.08)<1e-6 && !g.at_risk());           // at most +8% when over-full
    g.observe(0.6,0.1);CHECK(std::abs(g.speed()-0.935)<1e-9);         // the game slows: normal slew
    for(int i=0;i<200;++i)tempo=g.next(-0.3);
    CHECK(std::abs(tempo-0.935*0.92)<1e-6 && !g.at_risk());           // cushion 30% low: estimate still rules
    for(int i=0;i<200;++i)tempo=g.next(-0.6);                          // cushion at risk: follow the measurement
    CHECK(std::abs(tempo-0.6*0.92)<1e-6 && g.at_risk());
    g.observe(0.6,0.1);CHECK(std::abs(g.speed()-(0.935-0.12))<1e-9);  // and the estimate falls faster
    const double before=g.tempo();g.next(+3.0);
    CHECK(std::abs(g.tempo()-before)<=0.025+1e-12);                   // per-step change is capped
    viewer_audio::TempoGovernor floor;floor.observe(0.1,0.1);CHECK(floor.speed()==0.35 && floor.next(-1)>=0.35);
    // Custom cushion reaches the player.
    viewer_audio::TempoTuning big;CHECK(big.parse("cushion_ms=150"));
    FakeOutput device;Player player(device,big);
    CHECK(player.target_frames()==viewer_audio::Stretcher::lookahead+4909);
}

int main(){
    check_tuning();
    check_lifecycle();
    check_endpoint_recovery();
    for(const Failure failure:{Failure::padding,Failure::write,Failure::clear})check_recovery_after_playing(failure);
    for(double speed:{1.0,0.94,0.57,0.35})check_speed(speed,0);
    check_speed(0.57,547);  // whole guest frames at a time
    check_speed(1.0,547);
    check_speed_changes();
    check_hitches();
    check_stall();
    check_drift_bound();
    check_dip(0.70,1.0);   // 60 -> 42 fps for 1 s (the owner's report)
    check_dip(0.75,2.0);   // 45 fps for 2 s
    check_spikes(0.05,0.82);
    check_spikes(0.09,0.70);
    check_hitches_from_start(0.05,0.72);   // old controller: 0.29
    check_hitches_from_start(0.09,0.68);   // old controller: 0.20 and a fade
    check_long_stall();
    std::puts("window audio format, bounds, resume, failures, slow-guest stretching, stalls, drift, dips, spikes and tuning PASS");
    return 0;
}
