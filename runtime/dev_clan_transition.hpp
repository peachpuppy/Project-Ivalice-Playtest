#pragma once
#include "dev_window_clan.hpp"

// The DS slides whole windows across its parchment. Half of a departing list
// and the empty sheet underneath are never new pages. Keep the last complete
// composition through that animation and switch directly to the next page.
namespace viewer_clan_transition {
using namespace viewer_clan;

inline bool home_ready(const uint32_t* upper,const uint32_t* lower){
    if(!lower || page(upper,lower)!=Page::home)return false;
    const auto gold=[&](int y){
        return viewer_hud::close_to(lower[y*256+83],0xd38e45,8) &&
               viewer_hud::close_to(lower[y*256+84],0x382814,8);
    };
    return gold(54) && gold(172) && home_row(lower)>=0;
}

inline int parchment_light(const uint32_t* lower){
    // Fixed parchment details, also visible before the Home commands slide in.
    // Fit one brightness to all RGB channels. A brown world map cannot qualify
    // just by sharing the same average luminance as this sheet.
    struct Probe {int x,y;uint32_t color;};
    constexpr Probe paper[]={{124,0,0xe7ae5d},{208,0,0x9e6d34},{145,20,0xd7964d},
                             {187,21,0xc7863c},{254,36,0x6d3c14}};
    int sum=0,reference=0;
    for(const auto& p:paper){
        sum+=(lower[256*p.y+p.x]>>16)&255;
        reference+=(p.color>>16)&255;
    }
    int light=std::min(256,(sum*256+reference/2)/reference);
    if(light<10)return -1; // solid black alone is not evidence of Clan entry
    if(light<40){
        const uint32_t bright=lower[124],weave=lower[208],rim=lower[36*256+254];
        // The world map has one continuous top border. At the last two fade
        // levels its colours are close to the parchment, but its top corners
        // stay brighter than its right edge. On parchment both ends of the
        // sheet have identical ink, and its top weave has distinct values.
        if((lower[2]&0xffffffu)!=(rim&0xffffffu) || (bright>>16&255)<=(weave>>16&255))return -1;
        if(int((bright>>16)&255)-int((rim>>16)&255)<4 ||
           int((bright>>8)&255)-int((rim>>8)&255)<4)return -1;
    }
    for(const auto& p:paper){
        const uint32_t pixel=lower[256*p.y+p.x];
        for(int shift=0;shift<=16;shift+=8){
            const int expected=(((p.color>>shift)&255)*light+128)/256;
            if(std::abs(int((pixel>>shift)&255)-expected)>10)return -1;
        }
    }
    return light;
}

inline bool native_document(const uint32_t* lower){
    const auto at=[&](int x,int y){return lower[256*y+x]&0xffffffu;};
    // Quest detail has a full-height panel and its own orange PAGE control.
    // Territory has a map followed by the live CHAMP entry. Both have their
    // own interactions and already had a standalone native layout in build 07
    // (v0.4.3: Territory is drawn in its own 16:9 layout, dev_window_clan_territory.hpp,
    // and is recognised on its own in State::update).
    const bool detail=at(100,12)==0x4d1c1c && at(4,33)==0x1c1004 && at(4,110)==0x1c1004 &&
        at(4,129)==0x1c1004 && at(4,174)==0xff8e0c && at(2,188)==0x6d3c14;
    return detail || territory_page(lower);
}

inline bool black_lower(const uint32_t* lower){
    // Most live frames fail one of these two reads; inspect the entire lower
    // plane only to establish a genuine scene boundary.
    return (lower[0]&0xffffffu)==0 && (lower[96*256+128]&0xffffffu)==0 &&
           std::all_of(lower,lower+256*192,[](uint32_t p){return (p&0xffffffu)==0;});
}

struct State {
    bool visible=false;
    std::vector<uint32_t> canvas;
    Layout hits;

    void reset(){
        visible=false;
        hits.pieces.clear();
        frozen.clear();
        canvas.clear();
        crossed_black=false;
        has_complete_page=false;
        unknown_frames=0;
        awaiting_entry=false;
        last_light=-1;
        territory_shown=false;
        after_territory=false;
        left_territory=false;
    }

    void update(const uint32_t* upper,const uint32_t* lower,const uint32_t*,int,
                bool clan_open,const uint32_t* parchment,const DrawData& data){
        if(!upper || !lower){reset();return;}
        const bool clan_upper=viewer_hud::clan_upper(upper);
        // The window hands the Clan Menu's parchment to the System menu when the lower screen fades
        // out, so Territory (reached through black) keeps its own copy of that sheet.
        if(parchment && sheet.empty())sheet.assign(parchment,parchment+256*192);
        const uint32_t* territory_paper=parchment?parchment:sheet.empty()?nullptr:sheet.data();
        // A restored state can start directly on a finished subpage without
        // traversing Home or its preceding fade.
        Page next=(clan_open || clan_upper)?page(upper,lower):Page::other;
        if(next==Page::home && !home_ready(upper,lower))next=Page::other;
        // v0.4.3 (audit #28): Territory has its own 16:9 layout. The game reaches it through a
        // fade to black, which ends the Clan Menu's ownership of quest pages (d7d464c), so the
        // page and the Clan upper screen alone identify it.
        const bool territory=clan_upper && territory_page(lower);
        const bool document=territory || ((clan_open || (visible && clan_upper && !crossed_black)) &&
                            next==Page::other && native_document(lower));
        if(next!=Page::other || document){
            // Report composes from the live board each frame. Its native Help
            // bubble moves with the board and must never be held behind it.
            compose(upper,lower,canvas,territory?territory_paper:parchment,data,&hits);
            visible=true;
            crossed_black=false;
            has_complete_page=true;
            unknown_frames=0;
            awaiting_entry=false;
            frozen.clear();
            last_light=-1;
            territory_shown=territory;
            after_territory=false;
            left_territory=false;
            return;
        }
        // Fading out: the finished layout. Fading in: only after the screen went black from a Clan page
        // other than Territory (the way back from Territory leads to the Clan Menu's parchment).
        const bool may_fade=(territory_shown && has_complete_page && !crossed_black) || (crossed_black && !left_territory);
        if(const int fade=clan_upper && may_fade?territory_light(lower):-1;fade>=0){
            // Territory fading. Out: dim the finished layout. In: lay out the page rebuilt at
            // full brightness, then dim it, so the game's original window never shows.
            visible=true;
            if(!territory_shown || !has_complete_page || crossed_black){
                territory_restore(lower,fade,restored);
                compose(upper,restored.data(),canvas,territory_paper,data,&hits);
                has_complete_page=false;
                territory_shown=true;
                frozen.clear();
                last_light=-1;
            }
            hold(fade);
            return;
        }
        const int light=parchment_light(lower);
        if(!visible && !clan_open){
            // A reduced-brightness sheet can introduce a card only after the
            // map has actually finished fading away. An unrelated bright
            // scene consumes that boundary. Settled cards above bypass it.
            if(!clan_upper){awaiting_entry=false;return;}
            if(light<0){
                awaiting_entry=black_lower(lower);
                return;
            }
            if(!awaiting_entry)return;
        }
        const bool ambiguous=visible && !crossed_black && clan_upper && clan_open &&
                             (light<0 || light>=248) && !viewer_hud::faded_out(lower);
        if(ambiguous && ++unknown_frames>48){
            // A newly encountered stable dialog may share the exposed edges
            // of the parchment sheet. Let the real page and controls through
            // once it has exceeded the longest observed window animation.
            compose(upper,lower,canvas,parchment,data,&hits);
            has_complete_page=true;
            frozen.clear();
            last_light=-1;
            return;
        }
        if(visible && viewer_hud::faded_out(lower)){
            // The lower screen goes fully dark on leaving Clan; the DS upper
            // page can remain visible here. Release on the first content from
            // the parent scene, even when that frame is still mostly dark.
            const bool black=black_lower(lower);
            if(crossed_black && !black && light<0){reset();return;}
            crossed_black=crossed_black || black;
            if(black && territory_shown){
                // Back from Territory: the Clan Menu's parchment fades in next, like entering Clan.
                territory_shown=false;
                after_territory=true;
                left_territory=true;
                has_complete_page=false;
            }
            if(after_territory && !black && light>=0){
                after_territory=false;
                entry(upper,lower,parchment,data,clan_upper,light);
            }
            hold(light<0?0:light);
        }else if(light>=0){
            visible=true;
            if(!has_complete_page)entry(upper,lower,parchment,data,clan_upper,light);
            hold(light);
        }else if(visible && !crossed_black && clan_open && clan_upper){
            hold(256);
        }else{
            reset();
        }
    }

private:
    bool crossed_black=false;
    bool has_complete_page=false;
    bool awaiting_entry=false;
    unsigned unknown_frames=0;
    int last_light=-1;
    bool territory_shown=false;   // the canvas holds the Territory layout
    bool after_territory=false;   // black after Territory: the next sheet is the Clan Menu's
    bool left_territory=false;    // ... and no Territory fade-in until a real page is composed
    std::vector<uint32_t> frozen;
    std::vector<uint32_t> restored;
    std::vector<uint32_t> sheet;  // the Clan Menu's parchment, kept for Territory (never cleared)
    void entry(const uint32_t* upper,const uint32_t* lower,const uint32_t* parchment,
               const DrawData& data,bool stats_ready,int light){
        if(parchment || light>=250)paper(parchment?parchment:lower,upper,canvas);
        else{
            // Before the first full-colour paper sheet exists, use its edge
            // colours. Sampling a darkening texture and fading it again would
            // dim it twice.
            canvas.assign(width*height,0x6d3c14);
            rounded(canvas,4,0,width-8,height,4,0x965d2c);
            rounded(canvas,8,2,width-16,height-4,4,0xae7d3c);
        }
        shell(canvas);
        hits.pieces.clear();
        if(stats_ready)home_ledger(upper,nullptr,canvas,data,hits);
        else label(canvas,data,23,23,"Clan Info",0x532b23,0x8b4630,0xffdda2);
        frozen.clear();
        last_light=-1;
    }
    void hold(int light){
        // A menu moving on the DS no longer owns the old touch rectangles.
        hits.pieces.clear();
        if(canvas.empty())canvas.assign(width*height,0);
        if(frozen.empty())frozen=canvas;
        if(last_light==light)return;
        last_light=light;
        if(light==256){canvas=frozen;return;}
        for(size_t i=0;i<canvas.size();++i){
            uint32_t rgb=frozen[i];
            canvas[i]=(((rgb&0xff00ff)*light>>8)&0xff00ff) |
                      (((rgb&0x00ff00)*light>>8)&0x00ff00);
        }
    }
};
} // namespace viewer_clan_transition
