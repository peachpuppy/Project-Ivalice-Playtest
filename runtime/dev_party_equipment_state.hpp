#pragma once
#include "dev_window_shop.hpp"
#include "dev_prompt_motion.hpp"
#include "dev_selected_unit_state.hpp"
#include "dev_unit_pages.hpp"
#include <array>

namespace viewer_party_equipment {

// info: R on the inventory. The lower screen has the chosen item's abilities with a cursor, the upper one the unit's page
// with everything it wears and has set, or after L the jobs (dev_equipment_info.hpp).
enum class Page { none,slots,inventory,question,info };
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
    int prompt=0; // size of that question or Help window, 4096 = full (dev_prompt_motion.hpp)
    // Equipment has the screen, but something on it is not known here: both DS screens show it, whole.
    bool refused=false;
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
struct Asked {Question phase=Question::none;int x=0,y=0,w=0,h=0;Help help=Help::none;int size=0;bool has_parents_help=false;};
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
                *asked={phase,x,y,w,h,asked->help,viewer_prompt::scale(r,node)};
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
            asked->size=viewer_prompt::scale(r,node);
            asked->help=mode==0x1067?Help::closing:r.u32(node+0x288)==2?Help::open:Help::opening;
            previous=node;node=r.u32(node+4);
            continue;
        }
        // The page was opened with the Unit Menu's Help on: that window closes over the new page before this page's own
        // Help opens. It is 56 rows high, 16 less than this page's.
        const bool is_parents_help = asked && r.u32(node + 0x274) == node && node != modal && r.ok(node, 0x324) &&
            (mode == 0x1066 || mode == 0x1067) && r.u32(node + 0x320) == 0xffffffff &&
            r.u32(node + 0x10) == 0x00040002 && r.u32(node + 0x14) == 0x003800fc;
        if (is_parents_help) {
            asked->has_parents_help = true;
            previous = node;
            node = r.u32(node + 4);
            continue;
        }
        // Switching units can focus the parent command window while it is
        // still parked wholly off screen. A real Help or confirmation dialog
        // must still own input, even if another node in the chain is parked.
        const bool ordinary=mode==0x600 && node!=modal && r.u16(node+0x10)==256;
        const bool focused=mode==0x610 && node==modal &&
            r.u32(node+0x10)==0x00480100 && r.u32(node+0x288)==0;
        // 100 rows high; as wide as its longest name (100 in English, 98 in Spanish).
        const auto wide=r.u16(node+0x14);
        const bool parked=(ordinary || focused) && r.u16(node+0x16)==100 && wide>=60 && wide<=180;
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
    // Equipment shares its inventory with the standalone Item List and its button lines with Set Abilities; both may
    // have left their parts behind, as any other page of the menu (dev_unit_pages.hpp).
    namespace pages=viewer_unit_pages;
    const auto parts=pages::read(r);
    // Button line 0x23 is the parent Unit Menu's. Allocations survive Back there.
    if(!parts.ok || !parts.open(pages::gear_slots) || parts.line[pages::page_line]!=0x20 || parts.line[pages::side_line]!=0x22)return {};
    for(auto other:{pages::ability_slots,pages::sort_list,pages::job_list,pages::ability_info,pages::ability_choices,pages::choice_info})
        if(parts.up(other))return {}; // that page has the screen
    // The Item List leaves this page's button lines as they are once Item Info was opened from it.
    if(pages::items(r,parts).open)return {};
    // The step is 0 for some pictures while L or R change the upper screen under it (4400).
    if(parts.up(pages::item_info)){
        State s;s.page=Page::info;
        detail::List slots;
        if(detail::list(r,parts.part[pages::gear_slots],slots))s.slot=slots.row;
        return s;
    }
    const auto step=r.u32(0x021326d4);
    State refused; // the slots page is step 2, the inventory step 1; Change Jobs (3) has its own reader
    refused.refused=parts.up(pages::gear_slots) || step==1 || step==2;
    detail::Asked asked;
    if(parts.strange || !detail::unobstructed(r,&asked))return refused;
    detail::List slots,items;
    if(!detail::list(r,parts.part[pages::gear_slots],slots) || slots.length!=6 || slots.first)return refused;
    const bool inventory=parts.open(pages::item_list);
    // Left behind it need not hold a list any more; in use it must.
    if(inventory && !detail::list(r,parts.part[pages::item_list],items) && (step==1 || parts.up(pages::item_list)))return refused;
    if(parts.up(pages::item_list) && parts.line[pages::info_line]!=0x49)return refused;
    const bool idle_inventory=!inventory || (!parts.up(pages::item_list) && !items.focused);
    // Between the two pages, both ways, neither is up: the inventory has gone and the item's abilities are on their way.
    if(step==1 && inventory && idle_inventory && slots.flags==3 && !slots.focused && asked.phase==Question::none && asked.help==Help::none)
        return {Page::inventory,false,false,true,slots.row,items.row,items.first,items.length};
    if (asked.has_parents_help) {
        if (step != 2 || !idle_inventory || asked.help != Help::none || asked.phase != Question::none) {
            return refused;
        }
        return {Page::slots, false, false, true, slots.row, slots.row, 0, slots.length};
    }
    if(asked.help!=Help::none){
        // Help only over the slots page (step 2, list active). Open: the list keeps input.
        if(!idle_inventory || asked.phase!=Question::none || step!=2 || slots.flags!=7)return refused;
        // Opening and closing (and any frame the list is not focused) hold the card without input.
        const bool open=asked.help==Help::open && slots.focused;
        State s{Page::slots,open,false,!open,slots.row,slots.row,0,slots.length};
        s.help=asked.help;s.prompt=asked.size;
        return s;
    }
    if(asked.phase!=Question::none){
        // Only over the settled slots page: list still active (flags 7) but not focused.
        if(!idle_inventory || step!=2 || slots.flags!=7 || slots.focused)return refused;
        State s{Page::question,false,false,false,slots.row,slots.row,0,slots.length};
        s.question=asked.phase;s.box_x=asked.x;s.box_y=asked.y;s.box_w=asked.w;s.box_h=asked.h;s.prompt=asked.size;
        return s;
    }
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
    if(!inventory || slots.flags!=3 || slots.focused)return refused;
    const bool interactive=step==1 && items.flags==7 && items.focused;
    const bool opening=step==1 && (items.flags==0x107 || items.flags==0x11f ||
                                   (items.flags==7 && !items.focused));
    const bool closing=step==0 && items.flags==0x107 && !items.focused;
    if(interactive || opening || closing)
        return {Page::inventory,interactive,opening,closing,slots.row,items.row,items.first,items.length};
    // Both lists idle at step 0 with nobody focused (frames 2826-2850). After Back to the Unit Menu
    // the same cached controls stay, but its parked command window holds the focus (0x021299f0).
    // All this is the same while Set Abilities changes its page or closes, if a list of items was open before. The Unit
    // Menu tells them apart: it waits beyond the edge with the chosen command marked, and Change Equipment is the first.
    // Without such a menu (row -1) nothing speaks for another page.
    const bool is_other_command = viewer_selected_unit::read(r).row > 0;
    if(!is_other_command && step==0 && items.flags==3 && !items.focused && !r.u32(0x021299f0)){
        State s{Page::slots,false,false,true,slots.row,slots.row,0,slots.length};
        s.rebuild=true;
        return s;
    }
    return refused;
}
// Change Equipment has the screen. Not on its way back to the Unit Menu, whose own card takes over there.
inline bool has_screen(const viewer_shop::Ram& r){
    const auto s=read(r);
    return s.page!=Page::none && !s.leaving;
}
} // namespace viewer_party_equipment
