#pragma once
// v0.4.3 memory pages (owner, Dec 9: "since we're adjusting menu, it will be a recurring problem also would affect if
// i wanted to change the ui further in the future. we must find a fix").
//
// The single-screen window lays itself out by "page" (viewer_hud::Page: battle, info, clan, bazaar, auction, other).
// Until now the page came from colours on the DS upper screen (viewer_hud::classify, clan_menu, bazaar_page,
// auction_page, viewer_auction::page_dim). Fades and camera cuts fool colour checks: at the Klesta camera cut
// (New Game, frame 23,623) the upper screen fades in from black through 0x100c08, which the Auction House's
// "dimmed page" check accepts, so the 16:9 battlefield dropped to the narrow view with the auction column sliding in
// for the 12-frame hold. Every new or changed screen layout could hit the same kind of problem.
//
// Now the page is read from game memory: what the game itself has open. Two things the game keeps, both already
// used by other memory signals in this viewer (Shop, Item List, auction bidding and preview, Pub cards):
//  - its list of open interface widgets (count at 0x021310A8, up to 28 pointers from 0x02130FC8); each widget's
//    first word names its kind (its class), e.g. the Clan Menu, the Auction Menu, the Unit Info roster;
//  - the scene word at 0x0212EE24 (viewer_hud::battle_phase_addr): top byte 0x01 inside the battle module, 0x00
//    outside; outside battles 0x00090006 = Clan Territory.
// Measured with developer save states (RAM + both DS screens of the same frame) on 17+ routes on the Legion
// (native Linux build of bd379a9, identity 6/6), Legion report v043-memory-pages.
// When the widget list cannot be read (no game memory: a viewer without guest RAM), `known` is false and the viewer
// keeps the colour checks. Pure logic, read only: tests/dev_window_page_memory_test.cpp.
#include <array>
#include <cstdint>
#include "dev_window_hud.hpp"

namespace viewer_page_memory {

using viewer_hud::Page;
constexpr uint32_t ram_base=0x02000000u,ram_size=0x400000u;
constexpr uint32_t scene_addr=viewer_hud::battle_phase_addr; // 0x0212EE24
constexpr uint32_t widget_list_addr=0x02130fc8u,widget_count_addr=0x021310a8u;
constexpr unsigned widget_max=28;

// Widget classes (first word of a widget object).
constexpr uint32_t clan_menu=0x0210624cu;      // Clan Menu: alive under every Clan Menu sub-page (Quest List, Loot, ...)
constexpr uint32_t auction_menu=0x0213430cu;   // the Auction House's Auction Menu
constexpr uint32_t auction_records=0x02137160u;// its Records page
constexpr uint32_t unit_menu=0x02132fc0u;      // party Unit Info (roster / Unit Menu), with the roster below
constexpr uint32_t unit_roster=0x020ddc10u;
constexpr uint32_t shop_list=0x02107e68u;      // a merchant's Buy / Sell list (item details on the upper screen)
// The loot list (category picker and loot rows): the Bazaar's first list, and the Clan Menu's Loot page (the Clan
// Menu rule comes first). The shop's Sell Loot uses other widgets (0x02135ca8 ...).
constexpr uint32_t loot_picker=0x021348f0u,loot_list=0x0210c2d0u,loot_owner=0x0210beacu;
constexpr uint32_t menu_list=0x02133794u;      // a generic menu list; +0xC0 = the widget kind that owns it
constexpr uint32_t menu_list_owner=0xc0u;      // Bazaar's grade list: owned by the loot list's kind (loot_owner)
constexpr uint32_t list_box=0x02133c58u;       // the box a menu list is drawn in (alone while the grade list builds)
// The area map page with its CHAMP column: Clan Menu > Clan Territory and the Auction House's Areas page both open
// it (scene 0x00090006, map widgets 0x02133038 ...); whose page it is follows the menu that opened it.
constexpr uint32_t map_scene=0x00090006u;
constexpr uint32_t battle_root[3]={0x020dd464u,0x020de3a4u,0x020def9cu}; // first three widgets of every battle
constexpr uint32_t unit_shown_addr=0x02132648u; // viewer_fitting_room::unit_ptr_addr: the unit on the Unit Info page

// Present together while choosing a privilege, including the Yes/Back question.
constexpr uint32_t privilege_owner=0x020dadd0u,privilege_picker=0x020dbac8u;
constexpr uint32_t privilege_header=0x020e2588u;
struct Reading {bool known=false;Page page=Page::other;uint32_t scene=0;unsigned widgets=0;bool privilege_menu=false;};

struct Mem {
    const uint8_t* p=nullptr;
    bool ok(uint32_t a,uint32_t n) const{return p && a>=ram_base && a-ram_base<=ram_size && n<=ram_size-(a-ram_base);}
    uint32_t u32(uint32_t a) const{
        if(!ok(a,4))return 0;
        const uint8_t* b=p+(a-ram_base);
        return static_cast<uint32_t>(b[0])|static_cast<uint32_t>(b[1])<<8|static_cast<uint32_t>(b[2])<<16|static_cast<uint32_t>(b[3])<<24;
    }
};
// The open widgets (object address and class); false when the list is not readable (then nothing is decided from
// memory). Empty slots (0) are kept: the game clears a slot while a widget closes.
struct Widgets {
    std::array<uint32_t,widget_max> obj{},cls{};unsigned n=0;
    bool has(uint32_t c) const{for(unsigned i=0;i<n;++i)if(cls[i]==c)return true;return false;}
};
inline bool read_widgets(const Mem& m,Widgets& w){
    if(!m.p)return false;
    const uint32_t count=m.u32(widget_count_addr);
    if(count>widget_max)return false;
    w.n=count;
    for(unsigned i=0;i<count;++i){
        const uint32_t obj=m.u32(widget_list_addr+4u*i);
        w.obj[i]=obj;w.cls[i]=0;
        if(!obj)continue;
        if((obj&3u) || !m.ok(obj,4))return false;
        w.cls[i]=m.u32(obj);
    }
    return true;
}
inline bool has_root(const Widgets& w){
    return w.n>=3 && w.cls[0]==battle_root[0] && w.cls[1]==battle_root[1] && w.cls[2]==battle_root[2];
}
// The picker exists for two frames on either side of the visible prompt. Follow the
// owner's header (there are several box widgets of this class on the confirmation page).
inline bool privilege_prompt_drawn(const Mem& m,const Widgets& w){
    if(!w.has(privilege_picker))return false;
    for(unsigned i=0;i<w.n;++i){
        if(w.cls[i]!=privilege_owner)continue;
        const uint32_t owner=w.obj[i];
        if(!m.ok(owner,0xa8))continue;
        const uint32_t header=m.u32(owner+0x88);
        if(!m.ok(header,0xa4) || m.u32(header)!=privilege_header || m.u32(header+0x7c)!=owner)continue;
        const uint32_t stage=m.u32(header+0xa0)>>24;
        // Stage 1 allocates the box on tick 1, then draws the growing prompt from tick 2.
        // Stages 2 and 3 draw the settled/closing prompt. Stage 0x80 has removed it.
        const uint32_t owner_step=(m.u32(owner+0xa0)>>16)&0xff;
        return (stage==1 && (owner_step!=2 || m.u32(owner+0xa4)>=2)) || stage==2 || stage==3;
    }
    return false;
}
inline bool bazaar_lists(const Mem& m,const Widgets& w){
    if(w.has(loot_picker) || w.has(loot_list) || w.has(loot_owner))return true;
    for(unsigned i=0;i<w.n;++i)
        if(w.cls[i]==menu_list && m.ok(w.obj[i]+menu_list_owner,4) && m.u32(w.obj[i]+menu_list_owner)==loot_owner)return true;
    return false;
}

// One reader per window: it remembers which menu (Clan Menu or Auction Menu) opened the shared area map page, and
// whether the current battle has begun.
struct Reader {
    Page map_owner=Page::other;
    bool battle_begun=false;
    bool bazaar=false;  // inside the Bazaar: its grade list builds for ~200 frames with only its box up
    Reading read(const uint8_t* ram){
        Reading r;const Mem m{ram};Widgets w;
        if(!read_widgets(m,w))return r;
        r.known=true;r.scene=m.u32(scene_addr);r.widgets=w.n;
        const bool was_bazaar=bazaar;bazaar=false;
        if((r.scene>>24)==0x01u){
            // Inside the battle module. The battle's page is up with the battle's own interface (the three widgets
            // every battle opens first) during deployment (state 0x02), the privilege menu (0x06), the COMMENCE banner
            // (0x08), the turns (0x00 with a turn number in the low half) and dialogue once the battle has begun
            // (0x00 after one of those). Not while the battle loads (0x04), during the objective and law introduction
            // of a story battle (0x05), the story intro played on the battlefield (0x09: the Klesta camera cut) or the
            // dialogue before a story battle begins (0x00 before any of those: Klesta 23,900). A unit's page opened from
            // the battle (the unit on the Unit Info page: the pointer the battle Unit Info panel follows) puts the
            // blue page on top: info.
            map_owner=Page::other;
            const uint32_t state=(r.scene>>16)&0xffu;
            r.privilege_menu=viewer_hud::battle_phase(r.scene).privilege && privilege_prompt_drawn(m,w);
            const bool turns=state==0x00u && (r.scene&0xffffu)!=0;
            if(state==0x02u || state==0x06u || state==0x08u || turns)battle_begun=true;
            if(has_root(w) && (battle_begun && (state==0x00u || state==0x02u || state==0x06u || state==0x08u)))
                r.page=m.u32(unit_shown_addr)?Page::info:Page::battle;
            return r;
        }
        battle_begun=false;
        if(w.has(clan_menu)){r.page=map_owner=Page::clan;return r;}
        if(w.has(auction_menu) || w.has(auction_records)){r.page=map_owner=Page::auction;return r;}
        if(r.scene==map_scene){r.page=map_owner;return r;}   // Clan Territory or the auction's Areas page
        // (The fades between a menu and the map page empty the widget list: the owner is kept until another page.)
        // Party Unit Info: the roster with its Unit Menu, or with the unit scene the menu opens (the same three
        // widgets a battle starts with; the Unit Menu's slot is empty for a few frames while Change Jobs hands back).
        if(w.has(unit_roster) && (w.has(unit_menu) || has_root(w)))r.page=Page::info;
        else if(w.has(shop_list))r.page=Page::info;
        else if(bazaar_lists(m,w))r.page=Page::bazaar;
        else if(was_bazaar && w.has(list_box) && !w.has(menu_list))r.page=Page::bazaar;
        if(r.page!=Page::other)map_owner=Page::other;
        bazaar=r.page==Page::bazaar;
        return r;
    }
};

} // namespace viewer_page_memory
