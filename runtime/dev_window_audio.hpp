#pragma once
#include "dev_window.h"
#include "dev_window_stretch.hpp"
#include "dev_window_tempo.hpp"
#ifdef _WIN32
#include <windows.h>
#include <mmreg.h>
#include <audioclient.h>
#else
// Linux/SteamOS: the same Playback logic with an SDL output (dev_window_sdl.cpp).
#include "dev_window_audio_compat.hpp"
#endif
#include <chrono>
#include <algorithm>
#include <array>
#include <cstdio>
#include <memory>
#include <string>

#ifdef _WIN32
struct IAudioClient;
struct IAudioRenderClient;
struct IMMDeviceEnumerator;
#endif

namespace viewer_audio {

#ifdef _WIN32
// A stream that is open on one output device.
struct OpenOutput {
    std::wstring device_id;
    IAudioClient* client=nullptr;
    IAudioRenderClient* render=nullptr;
    UINT32 capacity=0;
};
struct OutputRequests;

// The default output of Windows. Opening one can take Windows more than a second, and the game must not stand still for
// that: a helper thread opens the outputs, and it also releases them. The game thread only plays on an open one.
class WasapiOutput {
public:
    WasapiOutput()=default;
    // For tests: a list of authored devices in place of the real one.
    explicit WasapiOutput(IMMDeviceEnumerator* authored) : authored_devices(authored) {}
    WasapiOutput(const WasapiOutput&)=delete;
    WasapiOutput& operator=(const WasapiOutput&)=delete;
    ~WasapiOutput();
    // Never waits. E_PENDING: not open yet, ask again.
    HRESULT open(const WAVEFORMATEX& format, UINT32& capacity);
    // Another output is open and waits for us: headphones were plugged in, or the player chose another one. open()
    // changes over to it.
    bool has_replacement() const;
    HRESULT padding(UINT32& frames);
    HRESULT write(const int16_t* stereo, UINT32 frames);
    HRESULT start();
    HRESULT clear();
    void close();
private:
    IMMDeviceEnumerator* authored_devices=nullptr;
    std::shared_ptr<OutputRequests> requests; // shared with the helper thread
    OpenOutput output;                        // what the game plays on
};
#endif

struct PlaybackStats {
    unsigned long long input=0,output=0;  // guest frames received, frames written
    unsigned underruns=0;  // device found empty while sound was expected
    unsigned fades=0;      // input ran out; faded to silence instead of a click
    unsigned drops=0;      // retained input exceeded its bound and was skipped
    unsigned steps=0;      // stretch steps; tempo_sum/steps is the mean tempo
    double tempo_sum=0,tempo_min=0,tempo_max=0;
};

// All methods, including the mixer read, run on the viewer/guest thread.
// The device takes its own copy. There are no callbacks into guest state.
//
// The viewer calls present() every few milliseconds. Each call moves newly
// mixed guest frames into the stretcher and keeps about 62 ms queued in the
// endpoint. The stretch tempo comes from TempoGovernor: it follows the
// measured guest production rate with limited slew, trims toward a retained
// input cushion (100 ms by default) with a small bounded correction, and is
// smoothed per step. Short slowdowns therefore play slightly slow instead of
// garbled; a stall the cushion cannot cover fades out and rebuffers.
template<class Device, class Clock=std::chrono::steady_clock>
class Playback {
public:
    static constexpr UINT32 rate=33513982u/1024u;
    static constexpr UINT32 device_target=2048;  // queued endpoint frames, 62.6 ms
    static constexpr UINT32 start_level=1024;    // start the endpoint after 31 ms
    static constexpr UINT32 low_water=768;       // fade out below 23 ms without input
    static constexpr unsigned cushion_step=1638;                     // +50 ms per stall
    static constexpr unsigned max_cushion=5*cushion_step;            // at most +250 ms
    static constexpr std::chrono::milliseconds longest_window{200};  // of a speed measurement (normally 100 to 104 ms)
    static constexpr std::chrono::seconds longest_pause{15};         // before a refused output is tried again

    // Tuning from IVALICE_DEV_AUDIO_TUNING (defaults when unset or invalid).
    explicit Playback(Device& device) : Playback(device,environment_tuning()) {}
    Playback(Device& device,const TempoTuning& tuning)
        : device_(device),governor_(tuning),
          base_target_(Stretcher::lookahead+frames(tuning.cushion_ms)),slack_(frames(tuning.slack_ms)) {}
    const TempoGovernor& governor() const{return governor_;}
    unsigned retained() const{return stretch_.queued();}
    unsigned target_frames() const{return target();}
    Playback(const Playback&)=delete;
    Playback& operator=(const Playback&)=delete;
    ~Playback(){close();}
    bool enabled() const{return read_!=nullptr;}
    const PlaybackStats& stats() const{return stats_;}
    double rate_ratio() const{return rate_ratio_;}

    void enable(DevWindowReadAudio read){
        if(!read || read_)return;
        read_=read;
        std::fprintf(stderr,"DEV_WINDOW_AUDIO tuning %s\n",governor_.tuning().describe().c_str());
        open_default();
    }

    // The window loses the focus, a menu opens, fast-forward begins or a state is loaded. Stopping the device in the
    // middle of a wave is a click, so it still plays what it has (about 60 ms) and a short fade after it.
    void suspend(){
        if(!read_ || !active_)return;
        active_=false;
        if(started_){
            ending_=true;
            write_ending();
        }else{
            stop_device();
        }
    }

    void present(bool audible){
        if(!read_)return;
        if(!audible){suspend();finish_ending();return;}
        if(!limit_){
            if(Clock::now()<retry_at_ && !device_.has_replacement())return;
            if(!open_default())return;
        }
        const auto now=Clock::now();
        // Enough space to drain the pinned mixer's entire 8192-frame output
        // ring in one call, even after a long period without a viewer update.
        unsigned count=read_(samples_.data(),8192);
        if(!active_){restart(now);return;} // Drop pre-focus/pre-resume samples.
        if(count && rearm_){
            // First input after a stall: measure the speed afresh (the stall
            // itself is not "slow play") and let the governor follow it directly.
            window_start_=now;window_frames_=0;measured_=false;rearm_=false;armed_=false;
            governor_.rewarm();
        }
        if(count){
            // The first read was produced before `now`; count only later input.
            if(!armed_){arm_time_=now;arm_frames_=0;armed_=true;}
            else arm_frames_+=count;
            stats_.input+=count;
            if(stretch_.push(samples_.data(),count))++stats_.drops;
        }
        now_=now;
        measure(now,count);
        adapt(now,false);
        if(stretch_.queued()>target()+slack_){
            // Bounded drift: never let retained input (latency) grow without limit.
            stretch_.skip(stretch_.queued()-target());
            ++stats_.drops;
        }
        UINT32 queued=0;
        HRESULT hr=device_.padding(queued);
        if(FAILED(hr)){fail(hr);return;}
        if(device_.has_replacement()){change_output(queued);return;}
        ending_=false;
        if(started_ && playing_ && queued==0){
            // This thread was held up and the device fell silent. The sound fades in again, it does not start in the
            // middle of a wave.
            ++stats_.underruns;
            staged_pos_=staged_count_=0;
            stretch_.silence();
        }
        const UINT32 target=std::min(limit_,device_target);
        const UINT32 low=std::min(low_water,target/2);
        while(queued<target){
            if(staged_pos_==staged_count_ && !produce(queued<low))break;
            const UINT32 take=std::min<UINT32>(target-queued,staged_count_-staged_pos_);
            hr=device_.write(staged_.data()+2*staged_pos_,take);
            if(FAILED(hr)){fail(hr);return;}
            staged_pos_+=take;queued+=take;stats_.output+=take;
        }
        if(!started_ && queued>=std::min(target,start_level)){
            hr=device_.start();
            if(FAILED(hr)){fail(hr);return;}
            started_=has_played_=true;
        }
        if(now-reported_>=std::chrono::seconds(60)){report("periodic");reported_=now;}
    }

    void close(){
        if(read_ && stats_.output)report("close");
        if(limit_)device_.close();
        limit_=0;
        read_=nullptr;
        active_=started_=ending_=false;
    }
private:
    void stop_device(){
        ending_=false;
        started_=false;
        const HRESULT hr=device_.clear();
        if(FAILED(hr))fail(hr);
    }
    // The rest of the present block, then the fade. Both fit: the device holds 200 ms. A smaller one gets no fade.
    // After a stall the sound has faded already.
    void write_ending(){
        UINT32 queued=0;
        HRESULT hr=device_.padding(queued);
        if(FAILED(hr)){fail(hr);return;}
        const UINT32 rest=staged_count_-staged_pos_;
        if(queued+rest+Stretcher::overlap>limit_){stop_device();return;}
        if(rest)hr=device_.write(staged_.data()+2*staged_pos_,rest);
        const UINT32 fade=stretch_.faded()?0:stretch_.fade_out(staged_.data());
        staged_pos_=staged_count_=0;
        if(fade && !FAILED(hr))hr=device_.write(staged_.data(),fade);
        if(FAILED(hr)){fail(hr);return;}
        stats_.output+=rest+fade;
    }
    // Called while nothing may be heard: the device stops as soon as it has played the fade.
    void finish_ending(){
        if(!ending_)return;
        UINT32 queued=0;
        const HRESULT hr=device_.padding(queued);
        if(FAILED(hr)){fail(hr);return;}
        if(queued==0)stop_device();
    }
    // Another output is open already. This one ends with a fade, then the sound goes on over there from the same place
    // and fades in. The game's samples are kept, so nothing is lost and the speed measurement notices nothing.
    void change_output(UINT32 queued){
        if(started_ && !ending_){
            ending_=true;
            write_ending();
            return;
        }
        if(started_ && queued)return; // still playing the fade
        if(!open_default())return;
        std::fprintf(stderr,"DEV_WINDOW_AUDIO moved to the new default output\n");
        started_=ending_=false;
        staged_pos_=staged_count_=0;
        stretch_.silence();
    }
    void restart(typename Clock::time_point now){
        active_=true;playing_=false;
        ending_=false; // a device that still plays its fade goes on; the new sound follows it
        stretch_.reset();
        governor_.reset();measured_=rearm_=armed_=false;
        staged_pos_=staged_count_=0;
        window_start_=now;window_frames_=0;
        if(reported_==typename Clock::time_point{})reported_=now;
    }
    // Feed-forward: guest frames received per wall second, relative to the
    // nominal rate (about 0.57 in a 34 fps battle). Smoothed over ~0.4 s.
    void measure(typename Clock::time_point now,unsigned count){
        window_frames_+=count;
        const auto elapsed=now-window_start_;
        if(elapsed<std::chrono::milliseconds(100))return;
        if(elapsed>longest_window){ // nobody looked for a while: that says nothing about the speed of the game
            window_start_=now;window_frames_=0;
            return;
        }
        const double seconds=std::chrono::duration<double>(elapsed).count();
        const double ratio=std::clamp(window_frames_/(seconds*rate),Stretcher::min_tempo,2.0);
        rate_ratio_=measured_?rate_ratio_+(ratio-rate_ratio_)*0.3:ratio; // first window: take it directly
        measured_=true;
        window_start_=now;window_frames_=0;
        // While faded and rebuffering, production says nothing about the speed
        // to play at; keep the pre-stall estimate instead of dragging it down.
        if(playing_)governor_.observe(rate_ratio_,seconds);
    }
    // Slew-limited speed estimate with a small bounded correction toward the
    // retained-input target, smoothed per step (see dev_window_tempo.hpp).
    double tempo(){
        const double level=static_cast<double>(stretch_.queued())/target()-1.0;
        return governor_.next(level);
    }
    // Retained-input target: the tuned cushion, plus 50 ms after each stall
    // (up to 250 ms more latency) so a machine with long frame hitches stops
    // fading; the extra shrinks again after 15 s without one.
    unsigned target() const{return base_target_+cushion_;}
    // Input needed to (re)start after a fade: a share of the cushion, so the
    // silence after a stall stays short.
    unsigned resume_level() const{
        return Stretcher::lookahead+static_cast<unsigned>(governor_.tuning().resume_fraction*(target()-Stretcher::lookahead));
    }
    static unsigned frames(double ms){return static_cast<unsigned>(ms*rate/1000.0+0.5);}
    static TempoTuning environment_tuning(){
        TempoTuning tuning;
        char text[512]={0};size_t size=0;
        if(getenv_s(&size,nullptr,0,"IVALICE_DEV_AUDIO_TUNING") || !size)return tuning;
        if(size>sizeof(text) || getenv_s(&size,text,sizeof(text),"IVALICE_DEV_AUDIO_TUNING")){
            std::fprintf(stderr,"DEV_WINDOW_AUDIO tuning rejected (too long); using defaults\n");return tuning;
        }
        std::string error;
        if(!tuning.parse(text,&error))std::fprintf(stderr,"DEV_WINDOW_AUDIO tuning rejected (%s); using defaults\n",error.c_str());
        return tuning;
    }
    void adapt(typename Clock::time_point now,bool stalled){
        if(stalled){
            cushion_=std::min(max_cushion,cushion_+cushion_step);
            calm_since_=now;
        }else if(cushion_ && now-calm_since_>=std::chrono::seconds(15)){
            cushion_-=std::min(cushion_,cushion_step/2);
            calm_since_=now;
        }
    }
    // Stage the next output block. Returns false when nothing should be
    // written yet (waiting for input).
    bool produce(bool running_low){
        staged_pos_=staged_count_=0;
        if(!playing_){
            if(stretch_.queued()<resume_level())return false; // rebuffer before (re)starting
            playing_=true;
            // Start from the speed measured while buffering, not a default of
            // 1.0: the higher of the window estimate and the average since
            // input (re)appeared, so one hitch in the first window cannot
            // start the sound deeply stretched. Too high is corrected by the
            // cushion-at-risk rule.
            const double since=std::chrono::duration<double>(now_-arm_time_).count();
            const double average=since>=0.05?arm_frames_/(since*rate):0.0;
            if(measured_ || average>0)governor_.observe(std::max(measured_?rate_ratio_:0.0,average),0.0);
        }
        if(stretch_.ready()){
            const double used=stretch_.step(tempo(),staged_.data());
            staged_count_=Stretcher::stride;
            stats_.tempo_min=stats_.steps?std::min(stats_.tempo_min,used):used;
            stats_.tempo_max=stats_.steps?std::max(stats_.tempo_max,used):used;
            stats_.tempo_sum+=used;++stats_.steps;
            return true;
        }
        if(running_low && started_){
            // Input stalled (for example a long load). Fade the pending sound
            // out and wait for a full input target before fading back in.
            playing_=false;rearm_=true;
            if(stretch_.faded())return false;
            staged_count_=stretch_.fade_out(staged_.data());
            ++stats_.fades;
            adapt(now_,true);
            return true;
        }
        return false;
    }
    void report(const char* when){
        const double mean=stats_.steps?stats_.tempo_sum/stats_.steps:0.0;
        std::fprintf(stderr,"DEV_WINDOW_AUDIO %s input_frames=%llu output_frames=%llu underruns=%u fades=%u drops=%u "
                     "tempo_mean=%.3f tempo_min=%.3f tempo_max=%.3f cushion_ms=%.0f target_ms=%.0f speed=%.3f\n",when,
                     stats_.input,stats_.output,stats_.underruns,stats_.fades,stats_.drops,mean,stats_.tempo_min,
                     stats_.tempo_max,1000.0*cushion_/rate,1000.0*target()/rate,governor_.speed());
    }
    // Returns false while there is no answer yet, and when there is no output.
    bool open_default(){
        const WAVEFORMATEX format{WAVE_FORMAT_PCM,2,rate,rate*4,4,16,0};
        UINT32 capacity=0;
        const auto asked=Clock::now();
        HRESULT hr=device_.open(format,capacity);
        if(hr==E_PENDING)return false; // a helper thread is at it; the next present() asks again
        if(FAILED(hr) || capacity==0){
            fail(FAILED(hr)?hr:E_UNEXPECTED);
            // An output without a helper thread (SDL) holds up the game until it has an answer, and that can take a
            // second. So asking again may cost at most a twentieth of the time. An answer can also take hours, when the
            // computer slept in the meantime; the sound must not stay away for that.
            const auto answered=Clock::now();
            retry_at_=std::max(retry_at_,std::min(answered+20*(answered-asked),answered+longest_pause));
            return false;
        }
        limit_=capacity;
        return true;
    }
    void fail(HRESULT hr){
        const bool was_open=limit_!=0;
        device_.close(); // Includes partially initialized devices.
        active_=started_=playing_=ending_=false;
        limit_=0;
        const bool is_gone=hr==AUDCLNT_E_DEVICE_INVALIDATED || hr==HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
        // Another program has the device for itself, or the sound service is still starting.
        const bool is_busy=hr==AUDCLNT_E_DEVICE_IN_USE || hr==AUDCLNT_E_SERVICE_NOT_RUNNING;
        // An output that has played comes back after any error (sleep, other headphones, the sound service starting
        // again). One that never worked is not tried again.
        if(is_gone || is_busy || has_played_){
            if(was_open && !is_gone)
                std::fprintf(stderr,"DEV_WINDOW_AUDIO lost hr=0x%08lx\n",
                             static_cast<unsigned long>(static_cast<uint32_t>(hr)));
            // The next focused presentation retries the current default output.
            retry_at_=Clock::now()+std::chrono::seconds(1);
            return;
        }
        std::fprintf(stderr,"DEV_WINDOW_AUDIO disabled hr=0x%08lx\n",static_cast<unsigned long>(static_cast<uint32_t>(hr)));
        read_=nullptr;
    }
    Device& device_;
    TempoGovernor governor_;
    unsigned base_target_,slack_;
    typename Clock::time_point retry_at_{},window_start_{},reported_{},calm_since_{},now_{},arm_time_{};
    double arm_frames_=0;bool armed_=false;  // input since playback (re)armed, for the start-up estimate
    unsigned cushion_=0;
    DevWindowReadAudio read_=nullptr;
    UINT32 limit_=0;
    bool has_played_=false; // the device has started at least once
    bool ending_=false;     // suspended, but the device still plays the end of the sound
    bool active_=false,started_=false,playing_=false,measured_=false,rearm_=false;
    double rate_ratio_=1.0,window_frames_=0;
    Stretcher stretch_;
    unsigned staged_pos_=0,staged_count_=0;
    PlaybackStats stats_;
    std::array<int16_t,Stretcher::stride*2> staged_{};
    std::array<int16_t,8192*2> samples_{};
};
} // namespace viewer_audio
