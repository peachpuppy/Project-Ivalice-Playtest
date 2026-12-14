#pragma once

#include "dev_window_shop.hpp"
#include <array>

namespace viewer_selected_unit {

// The active message may be the parked or moving command list. Never
// extend a hand-off over a different modal (e.g. a Dismiss confirmation).
inline bool command_or_idle(const viewer_shop::Ram& r){
    if(!r.p)return false;
    const auto node=r.u32(0x021299f0);
    if(!node)return true;
    if(node%4 || !r.ok(node,0x6a6))return false;
    const auto size=r.u32(node+0x14);
    return (size==0x00640064 || size==0x00540064) &&
           r.u32(node+0x69c)==0x00050003 && r.u32(node+0x6a0)==0x00070006;
}

struct State {
    bool visible=false,interactive=false,opening=false,closing=false,description_ready=false;
    bool passive_help=false,pre_entry=false;
    int row=-1,x=0,y=0;
    int commands=5; // Dispatch > Equip Units opens a four-command Unit Menu (no Dismiss Unit).
    std::array<bool,5> enabled{};
    std::array<uint32_t,5> label{}; // Pointers to the game's current, encoded command names.
};

// The caller has a valid party-unit tracker. The roster and its command window
// share both the Unit Info widget and footer 0x23, even when only browsing.
// Follow the native message manager's five-command list instead. Never
// forward touch to a sliding menu or to one underneath a confirmation.
inline State read(const viewer_shop::Ram& r){
    if(!r.p || r.u32(0x02132434)!=0 || r.u32(0x021326d4)!=0)return {};
    const auto count=r.u32(0x021310a8);
    if(count<5 || count>28)return {};
    const auto party=r.u32(0x02130fc8+3*4),roster=r.u32(0x02130fc8+4*4);
    if(party%4 || roster%4 || r.u32(party)!=0x02132fc0 || r.u32(roster)!=0x020ddc10)return {};
    const auto manager=r.u32(0x021299ec),active=r.u32(0x021299f0);
    if(manager%4 || !r.ok(manager,4))return {};

    State result;
    bool description=false,passive_help=false;
    uint32_t previous=0,node=r.u32(manager);
    for(unsigned i=0;node;++i){
        if(i>=128 || node%4 || !r.ok(node,8) || r.u32(node)!=previous)return {};
        // The description is a separate native window. Check that its text phase
        // has settled before sampling it; a new unit's text must not be cached early.
        if(r.ok(node,0x28c) && r.u32(node+0x274)==node && r.u32(node+0x288)==2 &&
           r.u16(node+0x14)>=248 && r.u16(node+0x14)<=256 &&
           r.u16(node+0x10)<=4 && r.u16(node+0x12)<=16){
            const auto mode=r.u32(node+0x270);
            description|=mode==0x1066;
            // Command explanations own a passive text box while the command
            // list releases focus in place. Its sibling has the same mode as
            // a closing command list, but the current text still changes.
            passive_help|=mode==6 && !active && r.u32(node+0x10)==0x00100000 &&
                          r.u32(node+0x14)==0x003800ff;
        }
        // The Unit Menu's command list: five commands in a 100x100 window at y 72, or, from
        // Dispatch > Equip Units, four in a 100x84 window at y 88 (main-PC RAM, build 25,
        // frames 10905-11002: +0x68c 0x0404, +0x6a4 0).
        const bool five=r.ok(node,0x6a6) && r.u32(node+0x14)==0x00640064 &&
                        r.u16(node+0x68c)==0x0505 && r.u16(node+0x6a4)==8;
        const bool four=r.ok(node,0x6a6) && r.u32(node+0x14)==0x00540064 &&
                        r.u16(node+0x68c)==0x0404 && r.u16(node+0x6a4)==0;
        if((five || four) && r.u32(node+0x69c)==0x00050003 && r.u32(node+0x6a0)==0x00070006){
            if(result.visible || result.pre_entry)return {};
            const auto mode=r.u32(node+0x270);
            const int x=r.u16(node+0x10),y=r.u16(node+0x12);
            // 0x610 / 0x600 at x=256 are off-screen. Inactive Jobs, ability,
            // and other child menus can leave this same command list allocated.
            const bool focused=node==active && mode==0x616;
            const bool retiring=!active && mode==0x606;
            const bool entering=node==active && mode==0x610;
            const bool parked=focused && x==256;
            const int rows=five?5:4;
            if((parked || ((focused || retiring || entering) && x>=156 && x<256)) && y==(five?72:88)){
                const int row=r.u8(node+0x68e);
                if(row>=rows)return {};
                result.commands=rows;
                for(int j=0;j<rows;++j){
                    const auto line=r.u32(node+0x274+j*4);
                    if(line%4 || !r.ok(line,0x126) || r.u32(line+0x120)!=node)return {};
                    const auto ink=r.u16(line+0x124);
                    if(ink!=0x7fff && ink!=0x4210)return {};
                    result.enabled[j]=ink==0x7fff;
                    result.label[j]=r.u32(line+0x11c);
                    if(!r.ok(result.label[j],1))return {};
                }
                // The active five-command list initially waits just beyond
                // the edge while its job description opens independently.
                // Keep the last roster image until the list starts moving.
                result.pre_entry=parked;
                result.visible=!parked;
                result.interactive=focused && x==156;
                result.opening=!parked && (entering || (focused && x>156));
                result.closing=retiring;
                result.row=row;result.x=x;result.y=y;
            }
        }
        previous=node;node=r.u32(node+4);
    }
    result.passive_help=result.visible && result.closing && result.x==156 && passive_help;
    result.description_ready=result.visible && (description || result.passive_help);
    return result;
}
// The roster itself, with no dialog or child page owning input: the party and
// roster widgets of the Unit Menu scene, guest step 0, no active text window.
// A focused window wholly beyond the right edge (x >= 256) blocks nothing:
// after a unit's command menu closes, the game leaves a 100x84 command window
// parked there, focused, while the roster is browsed again (main-PC RAM,
// Dispatch > Equip Units, frame 11080: mode 0x610 at 256,88).
inline bool roster_idle(const viewer_shop::Ram& r){
    if(!r.p || r.u32(0x02132434)!=0 || r.u32(0x021326d4)!=0)return false;
    const auto count=r.u32(0x021310a8);
    if(count<5 || count>28)return false;
    const auto party=r.u32(0x02130fc8+3*4),roster=r.u32(0x02130fc8+4*4);
    if(party%4 || roster%4 || !r.ok(party,4) || !r.ok(roster,4) ||
       r.u32(party)!=0x02132fc0 || r.u32(roster)!=0x020ddc10)return false;
    const auto active=r.u32(0x021299f0);
    if(!active)return true;
    const auto manager=r.u32(0x021299ec);
    if(manager%4 || !r.ok(manager,4))return false;
    uint32_t previous=0,node=r.u32(manager);
    for(unsigned i=0;node;++i){
        if(i>=128 || node%4 || !r.ok(node,0x28c) || r.u32(node)!=previous)return false;
        if(node==active)return r.u16(node+0x10)>=256;
        previous=node;node=r.u32(node+4);
    }
    return false;
}
} // namespace viewer_selected_unit
