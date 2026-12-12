#pragma once
#include "dev_ability_cards.hpp"

namespace viewer_ability_cards {
// Only the game's equipped-slot list and category chooser belong to this card.
// R opens a separate detail screen with the stat page above and a skill grid below.
inline bool native_detail(const uint32_t* upper,const uint32_t* lower){
    using viewer_shop::px;
    return px(upper,14,120)==px(upper,140,4) && px(upper,14,120)!=px(upper,255,120) &&
           px(lower,15,125)==0x006da6 && px(lower,40,160)==0x006da6 && px(lower,6,125)==0x1c969e;
}

// The first visit's tutorial is a passive native text window, not Help: mode 6
// across the top of the lower screen (y 16, 56 high; the Set Abilities pages sit
// at x 4, 247 wide), with no Help dialog. Spare memory, 2026-12-10 (p10, frames
// 3100-3410): page 1 "You can assign a set of action abilities..." settled
// (phase 2), A at 3170 reveals page 2 "Choosing a set of abilities..." (phase 0,
// settled again from 3186), A at 3400 closes it (phase 4, gone by 3410). The game
// waits for A or a tap inside its box; B does nothing and nothing behind it takes input.
struct Tutorial {bool open=false,settled=false;};
inline Tutorial tutorial(const viewer_shop::Ram& r){
    const auto manager=r.u32(0x021299ec),active=r.u32(0x021299f0);
    if(manager%4 || !r.ok(manager,4))return {};
    Tutorial found;
    uint32_t previous=0,node=r.u32(manager);
    for(int count=0;node;++count){
        if(count>=128 || node%4 || !r.ok(node,8) || r.u32(node)!=previous)return {};
        if(r.ok(node,0x28c) && r.u32(node+0x274)==node && r.u32(node+0x270)==6 &&
           r.u16(node+0x10)<=8 && r.u16(node+0x12)==16 && r.u16(node+0x14)>=240 &&
           r.u16(node+0x14)<=256 && r.u16(node+0x16)==56){
            found.open=true;found.settled=r.u32(node+0x288)==2 && !active;
        }
        previous=node;node=r.u32(node+4);
    }
    return found;
}

// Returns where the native box's top-left lettering pixel lands on the card.
inline viewer_layout::Point draw_help(Canvas& c,const uint32_t* lower,Rect area,bool chooser){
    // The Help backing is usually wider than its message. Keep the original
    // lettering together and expand the card leftward for long lines.
    auto lettering=[](uint32_t v){return v==0xcfe7df || v==0x1c243c || v==0xff4d0c || v==0xffcf6d || v==0xfff7b6;};
    int last=0;
    for(int y=0;y<area.h;++y)for(int x=0;x<area.w;++x)
        if(lettering(px(lower,area.x+x,area.y+y)))last=std::max(last,x+1);
    const int w=std::max(220,last+8),h=area.h+4,x=375-w,y=185-h;
    box(c,x,y,w,h,0x123449,0x75dfd7,0x247d86);
    viewer_shop_cards::ink(lower,c,area,x+3,y+2,lettering);
    if(landed(lower,chooser)){
        if(chooser)pill(c,lower,info,{2,177,71,14},84,177);
        else pill(c,lower,clear,{166,161,69,14},250,161);
    }
    return {x+3,y+2};
}

struct State {
    viewer_shop_cards::Canvas canvas,base,next,floor;
    viewer_clan::Layout hits;
    std::vector<uint32_t> scratch;
    viewer_jobs_portrait::Portrait face{};
    uint32_t record=0;
    bool visible=false,holding_parent=false,chooser=false,interactive=false,help_open=false,tutorial_open=false;
    const viewer_shop_cards::Canvas& picture() const{return help_open?canvas:base;}

    void reset(){
        visible=holding_parent=interactive=help_open=tutorial_open=false;record=0;face={};
        base.clear();floor.clear();hits.pieces.clear();
    }
    uint32_t key_at(int x,int y) const{
        if(!interactive || tutorial_open)return 0; // Only a tap on the tutorial box reaches the game.
        const auto button=viewer_ability_cards::key_at(x,y,chooser);
        return help_open && button!=DEV_BUTTON_Y && button!=DEV_BUTTON_B?0:button;
    }
    void update(const uint32_t* upper,const uint32_t* lower,const uint32_t* wide,int stride,
                const viewer_fitting_room::Tracker& t,const viewer_law::Assets& assets,
                const viewer_jobs::RosterBackdrop& backdrop,const uint8_t* ram){
        using Page=viewer_jobs::UnitMenuPage;
        visible=holding_parent=interactive=help_open=tutorial_open=false;
        hits.pieces.clear();
        if(!ram || !upper || !lower || !t.active || !t.unit_menu || !t.unit.ok ||
           !t.unit.roster || !assets.font.ok() || !assets.page_art.ok()){
            reset();return;
        }
        if(record!=t.unit.record){reset();record=t.unit.record;}
        auto page=t.menu_state;
        if(!page.shows_abilities()){
            if(t.step==viewer_fitting_room::Step::choose_unit)
                page=viewer_jobs::read_unit_menu({ram},0,true);
            if(!page.shows_abilities()){base.clear();floor.clear();return;}
        }
        if(native_detail(upper,lower)){base.clear();return;}
        const bool slots=page.page==Page::ability_slots;
        const bool choices=page.page==Page::ability_choices;
        const bool ready=(slots || choices) && landed(lower,choices) &&
                         px(upper,13,96)==0x08b2b2 && px(upper,15,96)==0x1882cb;
        if(face.pixels.empty()){
            if(const auto* p=assets.jobs_portraits.match(lower))face=*p;
            else{holding_parent=!ready;return;}
        }
        const auto msg=viewer_jobs_cards::dialog({ram});
        const auto lesson=tutorial({ram});
        const auto area=msg.kind==viewer_jobs_cards::Overlay::help || lesson.open?
                        viewer_item_cards::message_box(lower):viewer_layout::Rect{};
        if(ready && (!area.w || area.y+area.h<=(choices?89:70))){
            if(!wide || stride<256){wide=lower;stride=256;}
            // A Help box covers the native floor sample in a 256-wide frame.
            // Keep the unobstructed roster from this visit behind the card.
            if(floor.empty() && (!area.w || stride>=320))backdrop.draw(floor,wide,stride);
            if(floor.empty())backdrop.draw(next,nullptr,0);else next=floor;
            viewer_jobs_cards::vitals(next,{&assets},t.unit);
            viewer_jobs_portrait::Catalog::draw(face,viewer_shop::Canvas{next.data(),viewer_clan::width,viewer_clan::height},0,viewer_clan::height);
            const bool covered_header=choices && area.w && area.y+area.h>57;
            if(render(next,hits,scratch,upper,lower,t,assets,page,!area.w,!covered_header)){
                // The native help can cover part of the set name while choices
                // remain visible. Preserve that heading only for the same chooser.
                if(covered_header && chooser && !base.empty())
                    for(int y=24;y<39;++y)std::copy_n(base.data()+y*viewer_clan::width+11,130,next.data()+y*viewer_clan::width+11);
                base.swap(next);chooser=choices;interactive=true;
            }else{hits.pieces.clear();base.clear();return;} // Unknown settled page: keep all original information.
        }
        if(base.empty()){
            // Never hold the roster over a tutorial: the original pair shows its text.
            holding_parent=!lesson.open;return;
        }
        visible=true;
        if(area.w){
            hits.pieces.clear();
            canvas=base;
            const auto at=draw_help(canvas,lower,area,chooser);
            help_open=true;
            if(lesson.open && msg.kind!=viewer_jobs_cards::Overlay::help){
                // The original accepts a stylus tap anywhere in the box.
                tutorial_open=true;interactive=lesson.settled;
                if(interactive)hits.map({area.x,area.y,std::min(area.w,viewer_clan::width-at.x),area.h},at.x,at.y);
            }else interactive=msg.ready;
        }else if(lesson.open){
            // The box is still growing or already gone from the screen while the
            // window remains: keep the card, accept nothing until it settles.
            tutorial_open=true;interactive=false;hits.pieces.clear();
        }
    }
};
}
