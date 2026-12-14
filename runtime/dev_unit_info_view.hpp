#pragma once
// v0.4.3 B + rework (owner, Dec 12: no snapping; panels win): what the window shows for the Unit Info pictures, frame by
// frame. Every Unit Info card stands on the game's roster picture at one place (viewer_jobs::roster_scene), and while a
// card is up the 16:9 picture is rendered without the game's windows (dev_geometry_set_presented_ui). Two things are left
// to the window, and this presenter does them for both window back-ends:
// - The rows of a frame are rendered for the presentation asked about two frames earlier (a request after picture N first
//   shows in picture N+2). So at a card's entry the first rows still show the game's windows, and at its exit the first
//   rows still lack them. The presenter shows a picture that matches the rows: the game's own picture until rows without
//   windows arrive (entry), the last card's panels over the live roster until rows with windows arrive (exit; at most
//   max_lag frames), the roster alone for rows of the plain roster.
// - When the picture changes from one card layout to another (or to and from the plain roster), the panels dissolve
//   over fade_frames pictures. The roster is live except for the outgoing half of a Set Abilities swap (a still copy would
//   trail the units, as build 64 showed).
// While a card holds its parent page (the next page has not drawn yet), the last card's panels stay over the live roster.
#include "dev_jobs_backdrop.hpp"
#include <cstdint>
#include <vector>

namespace viewer_unit_info {
using Canvas=std::vector<uint32_t>;
constexpr int width=384,height=216;
constexpr uint64_t plain_id=1;  // the plain roster's layout id (cards use any other non-zero id)

struct Presenter {
    static constexpr int fade_frames=8,max_lag=3;
    Canvas out;          // this frame's picture when `use`
    bool use=false;      // false: the window shows its own picture (the game's frame) this frame
    bool live_card=false;// out is the card's own picture (its touch targets apply), not a held or fading one
    bool game=false;     // a Unit Info picture is wanted but the rows still show the game's windows: show the game's own
    int fade_left=0,lag=0;
    bool ability_swap=false;
    // The game can retire the command list before registering Equipment
    // or vice versa. Do not request ordinary rows in that short gap.
    static constexpr int max_bridge=18;
    int bridge=0;
    bool can_bridge()const{return last_id==11 || last_id==17;} // commands or Equipment slots
    uint64_t last_id=0;  // layout of the last picture shown (0 none)
    Canvas scene,last,last_scene,from,from_scene,target;

    void reset(){ability_swap=false;use=live_card=game=false;bridge=fade_left=lag=0;last_id=0;last.clear();last_scene.clear();from.clear();from_scene.clear();}
    // The last picture's panels (its pixels that differ from the roster under it) over this frame's roster.
    void held(Canvas& o) const{
        o=scene;
        if(last.size()!=o.size() || last_scene.size()!=o.size())return;
        for(size_t i=0;i<o.size();++i)if(last[i]!=last_scene[i])o[i]=last[i];
    }
    // want: 1 a Unit Info card (`card` its picture, nullptr while it holds its parent page), 2 the plain roster, 0
    // neither. id: the card's layout (a change dissolves the panels). frame: the presentation this frame's 16:9 rows were
    // rendered with (0 the game's own, 1 card: no windows, 2 plain roster: windows kept). wide/stride: those rows.
    void update(int want,const Canvas* card,uint64_t id,int frame,const uint32_t* wide,int stride,bool between=false){
        use=live_card=game=false;
        if(!wide || stride<=256 || (card && card->size()!=static_cast<size_t>(width)*height)){reset();return;}
        if(between && !card && want!=1 && frame==1 && can_bridge() &&
           bridge<max_bridge && viewer_jobs::roster_floor(wide,stride)){
            ++bridge;
            want=1; // live units, previous panels, no touch
        }else bridge=0;
        if(want==0 && frame==0){reset();return;}
        viewer_jobs::roster_scene(scene,wide,stride);
        const bool have_last=!last.empty();
        uint64_t now=0;
        if(want==1 && card && frame==1){target=*card;now=id;lag=0;live_card=true;}
        else if(want==1 && !card && frame==1){
            if(!have_last){reset();return;}
            held(target);now=last_id;lag=0;
        }else if(want==2 && frame==2){target=scene;now=plain_id;lag=0;}
        else if(have_last && lag<max_lag){++lag;held(target);now=last_id;}   // rows from before the switch
        else if(frame==2){target=scene;now=plain_id;}                        // a plain roster frame (windows kept)
        else{const bool wanted=want!=0;reset();game=wanted;return;}          // the game's own picture
        if(now!=last_id && last_id!=0 && have_last){
            // Both viewers use 3 for Set Abilities. Two text-heavy cards
            // cannot share a dissolve without drawing labels over each other.
            ability_swap=(last_id==3 || now==3) && last_id!=plain_id && now!=plain_id;
            from=last;from_scene=last_scene;fade_left=fade_frames;
        }
        out=target;
        if(fade_left>0 && from.size()==out.size() && from_scene.size()==out.size()){
            // Keep the same eight frames. Fade the old panel out first,
            // then the new panel in. Never expose an entirely empty frame.
            const int span=ability_swap?fade_frames/2:fade_frames;
            const bool outgoing=ability_swap && fade_left>span;
            if(outgoing)live_card=false;
            const int remaining=outgoing?fade_left-span:fade_left;
            const uint32_t a=static_cast<uint32_t>(remaining*256/(span+1)),b=256u-a;
            for(size_t i=0;i<out.size();++i){
                // The incoming scene can already contain native menu pixels.
                // Never use it as a mask for the outgoing page. Keep its last
                // complete picture for four frames, then show only live rows.
                uint32_t p=from[i]!=from_scene[i]?from[i]:scene[i],q=target[i];
                if(ability_swap){
                    constexpr uint32_t blue=0x003051u;
                    if(outgoing){
                        p=from[i];
                        q=p==from_scene[i]?p:blue;
                    }else p=q==scene[i]?q:blue;
                }
                if(p==q){out[i]=p;continue;}
                out[i]=((((p>>16)&255u)*a+((q>>16)&255u)*b)>>8<<16)|((((p>>8)&255u)*a+((q>>8)&255u)*b)>>8<<8)|
                       (((p&255u)*a+(q&255u)*b)>>8);
            }
            --fade_left;
        }else fade_left=0;
        last=target;last_scene=scene;last_id=now;
        use=true;
    }
};
} // namespace viewer_unit_info
