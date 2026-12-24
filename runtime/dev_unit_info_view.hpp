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
#include "dev_card_numbers.hpp"
#include "dev_jobs_backdrop.hpp"
#include <algorithm>
#include <cstdint>
#include <vector>

namespace viewer_unit_info {
using Canvas=std::vector<uint32_t>;
constexpr int width=384,height=216;
constexpr uint64_t plain_id=viewer_card_number::plain_roster;  // the plain roster's layout id (cards use any other non-zero id)

// Which rows to ask for (dev_geometry_set_presented_ui): 1 without the game's windows, 2 the
// roster with them, 0 the game's own. items: Item List covers the Unit Menu's roster and its
// list is sliding, so the first picture after it can only be the roster; asked early, because a
// request takes two pictures. sliding: the roster owns input but its (X) Item List tab is not in place, so its
// windows are moving in or out and the unit's card stands for them.
inline int rows_wanted(bool card,bool items,bool plain,bool sliding){
    return card || items?1:plain?(sliding?1:2):0;
}

struct Presenter {
    static constexpr int fade_frames=8,max_lag=3;
    Canvas out;          // this frame's picture when `use`
    bool use=false;      // false: the window shows its own picture (the game's frame) this frame
    bool live_card=false;// out is the card's own picture (its touch targets apply), not a held or fading one
    bool game=false;     // a Unit Info picture is wanted but the rows still show the game's windows: show the game's own
    int fade_left=0,lag=0;
    bool ability_swap=false;
    static constexpr bool text_page(uint64_t id){return viewer_card_number::text_page(id);}
    // The game can retire the command list before registering Equipment
    // or vice versa. Do not request ordinary rows in that short gap.
    static constexpr int max_bridge=18;
    int bridge=0;
    bool can_bridge()const{return last_id==viewer_card_number::unit_menu || last_id==viewer_card_number::gear_slots;} // commands or Equipment slots
    uint64_t last_id=0;  // layout of the last picture shown (0 none)
    Canvas scene,last,last_scene,from,from_scene,target;

    // The Item List stands over the roster and brings the same unit back. The roster card's panels
    // wait here meanwhile, and come back with the fade of the upper screen they stand for. Before,
    // they waited for the page to be readable: 29 bare pictures, the DS shows it after about 14.
    static constexpr uint64_t roster_id=viewer_card_number::roster_card;
    static constexpr int kept_limit=24;  // pictures at full light until the card itself must be there
    Canvas kept,kept_scene;
    uint32_t kept_unit=0;
    int kept_full=0,light=0;
    void forget(){kept.clear();kept_scene.clear();kept_unit=0;kept_full=light=0;}
    // Every picture of the Item List.
    void set_aside(uint32_t unit){
        if(!last.empty()){parent=last;parent_scene=last_scene;}
        if(last_id==roster_id && unit && !last.empty()){kept=last;kept_scene=last_scene;kept_unit=unit;kept_full=0;}
        const int d=leaving;clear();leaving=d;
    }
    // Before update(): the unit on the page and the light of its upper screen, 0 to 256.
    void returning(uint32_t unit,int level){
        light=std::clamp(level,0,256);
        if(kept.empty() || (unit==kept_unit && (light<256 || ++kept_full<=kept_limit)))return;
        forget();
        if(last_id==plain_id && last!=last_scene)last_id=roster_id; // they dissolve, not vanish
    }
    // The Item List leaves as on the DS: the page goes down, the live roster stands behind it.
    // native: how far the game's own list has come (it covers 169 rows). The rows without windows
    // arrive a few pictures after the start, so the page catches up at the slide's own top speed,
    // and it finishes the way when the game has already closed its list.
    static constexpr int slide_step=24;
    Canvas page;
    int down=0;
    void slide(){
        if(page.empty())return;
        if(down>=height){page.clear();return;}
        std::copy(page.begin(),page.end()-static_cast<ptrdiff_t>(down)*width,out.begin()+static_cast<ptrdiff_t>(down)*width);
        live_card=false;
    }
    bool slide_out(const Canvas& card,int native,int frame,const uint32_t* wide,int stride){
        if(native<=0)leaving=0;
        if(frame!=1 || native<=0 || !wide || stride<=256 || card.size()!=static_cast<size_t>(width)*height ||
           !viewer_jobs::roster_floor(wide,stride))return false;
        viewer_jobs::roster_scene(scene,wide,stride);
        page=card;down=std::min(leaving+slide_step,std::max(leaving,native*height/169));leaving=down;
        out=last=last_scene=scene;last_id=plain_id;use=true;live_card=false;
        slide();
        return true;
    }
    int leaving=0; // how far down the page was in the last picture
    // The Item List's way in: the page comes up over the one it was opened from, as far as the game's own list has
    // come. native: rows that one still has to go (163 at first sight, 0 in place). What stood there stays, with its
    // panels over the live roster; without such rows it is the last picture itself.
    Canvas parent,parent_scene;
    bool slide_in(const Canvas& card,int native,int frame,const uint32_t* wide,int stride){
        const size_t all=static_cast<size_t>(width)*height;
        if(native<=0 || card.size()!=all || parent.size()!=all){parent.clear();parent_scene.clear();return false;}
        out=parent;
        if(frame==1 && wide && stride>256 && parent_scene.size()==all && viewer_jobs::roster_floor(wide,stride)){
            viewer_jobs::roster_scene(scene,wide,stride);
            for(size_t i=0;i<all;++i)if(parent[i]==parent_scene[i])out[i]=scene[i];
        }
        const ptrdiff_t below=static_cast<ptrdiff_t>(std::min(height,native*height/169))*width;
        std::copy(card.begin(),card.end()-below,out.begin()+below);
        use=true;live_card=false;
        return true;
    }
    void reset(){clear();forget();parent.clear();parent_scene.clear();}
    void clear(){page.clear();down=leaving=0;ability_swap=false;use=live_card=game=false;bridge=fade_left=lag=0;last_id=0;last.clear();last_scene.clear();from.clear();from_scene.clear();}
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
        if(want!=2)forget();
        if(want==1 && card && frame==1){target=*card;now=id;lag=0;live_card=true;}
        else if(want==1 && !card && frame==1){
            if(!have_last){reset();return;}
            held(target);now=last_id;lag=0;
        }else if(want==2 && (frame==2 || (frame==1 && (!have_last || last_id==plain_id || !kept.empty())))){
            // Rows without the game's windows serve too: at the return from Item List the windows
            // only slide back in, and the card that replaces them is a few pictures away.
            target=scene;now=plain_id;lag=0;
            if(light && kept.size()==target.size()){
                const uint32_t b=static_cast<uint32_t>(light),a=256u-b;
                for(size_t i=0;i<target.size();++i)if(kept[i]!=kept_scene[i]){
                    const uint32_t p=scene[i],q=kept[i];
                    target[i]=((((p>>16)&255u)*a+((q>>16)&255u)*b)>>8<<16)|((((p>>8)&255u)*a+((q>>8)&255u)*b)>>8<<8)|
                              (((p&255u)*a+(q&255u)*b)>>8);
                }
                now=last_id==plain_id && light<256?plain_id:roster_id;
            }
        }
        else if(have_last && lag<max_lag){++lag;held(target);now=last_id;}   // rows from before the switch
        else if(frame==2){target=scene;now=plain_id;}                        // a plain roster frame (windows kept)
        else{const bool wanted=want!=0;reset();game=wanted;return;}          // the game's own picture
        if(now!=last_id && last_id!=0 && have_last){
            // Two text-heavy cards cannot share a dissolve without drawing
            // labels over each other.
            ability_swap=(text_page(last_id) || text_page(now)) && last_id!=plain_id && now!=plain_id;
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
                    }else p=q==scene[i] && from[i]==from_scene[i]?q:blue; // also what the old page had covered
                }
                if(p==q){out[i]=p;continue;}
                out[i]=((((p>>16)&255u)*a+((q>>16)&255u)*b)>>8<<16)|((((p>>8)&255u)*a+((q>>8)&255u)*b)>>8<<8)|
                       (((p&255u)*a+(q&255u)*b)>>8);
            }
            --fade_left;
        }else fade_left=0;
        last=target;last_scene=scene;last_id=now;
        use=true;
        if(!page.empty()){down+=slide_step;slide();}
    }
};
// Whether the window repeats its last picture while a page's first one is not ready. Not while the Unit Menu
// opens: the roster glides to the chosen unit during that wait, and the presenter has the old panels over the
// live roster. Repeating the picture held the units for five pictures and then moved them 17 px at once
// (menu route "slots", 2162-2167). Nor on the way to the Item List: the game's portrait and HP window are still leaving,
// and a strip of them stood at the left edge for ten pictures (2458-2468). live: one of these two.
inline bool still_picture(bool holding,bool live,const Presenter& p){return holding && !(live && p.use);}
} // namespace viewer_unit_info
