#pragma once
/* Original, portable speed readout for the development viewers.
 * Counts completed guest frames against wall time and reports about twice a
 * second. Host-side only: it reads the presented frame number, nothing else. */
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cwchar>

namespace viewer_speed {

constexpr double ds_fps=59.8261; // 33513982 Hz / (6 * 355 * 263) cycles per frame

struct Reading {double fps=0,percent=0;};

template<class Clock=std::chrono::steady_clock>
class Meter {
public:
    // Call often with the latest completed frame number. Returns true when a
    // new reading (covering at least `period`) is ready.
    bool sample(uint64_t frame,typename Clock::time_point now,Reading& out){
        // A loaded save state continues at its own frame number, minutes before or after this one.
        const bool has_jumped=frame<last_frame_ || frame-last_frame_>most_frames_between_calls;
        last_frame_=frame;
        if(!started_ || has_jumped){start_=now;start_frame_=frame;started_=true;return false;}
        const auto elapsed=now-start_;
        if(elapsed<period)return false;
        const double seconds=std::chrono::duration<double>(elapsed).count();
        out.fps=static_cast<double>(frame-start_frame_)/seconds;
        out.percent=100.0*out.fps/ds_fps;
        start_=now;start_frame_=frame;
        return true;
    }
    static constexpr std::chrono::milliseconds period{500};
private:
    static constexpr uint64_t most_frames_between_calls=60; // the windows call this for every frame
    typename Clock::time_point start_{};
    uint64_t start_frame_=0,last_frame_=0;
    bool started_=false;
};

// Window title text, e.g. "Project Ivalice - 47.2 fps (79%)".
inline int format_title(wchar_t* out,size_t size,const Reading& reading,bool fast_forward){
    return std::swprintf(out,size,L"Project Ivalice \u2014 %.1f fps (%.0f%%)%ls",reading.fps,reading.percent,
                         fast_forward?L" \u2014 Fast-forward":L"");
}
// The same text in UTF-8 (SDL window titles).
inline int format_title(char* out,size_t size,const Reading& reading,bool fast_forward){
    return std::snprintf(out,size,"Project Ivalice \xE2\x80\x94 %.1f fps (%.0f%%)%s",reading.fps,reading.percent,
                         fast_forward?" \xE2\x80\x94 Fast-forward":"");
}

} // namespace viewer_speed
