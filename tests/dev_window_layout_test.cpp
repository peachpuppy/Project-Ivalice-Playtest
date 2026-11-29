// Authored geometry only; no window, device or game data.
#include "dev_window_layout.hpp"
#include <cstdio>
#include <cstdlib>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"layout check failed at %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace viewer_layout;

// Every drawn screen keeps the DS 4:3 shape (within one pixel of rounding).
static bool four_three(const Rect& r){return r.w>0 && r.h>0 && std::abs(r.w*3-r.h*4)<=4;}
static bool inside(const Rect& r,int w,int h){return r.x>=0 && r.y>=0 && r.x+r.w<=w && r.y+r.h<=h;}
static bool overlap(const Rect& a,const Rect& b){
    return a.x<b.x+b.w && b.x<a.x+a.w && a.y<b.y+b.h && b.y<a.y+a.h;
}

static void check_parse(){
    CHECK(parse(nullptr).mode==Mode::stacked);
    CHECK(parse("").mode==Mode::stacked);
    CHECK(parse("Single").mode==Mode::stacked);   // exact names only
    CHECK(parse("stacked").mode==Mode::stacked);
    Options o=parse("single");
    CHECK(o.mode==Mode::single && o.arrange==Arrange::overlay && !o.info);
    o=parse("single-info");CHECK(o.mode==Mode::single && o.arrange==Arrange::overlay && o.info);
    o=parse("single-side");CHECK(o.arrange==Arrange::side && o.info);
    o=parse("single-panel");CHECK(o.arrange==Arrange::panel && o.info);
    CHECK(next(Arrange::overlay)==Arrange::side && next(Arrange::side)==Arrange::panel &&
          next(Arrange::panel)==Arrange::overlay);
}

static void check_sizes(){
    const int sizes[][2]={{1280,800},{1920,1200},{1920,1080},{1280,720},{800,600},{640,400},{400,300},{3,2},{0,0}};
    for(const auto& s:sizes){
        const int w=s[0],h=s[1];
        for(Arrange a:{Arrange::overlay,Arrange::side,Arrange::panel}){
            for(bool info:{false,true}){
                const Plan p=plan(w,h,a,info);
                if(w>=8 && h>=6){CHECK(four_three(p.main));}
                CHECK(inside(p.main,w,h));
                if(!info){CHECK(p.info.w==0);CHECK(p.main==fit(0,0,w,h));continue;}
                if(w>=64 && h>=48){CHECK(four_three(p.info));CHECK(inside(p.info,w,h));}
                if(a==Arrange::overlay){CHECK(p.info_on_top);}
                else{CHECK(!p.info_on_top);CHECK(!overlap(p.main,p.info));}
            }
        }
    }
}

static void check_reference_numbers(){
    // 1280x800 (16:10): main 1066x800 with ~107 px bars, info pop-up 384x288.
    Plan p=plan(1280,800,Arrange::overlay,true);
    CHECK(p.main==(Rect{107,0,1066,800}));
    CHECK(p.info==(Rect{1280-384-16,16,384,288}));
    // Side: main 2/3, info 1/2 of the main scale, centred.
    p=plan(1280,800,Arrange::side,true);
    CHECK(p.main.w==853 && p.info.w==426 && p.main.x+p.main.w==p.info.x);
    // Panel: main 768x576 (exact 3x), info 512x384 (exact 2x), reserved below.
    p=plan(1280,800,Arrange::panel,true);
    CHECK(p.main==(Rect{0,112,768,576}));
    CHECK(p.info==(Rect{768,0,512,384}));
    CHECK(p.reserved==(Rect{768,384,512,416}));
    // 1920x1200 handheld panel: main exactly 6.25x.
    p=plan(1920,1200,Arrange::overlay,false);
    CHECK(p.main==(Rect{160,0,1600,1200}));
}

static void check_touch(){
    Plan p=plan(1280,800,Arrange::overlay,false);
    Point t=to_stacked(p,107,0);CHECK(t.x==0 && t.y==192);        // lower screen origin
    t=to_stacked(p,107+1065,799);CHECK(t.x==255 && t.y==383);     // far corner
    t=to_stacked(p,107+533,400);CHECK(t.x==128 && t.y==192+96);   // centre
    t=to_stacked(p,106,400);CHECK(t.x==-1 && t.y==-1);            // left bar
    t=to_stacked(p,1173,400);CHECK(t.x==-1);                      // right bar
    // Info pop-up blocks touches beneath it; next to it they still work.
    p=plan(1280,800,Arrange::overlay,true);
    t=to_stacked(p,1000,100);CHECK(t.x==-1);
    t=to_stacked(p,500,100);CHECK(t.x>=0 && t.y>=192);
    // Side panel: info is not touchable, main is.
    p=plan(1280,800,Arrange::side,true);
    t=to_stacked(p,p.info.x+5,p.info.y+5);CHECK(t.x==-1);
    t=to_stacked(p,p.main.x,p.main.y);CHECK(t.x==0 && t.y==192);
    // Every pixel of the main view maps inside the lower screen.
    for(Arrange a:{Arrange::overlay,Arrange::side,Arrange::panel}){
        p=plan(1920,1200,a,a!=Arrange::overlay);
        for(int y=p.main.y;y<p.main.y+p.main.h;y+=7)for(int x=p.main.x;x<p.main.x+p.main.w;x+=7){
            t=to_stacked(p,x,y);CHECK(t.x>=0 && t.x<256 && t.y>=192 && t.y<384);
        }
    }
}

static void check_initial(){
    int w=0,h=0;
    initial_size(1920,1040,w,h);CHECK(w==1280 && h==800);
    initial_size(1280,760,w,h);CHECK(h==680 && w==1088);
    initial_size(1000,1040,w,h);CHECK(w==960 && h==600);
}

int main(){
    check_parse();check_sizes();check_reference_numbers();check_touch();check_initial();
    std::puts("dev_window_layout: all checks passed");
    return 0;
}
