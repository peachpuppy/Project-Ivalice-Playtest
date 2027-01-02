// Authored geometry only; no window, device or game data.
#include "dev_window_layout.hpp"
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"layout check failed at %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace viewer_layout;

// Every drawn screen keeps the DS 4:3 shape (within one pixel of rounding).
static bool four_three(const Rect& r){return r.w>0 && r.h>0 && std::abs(r.w*3-r.h*4)<=4;}
static bool inside(const Rect& r,int w,int h){return r.x>=0 && r.y>=0 && r.x+r.w<=w && r.y+r.h<=h;}

static void check_parse(){
    // Standard (unset or empty): the original stacked window, nothing to report.
    const char* note="x";
    CHECK(parse(nullptr,false,&note).mode==Mode::stacked && !note);
    CHECK(parse(nullptr,true,&note).mode==Mode::stacked && !note);
    CHECK(parse("",true,&note).mode==Mode::stacked && !note);
    // Widescreen: single-hud with IVALICE_DEV_WIDE; the I / R3 view starts off.
    Options o=parse("single-hud",true,&note);
    CHECK(o.mode==Mode::single && !o.info && !note);
    CHECK(parse("single-hud",true).mode==Mode::single); // the note is optional
    // v0.4.3 (decision 3): single-hud without 16:9 falls back to the standard window, with a note.
    o=parse("single-hud",false,&note);CHECK(o.mode==Mode::stacked && !o.info && note);
    // Removed developer layouts, typos and other names: the standard window, with a note.
    for(const char* removed:{"single","single-overlay","single-info","single-side","single-panel","Single-hud","stacked","x"}){
        for(bool wide:{false,true}){
            note=nullptr;o=parse(removed,wide,&note);
            CHECK(o.mode==Mode::stacked && !o.info && note);
        }
    }
}

static void check_sizes(){
    const int sizes[][2]={{1280,800},{1920,1200},{1920,1080},{1280,720},{800,600},{640,400},{400,300},{3,2},{0,0}};
    for(const auto& s:sizes){
        const int w=s[0],h=s[1];
        const Plan p=plan(w,h);
        if(w>=8 && h>=6){CHECK(four_three(p.main));}
        CHECK(inside(p.main,w,h));
        CHECK(p.main==fit(0,0,w,h));
    }
}

static void check_reference_numbers(){
    // 1280x800 (16:10): main 1066x800 with ~107 px bars.
    Plan p=plan(1280,800);
    CHECK(p.main==(Rect{107,0,1066,800}));
    // 1280x720 (the widescreen 16:9 box): main exactly 3.75x.
    p=plan(1280,720);
    CHECK(p.main==(Rect{160,0,960,720}));
    // 1920x1200 handheld panel: main exactly 6.25x.
    p=plan(1920,1200);
    CHECK(p.main==(Rect{160,0,1600,1200}));
}

static void check_touch(){
    Plan p=plan(1280,800);
    Point t=to_stacked(p,107,0);CHECK(t.x==0 && t.y==192);        // lower screen origin
    t=to_stacked(p,107+1065,799);CHECK(t.x==255 && t.y==383);     // far corner
    t=to_stacked(p,107+533,400);CHECK(t.x==128 && t.y==192+96);   // centre
    t=to_stacked(p,106,400);CHECK(t.x==-1 && t.y==-1);            // left bar
    t=to_stacked(p,1173,400);CHECK(t.x==-1);                      // right bar
    // Every pixel of the main view maps inside the lower screen.
    p=plan(1920,1200);
    for(int y=p.main.y;y<p.main.y+p.main.h;y+=7)for(int x=p.main.x;x<p.main.x+p.main.w;x+=7){
        t=to_stacked(p,x,y);CHECK(t.x>=0 && t.x<256 && t.y>=192 && t.y<384);
    }
}

static void check_initial(){
    int w=0,h=0;
    initial_size(1920,1040,w,h);CHECK(w==1280 && h==800);
    initial_size(1280,760,w,h);CHECK(h==680 && w==1088);
    initial_size(1000,1040,w,h);CHECK(w==960 && h==600);
}

static void check_map_dial(){
    MapDialSwitch dial;
    bool classic=false;
    // The second press can arrive after a geometry request has been sent.
    // A cancelled request must not displace the last matching picture.
    for(bool start:{false,true}){
        MapDialSwitch switching;
        bool info=start;
        const auto current=start?MapDialSwitch::native:MapDialSwitch::shifted;
        const auto late=start?MapDialSwitch::shifted:MapDialSwitch::native;
        switching.present(current,info);
        switching.toggle(info);
        switching.present(current,info);
        switching.toggle(info);
        CHECK(switching.present(current,info));
        CHECK(!switching.present(late,info));
        CHECK(!switching.present(late,info));
        CHECK(switching.position==current && info==start);
        CHECK(switching.present(current,info));
        CHECK(switching.position==current && info==start);
        switching.toggle(info);switching.toggle(info);
        CHECK(switching.present(MapDialSwitch::absent,info));
        CHECK(!switching.draining && info==start);
        switching.present(current,info);
        switching.toggle(info);switching.toggle(info);switching.toggle(info);
        CHECK(switching.present(late,info) && info!=start);
        switching.toggle(info);switching.toggle(info);
        switching={}; // F8 clears the previous display's cancellation
        CHECK(switching.present(current,info) && switching.position==current);
    }
    dial.present(true,classic);
    dial.toggle(classic);
    CHECK(dial.pending && !classic);
    dial.present(true,classic); // an already submitted world-map frame
    CHECK(dial.pending && !classic);
    dial.present(false,classic);
    CHECK(!dial.pending && classic);
    dial = {};
    classic = false;
    dial.present(true,classic);
    dial.toggle(classic);dial.toggle(classic);
    dial.present(false,classic);
    CHECK(!dial.pending && !classic);
    dial = {};
    classic = true;
    dial.present(MapDialSwitch::native,classic);
    dial.toggle(classic);
    CHECK(dial.returning && classic);
    dial.present(MapDialSwitch::native,classic);
    CHECK(dial.returning && classic);
    dial.present(MapDialSwitch::shifted,classic);
    CHECK(!dial.returning && !classic);
    dial.toggle(classic);
    dial.present(MapDialSwitch::native,classic);
    CHECK(classic && !dial.pending);
    dial.toggle(classic);dial.toggle(classic);
    CHECK(classic && !dial.returning);
    dial.toggle(classic);
    dial.present(MapDialSwitch::absent,classic); // left the map
    CHECK(!classic && !dial.returning);
}

// Away from the world map no picture says for which view it was drawn. The two that are drawn already stand in the old view.
static void check_switch_waits_on_every_page() {
    for (const bool start : {false, true}) {
        const auto next = [](MapDialSwitch& view, bool& standard) {
            return view.present(MapDialSwitch::absent, standard);
        };
        MapDialSwitch view;
        bool standard = start;
        for (int picture = 0; picture < 10; ++picture) { // nobody presses: each picture is shown when it arrives
            CHECK(next(view, standard) && standard == start && view.asked(standard) == start);
        }
        view.toggle(standard);
        CHECK(view.asked(standard) != start); // the renderer is asked at once
        CHECK(next(view, standard) && standard == start);
        CHECK(!next(view, standard) && standard == start); // it can be a mixture of both views, so the last one stays
        CHECK(next(view, standard) && standard != start);
        CHECK(view.asked(standard) == standard && !view.pending && !view.returning);

        // Two presses at once: the new view comes and goes, and each has only its own pictures.
        view = {};
        standard = start;
        view.toggle(standard);
        CHECK(next(view, standard));
        view.toggle(standard);
        CHECK(!next(view, standard) && standard == start);
        CHECK(next(view, standard) && standard != start && view.asked(standard) == start);
        CHECK(!next(view, standard) && standard != start);
        CHECK(next(view, standard) && standard == start && view.asked(standard) == start);

        // A third press takes the second one back.
        view.toggle(standard);
        view.toggle(standard);
        view.toggle(standard);
        for (int picture = 0; picture < 6; ++picture) {
            next(view, standard);
        }
        CHECK(standard != start && view.asked(standard) == standard);
    }
}

// The first switch is cancelled, then requested again before its picture arrives.
// Both layouts use the last accepted picture for pointer mapping.
static void check_map_switch_after_cancel(bool start_classic) {
    const auto original = start_classic ? MapDialSwitch::native : MapDialSwitch::shifted;
    const auto requested = start_classic ? MapDialSwitch::shifted : MapDialSwitch::native;
    bool classic = start_classic;
    MapDialSwitch dial;
    CHECK(dial.present(original, classic));
    dial.toggle(classic);
    CHECK(dial.present(original, classic));
    dial.toggle(classic);
    CHECK(dial.present(original, classic));
    dial.toggle(classic);
    CHECK(dial.present(requested, classic) && classic != start_classic);

    auto loaded = dial;
    CHECK(!dial.present(original, classic));
    CHECK(dial.position == requested && classic != start_classic);
    CHECK(dial.present(requested, classic));
    CHECK(!dial.pending && !dial.returning && !dial.draining);

    // A load forgets the old queue. The first new request still works.
    CHECK(loaded.draining > 0);
    loaded = {};
    CHECK(!loaded.draining && !loaded.pending && !loaded.returning);
    CHECK(loaded.present(MapDialSwitch::absent, classic));
    CHECK(loaded.present(requested, classic));
    loaded.toggle(classic);
    CHECK(loaded.present(original, classic) && classic == start_classic);
}

// Try every pattern of presses over two full renderer queues. A key must never
// get stuck waiting for an old view or expose rows intended for the other one.
static void check_repeated_map_switches(bool start_classic) {
    constexpr unsigned delay = 2;
    constexpr unsigned presses = 2 * (delay + 1);
    const auto original = start_classic ? MapDialSwitch::native : MapDialSwitch::shifted;
    for (unsigned mask = 0; mask < (1u << presses); ++mask) {
        MapDialSwitch dial;
        bool classic = start_classic;
        bool wanted = start_classic;
        MapDialSwitch::Position queue[delay] = {original, original};
        CHECK(dial.present(original, classic));
        for (unsigned frame = 0; frame < presses + delay + 1; ++frame) {
            if (mask & (1u << frame)) {
                wanted = !wanted;
                dial.toggle(classic);
            }
            const auto incoming = queue[frame % delay];
            const bool accepted = dial.present(incoming, classic);
            CHECK(accepted == (incoming == dial.position));
            CHECK(classic == (dial.position == MapDialSwitch::native));
            const bool request_classic = dial.pending || (classic && !dial.returning);
            CHECK(request_classic == wanted);
            queue[frame % delay] = request_classic ? MapDialSwitch::native : MapDialSwitch::shifted;
        }
        CHECK(classic == wanted && !dial.pending && !dial.returning && !dial.draining);
    }
}

static void check_classic_rects() {
    Rect top, bottom;
    classic_rects(1025, 600, top, bottom);
    CHECK((top == Rect{0, 108, 512, 384}));
    CHECK((bottom == Rect{512, 108, 513, 384}));
    CHECK(!top.contains(512, 108) && bottom.contains(512, 108));
    CHECK(bottom.contains(1024, 491) && !bottom.contains(1024, 492));

    classic_rects(1280, 384, top, bottom);
    CHECK((top == Rect{128, 0, 512, 384}));
    CHECK((bottom == Rect{640, 0, 512, 384}));
    classic_rects(0, 0, top, bottom);
    CHECK(top == Rect{} && bottom == Rect{});
}

int main(){
    check_classic_rects();
    check_map_dial();
    check_switch_waits_on_every_page();
    for (bool classic : {false, true}) {
        check_map_switch_after_cancel(classic);
        check_repeated_map_switches(classic);
    }
    check_parse();check_sizes();check_reference_numbers();check_touch();check_initial();
    std::puts("dev_window_layout: all checks passed");
    return 0;
}
