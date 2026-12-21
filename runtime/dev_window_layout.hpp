#pragma once
/* Original, portable screen layout for the development viewers.
 * Pure functions only: a client size in, the rectangles where the two DS
 * screens are drawn out, plus the reverse mapping from a pointer position to
 * the lower (touch) screen.
 *
 * This is presentation only. It never reads or writes guest state, so the
 * game's instructions, RAM, saves and screens are the same in every layout.
 *
 * In Final Fantasy Tactics A2 the DS LOWER screen is the play view (battle
 * map, towns, world map, dialogue, shops) and the UPPER screen is an
 * information panel (objective/law, turn order, clan and unit details).
 * The single-screen layout therefore makes the lower screen the "main" view
 * and shows the upper screen as "info".
 *
 *   stacked   Standard: the original two-screen window (upper above lower).
 *   single    Widescreen: IVALICE_DEV_LAYOUT=single-hud with IVALICE_DEV_WIDE
 *             (the battle HUD and the 16:9 cards, dev_window_hud.hpp). Main
 *             keeps the DS 4:3 shape and fills the height; info is a pop-up in
 *             the top-right corner (I / R3). Free space becomes black bars.
 *
 * v0.4.3 (owner, 2026-12-12, decision 3 "Delete"): the developer-only
 * single-screen layouts (the overlay, info, side and panel variants, and
 * single-hud without 16:9) and their F2 arrangements are gone. Testers only
 * ever run Standard and Widescreen; docs/DECISIONS.md lists the old names. */
#include <algorithm>
#include <cstdint>
#include <cstring>

namespace viewer_layout {

constexpr int screen_w=256,screen_h=192;

// Request the new geometry immediately. Keep drawing and pointer mapping on
// the old layout until the incoming world-map picture matches the request.
struct MapDialSwitch {
    enum Position { absent=0, shifted=1, native=2 };
    int position=absent;
    bool pending=false,returning=false;
    int draining=0;
    void toggle(bool& info){
        if(pending || returning){
            pending=returning=false;
            // The current presentation and up to two pictures in the
            // renderer may still carry the cancelled geometry.
            draining=3;
            return;
        }
        draining=0;
        if(!info && position==shifted){pending=true;return;}
        if(info && position==native){returning=true;return;}
        info=!info;
    }
    // False keeps the last complete picture and its input mapping. Frame
    // accounting, audio, event polling and pacing still advance normally.
    bool present(int incoming,bool& info){
        if(incoming==absent)draining=0;
        if(draining){
            --draining;
            if(incoming!=position)return false;
        }
        position=incoming;
        if(pending && position!=shifted){info=true;pending=false;}
        if(returning && position!=native){info=false;returning=false;}
        return true;
    }
};

enum class Mode : uint8_t {stacked,single};

struct Rect {
    int x=0,y=0,w=0,h=0;
    bool contains(int px,int py) const{return w>0 && h>0 && px>=x && py>=y && px<x+w && py<y+h;}
    bool operator==(const Rect& o) const{return x==o.x && y==o.y && w==o.w && h==o.h;}
};

struct Options {
    Mode mode=Mode::stacked;
    bool info=false; // I / R3 is on (widescreen: the classic view of both DS screens); off at start
};

// IVALICE_DEV_LAYOUT (with `wide`: IVALICE_DEV_WIDE is set). Only "single-hud" with `wide` opens the
// single-screen (Widescreen) layout; anything else (unset, unknown, a removed developer layout, or
// single-hud without IVALICE_DEV_WIDE) keeps the original stacked window, so a typo can never change
// the default presentation. `note` (when given) is a one-line reason to print when a set value was
// not used, else nullptr.
inline Options parse(const char* value,bool wide,const char** note=nullptr){
    Options out;
    if(note)*note=nullptr;
    if(!value || !*value)return out;
    if(std::strcmp(value,"single-hud")==0){
        if(wide){out.mode=Mode::single;return out;}
        if(note)*note="single-hud needs IVALICE_DEV_WIDE=1; using the standard two-screen window";
        return out;
    }
    if(note)*note="unknown or removed layout; using the standard two-screen window";
    return out;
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
    bool info_on_top=false; // info is drawn over main (the pop-up)
};

// Main fills the height (4:3, centred); with `info` the upper screen is a pop-up in the top-right corner.
inline Plan plan(int w,int h,bool info){
    Plan p;
    w=std::max(0,w);h=std::max(0,h);
    p.main=fit(0,0,w,h);
    if(!info)return p;
    // About a third of the window height, at least DS size when possible.
    const int ih=std::min(h,std::max(std::min(screen_h,h),h*9/25));
    const int iw=ih*screen_w/screen_h;
    const int margin=std::max(0,h/50);
    p.info={std::max(0,w-iw-margin),std::min(margin,std::max(0,h-ih)),iw,ih};
    p.info_on_top=true;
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
// Initial client size for the single-screen layout (SDL viewer): 16:10, fitting the work area.
inline void initial_size(int work_w,int work_h,int& w,int& h){
    h=std::max(400,std::min(800,work_h-80));
    w=h*16/10;
    if(w>work_w-40 && work_w>400){w=work_w-40;h=w*10/16;}
}

} // namespace viewer_layout
