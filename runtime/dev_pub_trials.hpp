#pragma once
#include "dev_window_clan.hpp"
#include "dev_window_shop.hpp"

// v0.4.3 top-screen audit gap 7 (owner choice B, Dec 8): Pub > Clan Trials.
//
// On the DS the trials list and each trial's notice are on the lower screen; the upper screen
// keeps the clan sheet, whose CLAN TALENTS block and CP are what every trial is judged on
// ("Eligibility: All clan talents must exceed 1"). Widescreen showed only the lower screen. This
// card is a 16:9 page like the auction card: the game's lower screen in a 4:3 frame at the left
// (the room is not widened while it is up), and beside it the sheet's CLAN TALENTS heading, the
// four talent bars with their numbers, and CP, at the game's own size and in the sheet's own
// look, read live from the upper screen. The game keeps the list, cursor, scrolling, L / R, pages
// and every choice; stylus taps on the frame reach the game's lower screen.
//
// When it shows is decided from game memory (`trials_page`), never from pixels or frame counts.
namespace viewer_pub_trials {
using Canvas=std::vector<uint32_t>;
using viewer_clan::Rect;
using viewer_clan::width;
using viewer_clan::height;

// ---- Game state (read-only) ----
// Measured on the spare laptop (report v043-gap7, headless snapshots of the Pub routes): the Pub
// room widget (handler 0x020F8434, always in the live-widget list while the Pub's pages are up)
// points at its open list (+0xD0) and its open notice (+0xD4). Quest Roster, Clan Trials and
// Rumors share the list widget (handler 0x021383FC) and quests and trials share the notice widget
// (0x0213CC28); what each one shows is its kind, the low byte of +0x84:
//   list   1 Quest Roster, 3 Clan Trials, 0 Rumors (the next byte is the tab)
//   notice 1 a quest, 6 a clan trial (the high half is the quest / trial number; the next byte is a
//          flag the game sets for one frame after B, e.g. 0x0206 at frame 8961, which the first
//          spare window run showed as a one-frame drop when the whole low half was compared)
// Going from the list to a notice and back, the room swaps the two pointers in the same game
// frame (the notice is pointed at one frame before it joins the widget list), so the page is
// never "between" pages. Leaving the list for the Pub menu clears the list pointer.
constexpr uint32_t widget_base=0x02130fc8,count_address=0x021310a8;
constexpr uint32_t room_widget=0x020f8434,list_widget=0x021383fc,notice_widget=0x0213cc28;
constexpr uint32_t room_list=0xd0,room_notice=0xd4,kind_field=0x84;
constexpr uint32_t trials_list_kind=3,trial_notice_kind=6;
enum class Page : uint8_t { none,list,notice };
inline Page trials_page(const uint8_t* ram){
    if(!ram)return Page::none;
    const viewer_shop::Ram r{ram};
    const auto object=[&](uint32_t address,uint32_t handler){
        return address && address%4==0 && r.ok(address,kind_field+4) && r.u32(address)==handler;
    };
    const uint32_t count=r.u32(count_address);
    if(count==0 || count>64)return Page::none;
    for(uint32_t i=0;i<count;++i){
        const uint32_t room=r.u32(widget_base+4*i);
        if(!object(room,room_widget) || !r.ok(room,room_notice+4))continue;
        const uint32_t list=r.u32(room+room_list),notice=r.u32(room+room_notice);
        if(object(list,list_widget) && (r.u32(list+kind_field)&0xffu)==trials_list_kind)return Page::list;
        if(object(notice,notice_widget) && (r.u32(notice+kind_field)&0xffu)==trial_notice_kind)return Page::notice;
        return Page::none;
    }
    return Page::none;
}

// ---- The card ----
constexpr int page_x=6,page_y=12;                  // the game's lower screen (256 x 192) on the card grid
constexpr Rect sheet{155,18,101,138};              // CLAN TALENTS heading, four bars, CP (DS upper screen)
constexpr int sheet_x=270,sheet_y=(height-sheet.h)/2;
constexpr uint32_t sheet_paper=0xd3c379,frame_rim=0x795637;

// The card without the live pictures (drawn once).
inline void background(Canvas& c){
    viewer_clan::system_paper(nullptr,c);
    viewer_clan::card(c,3,1,width-6,height-2);
    viewer_clan::rounded(c,page_x-2,page_y-2,256+4,192+4,3,frame_rim);
}
// The sheet's block on the card paper: every pixel but the sheet's own paper colour.
inline void talents(const uint32_t* upper,Canvas& c){
    for(int y=0;y<sheet.h;++y)for(int x=0;x<sheet.w;++x){
        const uint32_t v=upper[(sheet.y+y)*256+sheet.x+x]&0xffffffu;
        if(v!=sheet_paper)c[static_cast<size_t>(sheet_y+y)*width+sheet_x+x]=v;
    }
}

// The 16:9 HUD moves the game's edge pieces (the B pill, the PAGE / PREVIOUS/NEXT strip) out to the
// widened edges; the window turns that off while this card is up (dev_window_wide_hud), so the
// game draws them at their DS places. Only the card's first frame was drawn before it knew: there
// each moved group (`ui`, from the runtime) is copied back from the widened picture to its DS place.
inline void restore_moved(Canvas& c,const uint32_t* wide,int stride,const viewer_hud::UiLayout* ui){
    if(!wide || !ui || !ui->valid || stride<=256 || stride>448)return;
    const int side=(stride-256)/2;
    for(int k=0;k<ui->n && k<viewer_hud::ui_max_groups;++k){
        const viewer_hud::UiGroup& g=ui->g[static_cast<size_t>(k)];
        if(g.scene || !g.dx)continue;
        for(int y=std::max(0,g.y0);y<=std::min(191,g.y1);++y)for(int x=std::max(0,g.x0);x<=std::min(255,g.x1);++x){
            const int sx=x+g.dx+side;
            if(sx>=0 && sx<stride)c[static_cast<size_t>(page_y+y)*width+page_x+x]=wide[y*stride+sx];
        }
    }
}

struct Card {
    Canvas canvas;
    viewer_clan::Layout hits;
    void reset(){canvas.clear();hits.pieces.clear();}
    // `sheet_shown`: the upper screen is the clan sheet (viewer_hud::clan_upper). Otherwise the
    // talents column stays plain card paper rather than showing anything else. `wide` / `stride` /
    // `ui`: the widened picture and the groups the HUD moved in this frame (restore_moved).
    void draw(const uint32_t* upper,const uint32_t* lower,bool sheet_shown,
              const uint32_t* wide=nullptr,int stride=256,const viewer_hud::UiLayout* ui=nullptr){
        if(!lower){reset();return;}
        if(base.empty())background(base);
        canvas=base;
        hits.pieces.clear();
        for(int y=0;y<192;++y)std::copy_n(lower+y*256,256,canvas.data()+static_cast<size_t>(page_y+y)*width+page_x);
        restore_moved(canvas,wide,stride,ui);
        if(upper && sheet_shown)talents(upper,canvas);
        hits.map({0,0,256,192},page_x,page_y);
    }
private:
    Canvas base;
};
} // namespace viewer_pub_trials
