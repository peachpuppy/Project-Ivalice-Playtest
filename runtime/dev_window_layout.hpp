#pragma once
/* Original, portable screen layout for the development viewers.
 * Pure functions only: a client size and the chosen arrangement in, the
 * rectangles where the two DS screens are drawn out, plus the reverse mapping
 * from a pointer position to the lower (touch) screen.
 *
 * This is presentation only. It never reads or writes guest state, so the
 * game's instructions, RAM, saves and screens are the same in every layout.
 *
 * In Final Fantasy Tactics A2 the DS LOWER screen is the play view (battle
 * map, towns, world map, dialogue, shops) and the UPPER screen is an
 * information panel (objective/law, turn order, clan and unit details).
 * The single-screen layouts therefore make the lower screen the "main" view
 * and show the upper screen as "info".
 *
 *   stacked   original two-screen window (upper above lower); unchanged.
 *   single    one 16:10-friendly view. Arrangements:
 *     overlay  (owner's choice, default) main fills the height; info is a
 *              pop-up in the top-right corner, shown or hidden by a key.
 *     side     main on the left, info panel beside it on the right.
 *     panel    main 3:2 of the width, info above an empty area reserved for
 *              future native panels.
 *   Every arrangement keeps the DS 4:3 shape of each screen (no stretching);
 *   free space becomes black bars. With info hidden, main fills the window. */
#include <algorithm>
#include <cstdint>
#include <cstring>

namespace viewer_layout {

constexpr int screen_w=256,screen_h=192;

enum class Mode : uint8_t {stacked,single};
enum class Arrange : uint8_t {overlay,side,panel};

struct Rect {
    int x=0,y=0,w=0,h=0;
    bool contains(int px,int py) const{return w>0 && h>0 && px>=x && py>=y && px<x+w && py<y+h;}
    bool operator==(const Rect& o) const{return x==o.x && y==o.y && w==o.w && h==o.h;}
};

struct Options {
    Mode mode=Mode::stacked;
    Arrange arrange=Arrange::overlay;
    bool info=false; // starting visibility of the info screen in single mode
    bool hud=false;  // battle HUD pass (dev_window_hud.hpp): overlay + band/side panel
};

// IVALICE_DEV_LAYOUT values. Anything unknown (or unset) keeps the original
// stacked window, so a typo can never change the default presentation.
//   single | single-overlay   overlay, info hidden at start
//   single-info               overlay, info shown at start
//   single-side               side panel
//   single-panel              panel with reserved area
//   single-hud                overlay + battle HUD (band, Inspect side panel)
inline Options parse(const char* value){
    Options out;
    if(!value)return out;
    struct Entry {const char* name;Arrange arrange;bool info;bool hud=false;};
    static constexpr Entry table[]={
        {"single",Arrange::overlay,false},{"single-overlay",Arrange::overlay,false},
        {"single-info",Arrange::overlay,true},{"single-side",Arrange::side,true},
        {"single-panel",Arrange::panel,true},{"single-hud",Arrange::overlay,false,true},
    };
    for(const Entry& e:table)if(std::strcmp(value,e.name)==0){
        out.mode=Mode::single;out.arrange=e.arrange;out.info=e.info;out.hud=e.hud;return out;
    }
    return out;
}
inline Arrange next(Arrange a){
    switch(a){
    case Arrange::overlay:return Arrange::side;
    case Arrange::side:return Arrange::panel;
    default:return Arrange::overlay;
    }
}
inline const char* name(Arrange a){
    switch(a){
    case Arrange::overlay:return "overlay";
    case Arrange::side:return "side";
    default:return "panel";
    }
}

// Largest rectangle of aspect aw:ah inside w x h, centred.
inline Rect fit_aspect(int x,int y,int w,int h,int aw,int ah){
    w=std::max(0,w);h=std::max(0,h);
    if(aw<=0 || ah<=0)return {x,y,0,0};
    int fw=w,fh=static_cast<int>(static_cast<int64_t>(w)*ah/aw);
    if(fh>h){fh=h;fw=static_cast<int>(static_cast<int64_t>(h)*aw/ah);}
    return {x+(w-fw)/2,y+(h-fh)/2,fw,fh};
}
// Largest 4:3 rectangle (DS screen shape) inside w x h, centred.
inline Rect fit(int x,int y,int w,int h){
    w=std::max(0,w);h=std::max(0,h);
    int fw=w,fh=w*screen_h/screen_w;
    if(fh>h){fh=h;fw=h*screen_w/screen_h;}
    return {x+(w-fw)/2,y+(h-fh)/2,fw,fh};
}

struct Plan {
    Rect main;        // DS lower screen (play view, touch)
    Rect info;        // DS upper screen; w==0 when hidden
    Rect reserved;    // empty area for future native panels (panel only)
    bool info_on_top=false; // info is drawn over main (overlay)
};

inline Plan plan(int w,int h,Arrange arrange,bool info){
    Plan p;
    w=std::max(0,w);h=std::max(0,h);
    if(!info){p.main=fit(0,0,w,h);return p;}
    switch(arrange){
    case Arrange::overlay:{
        p.main=fit(0,0,w,h);
        // About a third of the window height, at least DS size when possible.
        const int ih=std::min(h,std::max(std::min(screen_h,h),h*9/25));
        const int iw=ih*screen_w/screen_h;
        const int margin=std::max(0,h/50);
        p.info={std::max(0,w-iw-margin),std::min(margin,std::max(0,h-ih)),iw,ih};
        p.info_on_top=true;
        break;
    }
    case Arrange::side:{
        // Info is 1/2 the main scale: main takes 2/3 of the combined width.
        const Rect both=fit(0,0,w*2/3,h);
        int mw=both.w,mh=both.h;
        // Shrink to fit if the full height would make the pair too wide.
        if(mw+mw/2>w){mw=w*2/3;mh=mw*screen_h/screen_w;}
        const int iw=mw/2,ih=mh/2,total=mw+iw;
        const int left=(w-total)/2,top=(h-mh)/2;
        p.main={left,top,mw,mh};
        p.info={left+mw,top,iw,ih};
        break;
    }
    case Arrange::panel:{
        // Main 3/5 of the width; info (2/3 of main scale) and a reserved area on the right.
        p.main=fit(0,0,w*3/5,h);
        const int rx=p.main.x+p.main.w,rw=w-rx;
        const Rect top=fit(rx,0,rw,std::min(h/2,rw*screen_h/screen_w));
        p.info={rx+(rw-top.w)/2,0,top.w,top.h};
        p.reserved={rx,p.info.h,rw,h-p.info.h};
        break;
    }
    }
    return p;
}

// Pointer position -> coordinates in the 256x384 stacked pair that the
// shared touch helper expects (lower screen = y 192..383). Returns {-1,-1}
// outside the main view, and over the info pop-up (the upper screen is not
// a touch screen, so a click there must not reach the game).
struct Point {int x=-1,y=-1;};
inline Point to_stacked(const Plan& p,int px,int py){
    if(p.info_on_top && p.info.contains(px,py))return {};
    if(!p.main.contains(px,py))return {};
    return {(px-p.main.x)*screen_w/p.main.w,screen_h+(py-p.main.y)*screen_h/p.main.h};
}

// Initial client size for the widescreen battle prototype: 16:9 (1280x720 when it fits).
inline void initial_size_wide(int work_w,int work_h,int& w,int& h){
    h=std::max(360,std::min(720,work_h-80));
    w=h*16/9;
    if(w>work_w-40 && work_w>640){w=work_w-40;h=w*9/16;}
}
// Initial client size for single mode: 16:10, fitting the work area.
inline void initial_size(int work_w,int work_h,int& w,int& h){
    h=std::max(400,std::min(800,work_h-80));
    w=h*16/10;
    if(w>work_w-40 && work_w>400){w=work_w-40;h=w*10/16;}
}

} // namespace viewer_layout
