#pragma once
#include "dev_dispatch_cards.hpp"

namespace viewer_dispatch {
enum class Page {none,original,leader,place,browse,question,arriving};

// Pub acceptance and Equip use other scenes. Inside Dispatch, the formation
// controller persists when tutorial text, a dialog or an exit owns input.
// Only reflow the two verified control sets. Keep both original screens for
// every other state so conditional quest messages and controls stay usable.
struct Reading {Page page=Page::none;Rect box{};};
// A native question owns input: the formation's own Yes/No window (mode 0x16),
// settled and wholly over the field. Spare RAM 2026-12-10, build 18, frames
// 11790-11900 and 12030+: "Cancel dispatch party and exit?" at 51,64 153x56.
inline Rect question_box(const viewer_shop::Ram& r){
    const auto manager=r.u32(0x021299ec),active=r.u32(0x021299f0);
    if(!active || manager%4 || !r.ok(manager,4))return {};
    uint32_t previous=0,node=r.u32(manager);
    for(int count=0;node;++count){
        if(count>=128 || node%4 || !r.ok(node,0x28c) || r.u32(node)!=previous)return {};
        if(node==active){
            // 0x16 open; on the answer it closes in place as 0x56, then 0x50 (frames 11901-11908).
            const auto mode=r.u32(node+0x270);
            if(r.u32(node+0x274)!=node || (mode!=0x16 && mode!=0x56 && mode!=0x50))return {};
            const Rect b{r.u16(node+0x10),r.u16(node+0x12),r.u16(node+0x14),r.u16(node+0x16)};
            if(b.w<16 || b.h<16 || b.x<field_source_x+2 || b.x+b.w>field_source_x+field_width-2 ||
               b.y<40 || b.y+b.h>158)return {};
            return b;
        }
        previous=node;node=r.u32(node+4);
    }
    return {};
}
inline Reading read_state(const viewer_shop::Ram& r);
inline Page read(const viewer_shop::Ram& r){return read_state(r).page;}
inline Reading read_state(const viewer_shop::Ram& r){
    constexpr uint32_t scene=0x0212ee24,widget_count=0x021310a8,widgets=0x02130fc8;
    constexpr uint32_t formation=0x02135158,button=0x020deb14;
    if(r.u32(scene)!=0x000c0002)return {};
    const unsigned count=r.u32(widget_count);
    if(count>28 || count==0)return {};
    bool owns=false,modal=r.u32(0x021299f0)!=0,unexpected=false;
    unsigned placement_buttons=0,leader_buttons=0,button_count=0,browse_buttons=0;
    for(unsigned i=0;i<count;++i){
        const uint32_t node=r.u32(widgets+4*i);
        if(!node)continue;
        if(node%4 || !r.ok(node,4))return {};
        const uint32_t type=r.u32(node);
        owns|=type==formation;
        modal|=type==0x0213d3dc || type==0x020e2588;
        if(type!=button)continue;
        if(!r.ok(node,0x80))return {};
        ++button_count;
        switch(r.u32(node+0x7c)){
        case 0x63:++leader_buttons;break;
        case 0x11:placement_buttons|=1;break;
        case 0x06:placement_buttons|=2;break;
        case 0x01:placement_buttons|=4;break;
        case 0x02:placement_buttons|=8;break;
        case 0x12:placement_buttons|=16;break;
        // While a unit is browsed for placement A reads Place Unit and R Swap Units.
        case 0x04:browse_buttons|=1;break;
        case 0x05:browse_buttons|=2;break;
        default:unexpected=true;
        }
    }
    if(!owns)return {};
    if(!modal && !unexpected){
        if(button_count==1 && leader_buttons==1)return {Page::leader};
        if(button_count==5 && placement_buttons==31)return {Page::place};
        if(button_count==5 && browse_buttons==3 && placement_buttons==(1|8|16))return {Page::browse};
        // Back from Equip Units the formation is drawn before its controls exist
        // (RAM frame 11250: no buttons, no window). Show it; nothing to tap yet.
        if(button_count==0)return {Page::arriving};
    }
    if(!unexpected && button_count==5 && placement_buttons==31){
        const auto box=question_box(r);
        if(box.w)return {Page::question,box};
    }
    return {Page::original};
}

struct View {
    Canvas canvas;
    Layout hits;
    bool visible=false,native_pair=false;
    // The portrait and name plate slide in and out for a few frames when a unit
    // is picked, swapped or put back (frames 11329-11333, 11423-11445,
    // 11535-11554): keep the last card, without touch targets, for that slide.
    static constexpr int max_hold=30;
    int held=0;bool shown=false;
    void reset(){visible=native_pair=false;hits.pieces.clear();}
    void update(const uint32_t* upper,const uint32_t* lower,const uint8_t* ram,
                const viewer_jobs_portrait::Catalog* portraits=nullptr){
        reset();
        const auto state=read_state({ram});
        const Page page=state.page;
        if(page==Page::none){shown=false;held=0;return;}
        if(page==Page::leader)visible=draw(canvas,hits,upper,lower,LayoutStage::leader);
        else if(page!=Page::original){
            Hidden hidden;
            if(page==Page::question)hidden.box=state.box;
            // Either set of controls can show either picture while the portrait
            // arrives or leaves: try the plain formation, then the browsed unit.
            visible=draw(canvas,hits,upper,lower,LayoutStage::place,hidden);
            if(!visible && portraits && page!=Page::question){
                hidden.face=portraits->match(lower);
                if(hidden.face)visible=draw(canvas,hits,upper,lower,LayoutStage::place,hidden);
            }
            if(visible && page==Page::arriving)hits.pieces.clear();
            if(!visible && shown && held<max_hold){
                ++held;visible=true;hits.pieces.clear();
                native_pair=false;return;
            }
        }
        if(visible)held=0;
        shown=visible;
        native_pair=!visible;
    }
};
} // namespace viewer_dispatch
