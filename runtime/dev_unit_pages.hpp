#pragma once
// The pages of the Unit Menu, by the part they own and never by its place in the game's list of open widgets.
//
// All pages of the menu share that list (dev_page_parts.hpp). The menu's own five come first.
// Behind them stands what each page has opened, in the order of the visits, and it stays there, idle, after Back: the
// sorting list before the equipment slots if the player sorted first, the abilities of an item at the end once they
// were looked at. Reading "the eighth widget" therefore worked on a first visit only (Change Equipment after Sort
// Units, Dec 22). The game itself knows its pages by the menu's record (+0x7C of the menu's widget), which has a fixed
// place for each of them, and its button lines by a row of six in the third widget. That is what is read here.
// Checked with the memory of fourteen recordings (roster, Item List, Change Equipment, Set Abilities, Change Jobs, Sort
// Units in several orders): every widget in the list stood in its place in the record. The Fitting Room's own do not.
#include "dev_page_parts.hpp"
#include <array>

namespace viewer_unit_pages {
using Ram=viewer_shop::Ram;
constexpr std::array<uint32_t,5> menu{0x020dd464u,0x020de3a4u,0x020def9cu,0x02132fc0u,0x020ddc10u};
constexpr uint32_t button_line=0x020deb14u;
enum Part {gear_slots,ability_slots,sort_list,job_list,item_info,item_list,item_heading,item_text,
           ability_info,ability_choices,choice_info,part_count};
struct Place {uint32_t at,type;};
constexpr std::array<Place,part_count> places{{
    {0x88,0x021367e4u},{0x8c,0x021367e4u},{0x98,0x02133aa8u},{0x9c,0x0213c79cu},{0xa0,0x021385e8u},{0xa4,0x02139d68u},
    {0xa8,0x0213ae54u},{0xac,0x0213ae54u},{0xb4,0x021385e8u},{0xb8,0x0213b864u},{0xbc,0x021385e8u}}};
enum Line {page_line,side_line,right_line,info_line,line_count=6}; // the button lines used by these pages
constexpr uint32_t first_line=0x8c;

struct Parts {
    bool ok=false;      // the Unit Menu's scene, and its list can be read
    bool strange=false; // a widget that belongs to none of its pages is open too
    std::array<uint32_t,part_count> part{},state{}; // object and its flags (+0x78); 0: not in the game's list
    std::array<uint32_t,line_count> line{};         // number of the button line's text (+0x7C); 0: not in the list
    std::array<uint32_t,line_count> line_state{};   // its flags, as for the parts
    bool open(Part p)const{return part[p]!=0;}
    // On the screen or on its way: 7 at rest, 0x107 / 0x11f moving. Left behind: 3.
    bool up(Part p)const{return part[p] && (state[p]&4)!=0;}
    bool rests(Part p)const{return up(p) && !(state[p]&0x100);}
};
inline Parts read(const Ram& r){
    Parts found;
    if(!r.p)return found;
    const auto open=viewer_parts::open_parts(r);
    if(!open.readable)return found;
    std::array<uint32_t,menu.size()> root{};
    for(uint32_t i=0;i<menu.size();++i){
        root[i]=r.u32(viewer_parts::list+4*i);
        if(root[i]%4 || !r.ok(root[i],0xa4) || r.u32(root[i])!=menu[i])return found;
    }
    const auto record=r.u32(root[3]+0x7c);
    if(record%4 || !r.ok(record,0xc8) || r.u32(record+0xc4)!=root[3])return found;
    for(const auto& [object,type]:open){
        if(std::find(root.begin(),root.end(),object)!=root.end())continue;
        if(!r.ok(object,0x80))return {};
        bool known=false;
        for(int p=0;p<part_count && !known;++p)if(r.u32(record+places[p].at)==object && type==places[p].type){
            found.part[p]=object;found.state[p]=r.u32(object+0x78);known=true;
        }
        for(uint32_t l=0;l<line_count && !known;++l)if(type==button_line && r.u32(root[2]+first_line+4*l)==object){
            found.line[l]=r.u32(object+0x7c);found.line_state[l]=r.u32(object+0x78);known=true;
        }
        found.strange|=!known;
    }
    found.ok=true;
    return found;
}

// The game's word for the phase of a battle has 1 in its top byte as long as one is going on (viewer_hud::battle_phase).
inline bool is_in_battle(const Ram& r) {
    constexpr uint32_t battle_word = 0x0212ee24u;
    return r.u32(battle_word) >> 24 == 1;
}

// A battle opens the Item List too (X), but not the Unit Menu, so there is no record that says which part is whose.
// There the kinds of the parts are enough, with the text of the upper screen's button line: items() asks as well for
// whom the game opened the item. Read from 26 memory pictures of one visit: in, Item Info and back, the jobs, B
// (Dec 29). The list stays open for the whole visit, also under Item Info, and is gone 15 pictures after B.
inline Parts read_item_list_in_battle(const Ram& r) {
    constexpr uint32_t info_line_text = 0x49;
    constexpr uint32_t is_moving = 0x100;
    Parts found;
    const auto open = viewer_parts::open_parts(r);
    if (!open.readable || !is_in_battle(r)) {
        return found;
    }
    for (const auto& [object, kind] : open) {
        if (!r.ok(object, 0x80)) {
            return {};
        }
        const uint32_t state = r.u32(object + 0x78);
        const auto keep = [&, object = object](Part part) {
            found.part[part] = object;
            found.state[part] = state;
        };
        if (kind == places[item_list].type) {
            keep(item_list);
        } else if (kind == places[item_info].type) {
            keep(item_info);
        } else if (kind == places[item_heading].type) { // the heading and the description are of one kind
            keep(found.open(item_heading) ? item_text : item_heading);
        } else if (kind == button_line && r.u32(object + 0x7c) == info_line_text) {
            // items() takes a moving line for one that goes. The game says earlier than in the menu that the item is
            // the Item List's, so here the way in must be told from the way out.
            const bool is_going = viewer_parts::part(r, object).leaving;
            found.line[info_line] = info_line_text;
            found.line_state[info_line] = is_going ? state : state & ~is_moving;
        }
    }
    found.ok = found.open(item_list);
    return found;
}

inline Parts read_item_list(const Ram& r) {
    const Parts menu = read(r);
    return menu.ok ? menu : read_item_list_in_battle(r);
}

// Whose is the list of items? The Item List and the inventory of Change Equipment are the same parts, and either can have
// left them behind for the other. The game says for whom it opened the item: 2 for the Item List, 1 for everybody else.
// It says so a few pictures after the list has begun to come in (4899-4912) and takes it back one picture before the list
// has gone (5269); there the Unit Menu above it still has its button line, or the input.
// `list` and `info`: that part is on the screen or on its way. On R the list goes out first and Item Info comes in a few
// pictures later, and the other way round on the way back (4521-4616): in between neither is up, and the page is still
// the Item List's. Read from every picture of both pages, one opened after the other in both orders (Dec 22).
// `leaving`: B. The list goes down on R as well, but then the upper screen stays, and its button line with it. On B that
// line goes in the same picture as the list. On the way in it moves too, but there the game has not yet said that the item
// was opened for the Item List.
constexpr uint32_t item_use=0x0213263cu,equipment_step=0x021326d4u,input_window=0x021299f0u;
// `changing`: R was pressed. The list has begun to go and Item Info is not in its place yet, or the other way round.
struct ItemList {bool open=false,list=false,info=false,leaving=false,changing=false;};
inline ItemList items(const Ram& r,const Parts& parts){
    ItemList own;
    if(!parts.ok || !parts.open(item_list))return own;
    // The step says nothing by itself: Change Equipment is at 1 or 2, but at 0 for some pictures after its jobs with the
    // list up (4626), and the Item List goes from 0 to 1 after Item Info, the jobs and back (9315).
    const bool is_unit_menu=r.u32(equipment_step)==0 && (parts.line[page_line]==0x23 || r.u32(input_window)!=0);
    const bool is_for_item_list=r.u32(item_use)==2;
    own.open=is_for_item_list || (is_unit_menu && parts.up(item_list));
    own.list=own.open && parts.up(item_list);own.info=own.open && parts.up(item_info);
    const uint32_t line_state=parts.line_state[info_line];
    const bool line_goes=(line_state&4)==0 || (is_for_item_list && (line_state&0x100)!=0);
    own.leaving=own.open && parts.line[info_line]!=0 && line_goes;
    own.changing=own.open && !own.leaving && !parts.rests(item_list) && !parts.rests(item_info);
    return own;
}
inline ItemList items(const Ram& r){return items(r,read_item_list(r));}
} // namespace viewer_unit_pages
