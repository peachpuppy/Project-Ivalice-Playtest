#pragma once
#include "dev_window_shop.hpp"
#include <array>

namespace viewer_party_equipment {

enum class Page { none,slots,inventory,question };
// The slots page's own Yes/Cancel question (Optimize). Spare RAM, build 23,
// frames 2972-3092: the window node opens as mode 0x166 (phase 0-2), waits as 0x176 with
// phase (+0x288) 7, keeps its box for a few frames after the answer (phase 4),
// then closes as 0x170 with the box already gone. Box 15,16 226x72.
enum class Question { none,opening,open,closing };
enum class Help { none,opening,open,closing };
struct State {
    Page page=Page::none;
    bool interactive=false,opening=false,closing=false;
    int slot=-1,row=-1,first=0,length=0;
    Question question=Question::none;
    int box_x=0,box_y=0,box_w=0,box_h=0;
    // Kept last (pages are brace-initialised). The game rebuilds both screens after Back from the
    // inventory (top screen black, formation only) before the slots page slides in again; the
    // view holds its last card for a limited time.
    bool rebuild=false;
    // Back to the Unit Menu: the slots page has slid away and the Unit Menu's command window holds
    // the (parked) focus; the window keeps this card only until the Unit Menu card can draw.
    bool leaving=false;
    // The slots page's own Help window (Y). Main-PC RAM, build 25, frames 2542-2647: it opens as mode 0x1066
    // with phase 0 (slot list unfocused), is up as 0x1066 phase 2 while the slot list keeps input and Help
    // follows the highlighted slot, and closes as 0x1067 (unfocused again) for about five frames. Box 2,4 252x72.
    Help help=Help::none;
};

namespace detail {
struct List {
    uint32_t flags=0;
    bool focused=false;
    int length=0,row=0,first=0;
};
inline bool list(const viewer_shop::Ram& r,uint32_t widget,List& out){
    const auto inner=r.u32(widget+8);
    if(inner%4 || !r.ok(inner,0xc8) || r.u32(inner)!=0x020b31e8)return false;
    out.flags=r.u32(widget+0x78);
    out.focused=(r.u32(inner+0xc4)&0x10)!=0;
    out.length=r.u16(inner+0x9c);
    out.first=r.u16(inner+0xa6);
    out.row=out.first+r.u16(inner+0xa4);
    return out.row<out.length;
}
struct Asked {Question phase=Question::none;int x=0,y=0,w=0,h=0;Help help=Help::none;};
inline Question question_phase(const viewer_shop::Ram& r,uint32_t node,uint32_t modal){
    const auto mode=r.u32(node+0x270),phase=r.u32(node+0x288);
    // While the box opens the phase counts 0, 1, 2 (main-PC RAM, build 25, frames 2975-2978).
    if(mode==0x166 && phase<7)return Question::opening;
    if(mode==0x176 && node==modal && (phase==7 || phase==4))return Question::open;
    if(mode==0x170 && node==modal)return Question::closing;
    return Question::none;
}
// Slot and inventory pages have only text fragments and the hidden Unit
// Menu command window here. A native Help box may have no global focus.
// With `asked`, the page's own question window is reported instead of
// refused; every other window still makes the page obstructed.
inline bool unobstructed(const viewer_shop::Ram& r,Asked* asked=nullptr){
    const auto modal=r.u32(0x021299f0);
    bool modal_accounted_for=!modal;
    const auto manager=r.u32(0x021299ec);
    if(manager%4 || !r.ok(manager,4))return false;
    uint32_t previous=0,node=r.u32(manager);
    for(unsigned seen=0;node;++seen){
        if(seen>=128 || node%4 || !r.ok(node,0x28c) || r.u32(node)!=previous)return false;
        const auto mode=r.u32(node+0x270);
        if(asked && asked->phase==Question::none && r.u32(node+0x274)==node){
            const auto phase=question_phase(r,node,modal);
            const int x=r.u16(node+0x10),y=r.u16(node+0x12),w=r.u16(node+0x14),h=r.u16(node+0x16);
            if(phase!=Question::none && w>=64 && h>=32 && x+w<=256 && y+h<=192){
                *asked={phase,x,y,w,h};
                if(node==modal)modal_accounted_for=true;
                previous=node;node=r.u32(node+4);
                continue;
            }
        }
        // The page's own Help window: no answers (+0x318 0, +0x320/+0x322 0xffff, the Jobs card's
        // rule), never the input owner, at its DS place.
        if(asked && asked->help==Help::none && r.u32(node+0x274)==node && node!=modal && r.ok(node,0x324) &&
           (mode==0x1066 || mode==0x1067) && !r.u8(node+0x318) && r.u16(node+0x320)==0xffff &&
           r.u16(node+0x322)==0xffff && r.u32(node+0x10)==0x00040002 && r.u32(node+0x14)==0x004800fc){
            asked->help=mode==0x1067?Help::closing:r.u32(node+0x288)==2?Help::open:Help::opening;
            previous=node;node=r.u32(node+4);
            continue;
        }
        // Switching units can focus the parent command window while it is
        // still parked wholly off screen. A real Help or confirmation dialog
        // must still own input, even if another node in the chain is parked.
        const bool ordinary=mode==0x600 && node!=modal && r.u16(node+0x10)==256;
        const bool focused=mode==0x610 && node==modal &&
            r.u32(node+0x10)==0x00480100 && r.u32(node+0x288)==0;
        const bool parked=(ordinary || focused) && r.u32(node+0x14)==0x00640064;
        if(mode && !parked)return false;
        if(node==modal && parked)modal_accounted_for=true;
        if(r.u32(node+0x274)==node)return false;
        previous=node;node=r.u32(node+4);
    }
    return modal_accounted_for;
}
} // namespace detail

inline State read(const viewer_shop::Ram& r){
    if(!r.p || r.u32(0x02132434)!=0)return {};
    const auto count=r.u32(0x021310a8);
    // Equipment shares its inventory controls with the standalone Item List
    // and its slot class with Set Abilities. Verify the whole party stack.
    if(count!=9 && count!=13)return {};
    constexpr std::array<uint32_t,13> types{
        0x020dd464,0x020de3a4,0x020def9c,0x02132fc0,0x020ddc10,0x020deb14,0x020deb14,
        0x021367e4,0x020deb14,0x02139d68,0x020deb14,0x0213ae54,0x0213ae54
    };
    std::array<uint32_t,13> w{};
    for(unsigned i=0;i<count;++i){
        w[i]=r.u32(0x02130fc8+4*i);
        if(w[i]%4 || !r.ok(w[i],0x80) || r.u32(w[i])!=types[i])return {};
    }
    // 0x23 is the parent Unit Menu. Allocations survive Back there.
    detail::Asked asked;
    if(r.u32(w[5]+0x7c)!=0x20 || r.u32(w[8]+0x7c)!=0x22 || !detail::unobstructed(r,&asked))return {};
    detail::List slots,items;
    if(!detail::list(r,w[7],slots) || slots.length!=6 || slots.first)return {};
    const bool inventory=count==13;
    if(asked.help!=Help::none){
        // Help only over the slots page (step 2, list active). Open: the list keeps input.
        if(inventory || asked.phase!=Question::none || r.u32(0x021326d4)!=2 || slots.flags!=7)return {};
        // Opening and closing (and any frame the list is not focused) hold the card without input.
        const bool open=asked.help==Help::open && slots.focused;
        State s{Page::slots,open,false,!open,slots.row,slots.row,0,slots.length};
        s.help=asked.help;
        return s;
    }
    if(asked.phase!=Question::none){
        // Only over the settled slots page: list still active (flags 7) but not focused.
        if(inventory || r.u32(0x021326d4)!=2 || slots.flags!=7 || slots.focused)return {};
        State s{Page::question,false,false,false,slots.row,slots.row,0,slots.length};
        s.question=asked.phase;s.box_x=asked.x;s.box_y=asked.y;s.box_w=asked.w;s.box_h=asked.h;
        return s;
    }
    if(inventory && (r.u32(w[10]+0x7c)!=0x49 || !detail::list(r,w[9],items)))return {};
    const auto step=r.u32(0x021326d4);
    const bool idle_inventory=!inventory || (items.flags==3 && !items.focused);
    if(step==2 && idle_inventory && slots.flags==7 && slots.focused)
        return {Page::slots,true,false,false,slots.row,slots.row,0,slots.length};
    // A greyed-out picker on the way to inventory (or sliding away on Back)
    // is still visible, but can't receive a second click.
    if(idle_inventory && !slots.focused && ((step==2 && slots.flags==3) || (step==0 && slots.flags==0x107)))
        return {Page::slots,false,false,true,slots.row,slots.row,0,slots.length};
    // Choosing a slot greys the picker as 0x107 before it settles at 3, and the picker shows the
    // same flag while it slides back in after the inventory (main-PC RAM, build 25, weapon route
    // frames 2441-2443 unfocused, 2855-2857 focused). Neither frame takes input.
    if(idle_inventory && step==2 && slots.flags==0x107)
        return {Page::slots,false,false,true,slots.row,slots.row,0,slots.length};
    // L/R to another unit: the picker keeps flags 7 but loses focus with no window open while the
    // game loads the next unit (weapon route 2921-2924). The Optimize question was handled above;
    // Help's own window already made the page obstructed.
    if(idle_inventory && step==2 && slots.flags==7 && !slots.focused)
        return {Page::slots,false,false,true,slots.row,slots.row,0,slots.length};
    // Back to the Unit Menu (weapon route 3045-3060): cached controls idle on step 0 while the
    // Unit Menu's parked command window holds the focus.
    if(idle_inventory && step==0 && slots.flags==3 && !slots.focused && r.u32(0x021299f0)){
        State s{Page::slots,false,false,true,slots.row,slots.row,0,slots.length};
        s.leaving=true;
        return s;
    }
    if(!inventory || slots.flags!=3 || slots.focused)return {};
    const bool interactive=step==1 && items.flags==7 && items.focused;
    const bool opening=step==1 && (items.flags==0x107 || items.flags==0x11f ||
                                   (items.flags==7 && !items.focused));
    const bool closing=step==0 && items.flags==0x107 && !items.focused;
    if(interactive || opening || closing)
        return {Page::inventory,interactive,opening,closing,slots.row,items.row,items.first,items.length};
    // Both lists idle at step 0 with nobody focused (frames 2826-2850). After Back to the Unit Menu
    // the same cached controls stay, but its parked command window holds the focus (0x021299f0).
    if(step==0 && items.flags==3 && !items.focused && !r.u32(0x021299f0)){
        State s{Page::slots,false,false,true,slots.row,slots.row,0,slots.length};
        s.rebuild=true;
        return s;
    }
    return {};
}
} // namespace viewer_party_equipment
