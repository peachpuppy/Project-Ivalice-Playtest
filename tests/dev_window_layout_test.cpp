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
        for(bool info:{false,true}){
            const Plan p=plan(w,h,info);
            if(w>=8 && h>=6){CHECK(four_three(p.main));}
            CHECK(inside(p.main,w,h));
            CHECK(p.main==fit(0,0,w,h));
            if(!info){CHECK(p.info.w==0 && !p.info_on_top);continue;}
            if(w>=64 && h>=48){CHECK(four_three(p.info));CHECK(inside(p.info,w,h));}
            CHECK(p.info_on_top);
        }
    }
}

static void check_reference_numbers(){
    // 1280x800 (16:10): main 1066x800 with ~107 px bars, info pop-up 384x288.
    Plan p=plan(1280,800,true);
    CHECK(p.main==(Rect{107,0,1066,800}));
    CHECK(p.info==(Rect{1280-384-16,16,384,288}));
    // 1280x720 (the widescreen 16:9 box): main exactly 3.75x, pop-up 345x259.
    p=plan(1280,720,true);
    CHECK(p.main==(Rect{160,0,960,720}));
    CHECK(p.info==(Rect{1280-345-14,14,345,259}));
    // 1920x1200 handheld panel: main exactly 6.25x.
    p=plan(1920,1200,false);
    CHECK(p.main==(Rect{160,0,1600,1200}));
}

static void check_touch(){
    Plan p=plan(1280,800,false);
    Point t=to_stacked(p,107,0);CHECK(t.x==0 && t.y==192);        // lower screen origin
    t=to_stacked(p,107+1065,799);CHECK(t.x==255 && t.y==383);     // far corner
    t=to_stacked(p,107+533,400);CHECK(t.x==128 && t.y==192+96);   // centre
    t=to_stacked(p,106,400);CHECK(t.x==-1 && t.y==-1);            // left bar
    t=to_stacked(p,1173,400);CHECK(t.x==-1);                      // right bar
    // Info pop-up blocks touches beneath it; next to it they still work.
    p=plan(1280,800,true);
    t=to_stacked(p,1000,100);CHECK(t.x==-1);
    t=to_stacked(p,500,100);CHECK(t.x>=0 && t.y>=192);
    // Every pixel of the main view maps inside the lower screen.
    p=plan(1920,1200,false);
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
    dial.toggle(classic);CHECK(!classic);
    dial.present(true,classic);
    dial.toggle(classic);dial.toggle(classic);
    dial.present(false,classic);
    CHECK(!dial.pending && !classic);
    dial.toggle(classic);CHECK(classic); // unshifted screens switch immediately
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

int main(){
    check_map_dial();
    check_parse();check_sizes();check_reference_numbers();check_touch();check_initial();
    std::puts("dev_window_layout: all checks passed");
    return 0;
}
