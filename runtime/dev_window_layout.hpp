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
 * The single-screen layout therefore makes the lower screen the "main" view.
 *
 *   stacked   Standard: the original two-screen window (upper above lower).
 *   single    Widescreen: IVALICE_DEV_LAYOUT=single-hud with IVALICE_DEV_WIDE
 *             (the battle HUD and the 16:9 cards, dev_window_hud.hpp). Main
 *             keeps the DS 4:3 shape and fills the height. Free space becomes
 *             black bars. I / R3 shows both DS screens side by side.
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

// The switch between the widescreen and the standard view (I / R3). The renderer works ahead: when the player presses,
// the next pictures are already drawn for the old view, with the game's cards at the edges of the wide one or without the
// windows that our cards replace. So the new view is asked for at once (dev_view_switch.hpp), but the window goes on
// drawing, and mapping the pointer, in the old one until its first own picture arrives. The world map's picture says for
// which view it was drawn, by the place of its dial. On all other pages the pictures are counted.
struct MapDialSwitch {
    enum Position { absent=0, shifted=1, native=2 };
    // The picture that arrives next and the one after it.
    static constexpr int drawn_ahead = 2;
    // The picture now arriving and up to two already in the renderer.
    static constexpr int queued_pictures = 3;
    int position=absent;
    bool pending=false,returning=false;
    int draining=0;
    int waiting=0;         // pictures drawn for the old view that are still to come
    bool turns_back=false; // pressed again meanwhile: once the new view stands, it goes back
    // The view that stands when the picture arrives that the renderer begins now.
    bool asked(bool info) const { return pending || (info && !returning); }
    void toggle(bool& info){
        if (waiting) {
            turns_back = !turns_back;
            return;
        }
        if(pending || returning){
            pending=returning=false;
            draining = queued_pictures;
            return;
        }
        // A third press can accept the first request's picture. The cancellation's
        // opposite placement may still arrive after it.
        if (draining) draining = queued_pictures;
        if(!info && position==shifted){pending=true;return;}
        if(info && position==native){returning=true;return;}
        (info ? returning : pending) = true;
        waiting = drawn_ahead;
    }
    // False keeps the last complete picture and its input mapping. Frame
    // accounting, audio, event polling and pacing still advance normally.
    bool present(int incoming,bool& info){
        if(incoming==absent)draining=0;
        if(draining){
            --draining;
            if (!pending && !returning && incoming != position) return false;
        }
        position=incoming;
        if (waiting) {
            --waiting;
            return waiting > 0; // the last of them can be a mixture of both views (dev_view_switch.hpp)
        }
        if(pending && position!=shifted){info=true;pending=false;}
        if(returning && position!=native){info=false;returning=false;}
        if (turns_back && !pending && !returning) {
            turns_back = false;
            toggle(info);
            waiting = std::max(0, waiting - 1); // the picture that arrives now is the first of them
        }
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

// In the two-screen view, the touch screen gets the extra pixel when the pair has an odd width.
inline void classic_rects(int width, int height, Rect& top, Rect& bottom) {
    const Rect pair = fit_aspect(0, 0, width, height, 2 * screen_w, screen_h);
    const int left_width = pair.w / 2;
    top = {pair.x, pair.y, left_width, pair.h};
    bottom = {pair.x + left_width, pair.y, pair.w - left_width, pair.h};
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
};

// Main fills the height (4:3, centred).
inline Plan plan(int w,int h){return {fit(0,0,w,h)};}

// Pointer position -> coordinates in the 256x384 stacked pair that the
// shared touch helper expects (lower screen = y 192..383). Returns {-1,-1}
// outside the main view.
struct Point {int x=-1,y=-1;};
inline Point to_stacked(const Plan& p,int px,int py){
    if(!p.main.contains(px,py))return {};
    return {(px-p.main.x)*screen_w/p.main.w,screen_h+(py-p.main.y)*screen_h/p.main.h};
}

// Initial client size for the single-screen layout (SDL viewer): 16:10, fitting the work area.
inline void initial_size(int work_w,int work_h,int& w,int& h){
    h=std::max(400,std::min(800,work_h-80));
    w=h*16/10;
    if(w>work_w-40 && work_w>400){w=work_w-40;h=w*10/16;}
}

} // namespace viewer_layout
