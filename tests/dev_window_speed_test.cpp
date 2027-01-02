// Authored frame numbers and times only.
#include "dev_window_speed.hpp"
#include <cmath>
#include <cstdlib>
#include <cwchar>
#include <cstring>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"speed check failed at %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
struct TestClock {
    using time_point=std::chrono::steady_clock::time_point;
    static time_point now(){return {};}
};

int main(){
    using namespace std::chrono;
    viewer_speed::Meter<TestClock> meter;
    viewer_speed::Reading r;
    TestClock::time_point t{};
    CHECK(!meter.sample(100,t,r));                         // first call only starts the window
    CHECK(!meter.sample(110,t+milliseconds(499),r));       // reports at most twice a second
    CHECK(meter.sample(130,t+milliseconds(500),r));
    CHECK(std::abs(r.fps-60.0)<1e-9 && std::abs(r.percent-100.0*60/viewer_speed::ds_fps)<1e-9);
    t+=milliseconds(500);
    CHECK(meter.sample(130+47,t+seconds(1),r));             // 47 frames in one second
    CHECK(std::abs(r.fps-47.0)<1e-9 && std::lround(r.percent)==79);
    t+=seconds(1);
    CHECK(meter.sample(177,t+seconds(2),r) && r.fps==0);    // a stalled game reads 0 fps
    t+=seconds(2);
    CHECK(!meter.sample(5,t+seconds(1),r));                 // a smaller frame number restarts
    CHECK(meter.sample(35,t+seconds(2),r) && std::abs(r.fps-30.0)<1e-9);
    t+=seconds(2);
    CHECK(!meter.sample(19300,t+milliseconds(600),r));      // F8 went minutes ahead: no "38000 fps" in the title
    CHECK(meter.sample(19330,t+milliseconds(1100),r) && std::abs(r.fps-60.0)<1e-9);
    wchar_t title[96];
    CHECK(viewer_speed::format_title(title,96,{47.24,79.0},false)>0);
    CHECK(std::wcscmp(title,L"Project Ivalice \u2014 47.2 fps (79%)")==0);
    CHECK(viewer_speed::format_title(title,96,{150.0,250.7},true)>0);
    CHECK(std::wcscmp(title,L"Project Ivalice \u2014 150.0 fps (251%) \u2014 Fast-forward")==0);
    char utf8[128];
    CHECK(viewer_speed::format_title(utf8,sizeof(utf8),{47.24,79.0},false)>0);
    CHECK(std::strcmp(utf8,"Project Ivalice \xE2\x80\x94 47.2 fps (79%)")==0);
    CHECK(viewer_speed::format_title(utf8,sizeof(utf8),{150.0,250.7},true)>0);
    CHECK(std::strcmp(utf8,"Project Ivalice \xE2\x80\x94 150.0 fps (251%) \xE2\x80\x94 Fast-forward")==0);
    std::puts("viewer speed window, percent of DS rate, stalls, restart and title PASS");
    return 0;
}
