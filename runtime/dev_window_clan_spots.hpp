#pragma once
#include "dev_window_clan_page.hpp"
#include "dev_window_page_memory.hpp"
#include "dev_system_menu.hpp"
#include "dev_system_transition.hpp"
#include <utility>

// On which page the player is, as far as the clan page cares (dev_window_clan_page.hpp, Spot). Everything here comes from
// game memory; that the DS upper screen really shows the clan sheet is asked of the picture itself, by the page's State.
namespace viewer_clan_spots {
using viewer_clan_page::Spot;
// Main Menu and System Menu: the same window, one after the other. It is there from the moment the game makes it until it
// closes for good: with B on the Main Menu, or for a page of its own (Unit Info, Clan Info, Save, Load, Config). From the
// one menu to the other and back the button stays.
inline bool other_follows(const viewer_system_menu::Commands& c){ // it closes for the other menu
    return c.closing && ((c.main && !c.back && c.row==2) || (c.system && c.back));
}
inline bool menu_stays(const viewer_system_menu::Commands& c){return (c.main || c.system) && (!c.closing || other_follows(c));}
inline bool map_up(const viewer_page_memory::Widgets& w){
    return w.has(viewer_page_memory::map_widget_first) && w.has(viewer_page_memory::map_widget_last);
}
// The Pub: its room (handler 0x020F8434) stands in the widget list as long as the player is inside. Its step (+0x7C) is 6
// while the menu waits, 7 while menu and speech leave, 8 to 10 with a list open and 11 to 13 with a notice; +0xD0 and +0xD4
// point at the two (measured in 150 recorded pictures: menu, Quest Roster, a quest, Clan Trials, a trial, Rumors).
// From a list to a notice and back there is no gap, so the clan page's key is there all the time.
constexpr uint32_t room_scene=0x00090002u,pub_room=0x020f8434u; // the scene of Shop, Pub and the other houses
inline Spot pub(const viewer_page_memory::Mem& m,const viewer_page_memory::Widgets& w){
    for(unsigned i=0;i<w.n;++i){
        if(w.cls[i]!=pub_room)continue;
        const uint32_t room=w.obj[i],step=m.u32(room+0x7c);
        if(step==6)return Spot::menu;
        return step>=8 && step<=13 && (m.u32(room+0xd0) || m.u32(room+0xd4))?Spot::key:Spot::none;
    }
    return Spot::none;
}
// The Shop has no widget of its own: its menu is a command window of three rows at the left edge (rows 118 to 186), from
// the picture where the game makes it until it slides out again (step 3 at +0x1A0) for Buy, Sell, the Fitting Room or
// the way out. A talk before the menu gets no button.
constexpr uint32_t base_widget=0x020def9cu;
inline Spot shop(const viewer_page_memory::Mem& m,const viewer_page_memory::Widgets& w){
    for(unsigned i=0;i<w.n;++i)if(w.cls[i] && w.cls[i]!=base_widget)return Spot::none; // one of its pages, or another house
    const uint32_t manager=m.u32(0x021299ecu);
    uint32_t node=manager%4?0:m.u32(manager);
    for(int count=0;count<64 && node && node%4==0 && m.ok(node,0x834);++count,node=m.u32(node+4)){
        const bool menu=(m.u32(node+0x68c)&0xffffu)==0x0303u && m.u32(node+0x10)>>16==118 && m.u32(node+0x14)>>16==68;
        if(m.u32(node+0x270) && menu)return m.u32(node+0x1a0)==3?Spot::none:Spot::menu;
    }
    return Spot::none;
}
// `card`: which of our own system cards is up. Config has the key; under any other full card a menu can already be there in
// memory while the player still sees the card.
using SystemCard=viewer_system_transition::Page;
// `follows`: the last picture's other_follows. Between the two menus the game has no window at all for exactly one picture.
inline Spot read(const uint8_t* ram,SystemCard card,bool& follows){
    const bool awaited=std::exchange(follows,false);
    using namespace viewer_page_memory;
    const Mem m{ram};Widgets w;
    if(!read_widgets(m,w))return Spot::none;
    if(m.u32(scene_addr)==room_scene)return w.has(pub_room)?pub(m,w):shop(m,w);
    if(card==SystemCard::config)return map_up(w)?Spot::key:Spot::none;
    if(card!=SystemCard::none && card!=SystemCard::menu && card!=SystemCard::overlay)return Spot::none;
    if(map_up(w)){
        const auto c=viewer_system_menu::commands({ram});
        follows=other_follows(c);
        if(menu_stays(c) || (awaited && !c.main && !c.system))return w.has(area_map_widget)?Spot::menu:Spot::world_menu;
    }
    return Spot::none;
}
} // namespace viewer_clan_spots
