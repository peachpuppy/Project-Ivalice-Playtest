// v0.4.3 memory pages: the window's page from game memory (dev_window_page_memory.hpp).
// Authored memory images only (addresses and widget kinds as measured; no game data, no captures).
#include "dev_window_page_memory.hpp"
#include "dev_bazaar_cards.hpp"
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <utility>
#include <vector>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"page memory check failed at %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace viewer_page_memory;

namespace {
struct Image {
    std::vector<uint8_t> ram=std::vector<uint8_t>(ram_size,0);
    uint32_t next=0x02200000u; // where authored widget objects go
    void put(uint32_t a,uint32_t v){for(int k=0;k<4;++k)ram[a-ram_base+k]=static_cast<uint8_t>(v>>(8*k));}
    // The widget list: one object per kind (0 = an empty slot), each object's first word = its kind.
    std::vector<uint32_t> widgets(std::initializer_list<uint32_t> kinds){
        std::vector<uint32_t> objs;unsigned i=0;
        for(const uint32_t k:kinds){
            uint32_t obj=0;
            if(k){obj=next;next+=0x200;put(obj,k);}
            put(widget_list_addr+4*i,obj);objs.push_back(obj);++i;
        }
        put(widget_count_addr,i);
        return objs;
    }
    void scene(uint32_t v){put(scene_addr,v);}
    const uint8_t* p() const{return ram.data();}
};
constexpr uint32_t R0=battle_root[0],R1=battle_root[1],R2=battle_root[2];
constexpr uint32_t list_item=0x020deb14u,box=0x020e40bcu;
}

int main(){
    {   // Shop and Clan Loot share the Bazaar's list classes. The two Bazaar footer IDs guard both.
        using B=viewer_bazaar::Page;
        Image a;a.scene(0x90002);
        auto objects=a.widgets({R2,box,list_item,loot_picker,list_item,loot_list,loot_owner,0x0210ba24});
        a.put(objects[2]+0x7c,0x4a);a.put(objects[4]+0x7c,0x4b);
        const uint32_t manager=0x02310000,node=manager+0x400;
        a.put(0x021299ec,manager);
        const uint32_t list=0x02320000;
        a.put(objects[7]+8,list);a.put(list,0x020b31e8);a.put(objects[7]+0x78,7);a.put(list+0x78,0x1f);
        CHECK(viewer_bazaar::read(a.p()).page==B::materials);
        a.put(objects[4]+0x7c,0x49);CHECK(viewer_bazaar::read(a.p()).page==B::none);
        a.put(objects[4]+0x7c,0x4b);
        std::vector<uint32_t> lower(256*192),upper(256*192);
        viewer_bazaar::State menu;
        menu.update(upper.data(),lower.data(),a.p(),nullptr);
        CHECK(menu.visible && menu.hits.pieces.empty()); // Unpainted entrance.
        for(int y=25;y<35;++y)lower[y*256+6]=0x4d1c1c;
        lower[39*256+37]=0x6d6965;lower[39*256+188]=0xffffe7;lower[39*256+209]=0xffef00;
        for(int line=0;line<3;++line)for(int dy=0;dy<12;++dy)lower[(133+15*line+dy)*256+100]=0xdfd7cf;
        menu.update(upper.data(),lower.data(),a.p(),nullptr);
        CHECK(menu.visible && !menu.hits.pieces.empty());
        auto pixel=[&](int x,int y){return menu.canvas[y*384+x];};
        CHECK(pixel(39,71)==0x78664e && pixel(158,71)==0x573023 && pixel(185,71)==0xffef00);
        CHECK(pixel(107,175)==0x573023 && pixel(107,212)==0x573023); // First and last ink of a three-line description.
        a.put(objects[6]+0x78,0x107);menu.update(upper.data(),lower.data(),a.p(),nullptr);
        CHECK(menu.visible && menu.hits.pieces.empty());a.put(objects[6]+0x78,7);
        a.put(manager,node);a.put(node+0x274,node);a.put(node+0x270,0x16);a.put(node+0x288,7);
        a.put(node+0x10,0x00440031);a.put(node+0x14,0x0038009d);
        a.put(node+0x318,2);a.put(node+0x320,0x001c001b);a.put(node+0x31c,0x10001);
        CHECK(viewer_bazaar::read(a.p()).page==B::transition);
        a.put(0x021299f0,node);CHECK(viewer_bazaar::read(a.p()).cursor==1);
        menu.update(upper.data(),lower.data(),a.p(),nullptr);
        auto touch=[&](int x,int y){return viewer_clan::touch(menu.hits,384,216,x,y);};
        CHECK(touch(28,130).y==192+89 && touch(28,148).y==192+105);
        CHECK(touch(35,75).y==-1 && touch(349,194).y==-1); // Nothing behind the question handles taps.
        const auto cancel=menu.canvas;a.put(node+0x31c,0);menu.update(upper.data(),lower.data(),a.p(),nullptr);
        CHECK(viewer_bazaar::read(a.p()).cursor==0 && menu.canvas!=cancel);
        a.put(node+0x288,4);const auto last=menu.canvas;menu.update(upper.data(),lower.data(),a.p(),nullptr);
        CHECK(menu.canvas==last && menu.hits.pieces.empty());
        a.put(node+0x14,0);menu.update(upper.data(),lower.data(),a.p(),nullptr);
        CHECK(!menu.visible && menu.hits.pieces.empty()); // A different native question is never covered.
        a.put(manager,0);a.put(objects[3],list_box);a.put(objects[5],0);a.put(objects[6],0);
        CHECK(viewer_bazaar::read(a.p()).page==B::recipes);
        a.put(objects[1],clan_menu);CHECK(viewer_bazaar::read(a.p()).page==B::none);
    }
    {   // No game memory, or a list that cannot be a widget list: nothing is decided (the viewer keeps its colours).
        Reader r;CHECK(!r.read(nullptr).known);
        Image a;a.put(widget_count_addr,widget_max+1);CHECK(!r.read(a.p()).known);
        Image b;b.put(widget_count_addr,1);b.put(widget_list_addr,0x02200002u);CHECK(!r.read(b.p()).known); // misaligned
        Image c;c.put(widget_count_addr,1);c.put(widget_list_addr,0x03000000u);CHECK(!r.read(c.p()).known);  // outside RAM
        Image d;d.widgets({});CHECK(r.read(d.p()).known && r.read(d.p()).page==Page::other);                  // empty: other
    }
    {   // The Klesta camera cut (New Game, frame 23,623): story intro on the battlefield, scene 0x01090000, no widgets
        // (and the battle root a few frames later, still in the intro): never a page, whatever the colours look like.
        Reader r;Image a;a.scene(0x01090000u);a.widgets({});
        CHECK(r.read(a.p()).known && r.read(a.p()).page==Page::other);
        a.widgets({R0,R1,R2});CHECK(r.read(a.p()).page==Page::other);
        for(const uint32_t s:{0x01040000u,0x01050000u}){a.scene(s);CHECK(r.read(a.p()).page==Page::other);} // loading, pre-battle
        // Klesta, in the game's order: intro 0x09, loading 0x04, a dialogue 0x00 before the battle has begun (the law
        // panel is still being built on top), the objective and law introduction 0x05, then COMMENCE 0x08: the battle's
        // page from COMMENCE on, and its dialogues and turns after that.
        Reader k;Image b;b.widgets({R0,R1,R2,box});
        const std::pair<uint32_t,Page> klesta[]={{0x01090000u,Page::other},{0x01040000u,Page::other},{0x01000000u,Page::other},
            {0x01050000u,Page::other},{0x01080000u,Page::battle},{0x01000000u,Page::battle},{0x01000002u,Page::battle}};
        for(const auto& [s,want]:klesta){b.scene(s);CHECK(k.read(b.p()).page==want);}
        // Leaving the battle module ends it: the next battle starts over.
        b.scene(0x00090000u);b.widgets({0x020def9cu});CHECK(k.read(b.p()).page==Page::other);
        b.scene(0x01000000u);b.widgets({R0,R1,R2});CHECK(k.read(b.p()).page==Page::other);
        // A state loaded in the middle of the turns (turn number in the low half) is a battle at once.
        Reader t;b.scene(0x01000003u);CHECK(t.read(b.p()).page==Page::battle);
    }
    {   // Battle: deployment, privilege menu, dialogue, COMMENCE and turns, with the battle's own widgets first.
        Reader r;Image a;a.widgets({R0,R1,R2,0x020dcfa0u,list_item,unit_roster,list_item});
        for(const uint32_t s:{0x01020000u,0x01060000u,0x01000000u,0x01080000u,0x01000002u}){a.scene(s);CHECK(r.read(a.p()).page==Page::battle);}
        a.put(unit_shown_addr,0x0212b120u);CHECK(r.read(a.p()).page==Page::info); // a unit's page opened from the battle
        a.put(unit_shown_addr,0);CHECK(r.read(a.p()).page==Page::battle);
        Image b;b.scene(0x01000002u);b.widgets({R1,R0,R2});CHECK(r.read(b.p()).page==Page::other); // not the battle's order
    }
    {   // The privilege phase lasts longer than its list. Its confirm box leaves the picker alive.
        Reader r;Image a;a.scene(0x01060000u);
        a.widgets({R0,R1,R2});CHECK(!r.read(a.p()).privilege_menu);
        a.widgets({R0,R1,R2,privilege_owner});CHECK(!r.read(a.p()).privilege_menu);
        auto widgets=a.widgets({R0,R1,R2,privilege_owner,privilege_picker,privilege_header,box});
        const uint32_t owner=widgets[3],header=widgets[5];
        a.put(owner+0x88,header);a.put(header+0x7c,owner);
        a.put(header+0xa0,0x01000000);a.put(owner+0xa0,2u<<16);a.put(owner+0xa4,1);CHECK(!r.read(a.p()).privilege_menu);
        a.put(owner+0xa4,2);CHECK(r.read(a.p()).privilege_menu);
        a.put(header+0xa0,0x02000000);CHECK(r.read(a.p()).privilege_menu);
        a.put(owner+0xa4,0);a.put(header+0xa0,0x03000000);CHECK(r.read(a.p()).privilege_menu);
        a.put(header+0xa0,0x80000000);CHECK(!r.read(a.p()).privilege_menu);
        a.put(header+0xa0,0x02000000);a.put(header+0x7c,0);CHECK(!r.read(a.p()).privilege_menu);
        a.put(header+0x7c,owner);
        a.scene(0x01020000u);CHECK(!r.read(a.p()).privilege_menu);
        a.scene(0x01060000u);a.widgets({R0,R1,R2,privilege_picker});CHECK(!r.read(a.p()).privilege_menu);
    }
    {   // Party Unit Info (scene word 0 on the area map, 0x00090004 in town): roster with its Unit Menu, or with the unit
        // scene while the Unit Menu's slot is empty (Change Jobs handing back); the roster alone is not enough.
        Reader r;Image a;a.widgets({R0,R1,R2,unit_menu,unit_roster,list_item,list_item});CHECK(r.read(a.p()).page==Page::info);
        a.scene(0x00090004u);a.widgets({R0,R1,R2,0,unit_roster,list_item,list_item});CHECK(r.read(a.p()).page==Page::info);
        a.widgets({0x020def9cu,unit_roster});CHECK(r.read(a.p()).page==Page::other);
        // A merchant's Buy / Sell list (item details on the upper screen).
        Image s;s.scene(0x00090002u);s.widgets({0x020def9cu,0x021071acu,shop_list,0x021078a0u,box,list_item});
        CHECK(r.read(s.p()).page==Page::info);
        // The main menu and the area map are not pages of their own.
        Image m;m.widgets({0x020def9cu,0x02136850u,0x02136254u});CHECK(r.read(m.p()).page==Page::other);
    }
    {   // Clan Menu: its widget stays alive under every sub-page (here the Loot page, which uses the loot list).
        Reader r;Image a;a.scene(0x00090002u);
        a.widgets({0x020def9cu,box,box,clan_menu,0x02104da0u});CHECK(r.read(a.p()).page==Page::clan);
        a.widgets({0x020def9cu,box,box,clan_menu,loot_list,0x0210b2c0u,box,0x0210ba24u,loot_owner});CHECK(r.read(a.p()).page==Page::clan);
        // Clan Territory: the Clan Menu closes, the screen fades through black (no widgets, scene 0x00090000), then the
        // area map page (scene 0x00090006, map widgets): still the clan's page.
        a.scene(0x00090000u);a.widgets({0x020def9cu});CHECK(r.read(a.p()).page==Page::other);
        a.scene(map_scene);a.widgets({});CHECK(r.read(a.p()).page==Page::clan);
        a.widgets({0x02133038u,0x0213365cu,0x021330c4u,0x020def9cu,list_item});CHECK(r.read(a.p()).page==Page::clan);
        // The Auction House's Areas page opens the same map page: then it is the auction's.
        Reader q;Image b;b.scene(0x00090002u);b.widgets({0x020def9cu,auction_menu,0x021343f4u});CHECK(q.read(b.p()).page==Page::auction);
        b.scene(map_scene);b.widgets({0x02133038u,0x0213365cu,0x021330c4u,0x020def9cu,list_item});CHECK(q.read(b.p()).page==Page::auction);
        b.scene(0x00090002u);b.widgets({0x020def9cu,auction_records,0x021376b8u,list_item});CHECK(q.read(b.p()).page==Page::auction);
        // The lot preview and bidding (their own cards) are not the house page.
        b.scene(0x00090005u);b.widgets({0x020def9cu,0x021381f0u,0x02138288u});CHECK(q.read(b.p()).page==Page::other);
        // Without knowing which menu opened it (a save state loaded on that page), the map page is not claimed;
        // after another page the owner is forgotten.
        Reader n;CHECK(n.read(b.p()).page==Page::other);
        b.scene(map_scene);b.widgets({0x02133038u});CHECK(n.read(b.p()).page==Page::other);
        Image u;u.widgets({R0,R1,R2,unit_menu,unit_roster});CHECK(q.read(u.p()).page==Page::info);
        CHECK(q.read(b.p()).page==Page::other);
    }
    {   // Bazaar: the loot picker / loot list, or the grade list (a menu list owned by the loot list's kind). The shop's
        // own menu uses the same menu list owned by another kind, and Sell Loot uses other widgets.
        Reader r;Image a;a.scene(0x00090002u);
        a.widgets({0x020def9cu,box,list_item,loot_picker,list_item,loot_list,0x0210b2c0u,0x0210ba24u,loot_owner});
        CHECK(r.read(a.p()).page==Page::bazaar);
        auto objs=a.widgets({0x020def9cu,0x02133c58u,list_item,menu_list,list_item});
        a.put(objs[3]+menu_list_owner,loot_owner);CHECK(r.read(a.p()).page==Page::bazaar);
        a.put(objs[3]+menu_list_owner,0x0213673cu);CHECK(r.read(a.p()).page==Page::other);
        a.widgets({0x020def9cu,0x02135ca8u,0x0213671cu,list_item,0x02136318u});CHECK(r.read(a.p()).page==Page::other);
        // From the loot list to the grade list the game builds the list's box first (~200 frames, box alone): still the
        // Bazaar. The same box alone without a Bazaar list just before it is not.
        Reader g;Image b;b.scene(0x00090002u);
        b.widgets({0x020def9cu,box,list_item,0,list_item,loot_list});CHECK(g.read(b.p()).page==Page::bazaar);
        b.widgets({0x020def9cu,0,list_item,list_box,list_item});CHECK(g.read(b.p()).page==Page::bazaar);
        CHECK(g.read(b.p()).page==Page::bazaar);
        Reader h;CHECK(h.read(b.p()).page==Page::other);
        // The shop's own menu (a menu list owned by another kind) ends it.
        auto menu=b.widgets({0x020def9cu,list_box,list_item,menu_list,list_item});b.put(menu[3]+menu_list_owner,0x0213673cu);
        CHECK(g.read(b.p()).page==Page::other);
        b.widgets({0x020def9cu,0,list_item,list_box,list_item});CHECK(g.read(b.p()).page==Page::other);
    }
    std::puts("dev_window_page_memory: battle / Klesta intro / Unit Info / shop / clan / territory / auction / bazaar PASS");
    return 0;
}
