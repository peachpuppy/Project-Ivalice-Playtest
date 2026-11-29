// Fitting room panel: unit record, stat rule, steps, entering/leaving, drawing.
// Authored data only (a made-up RAM image and screens); no game data.
#include "dev_window_fitting.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"fitting check failed at %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace viewer_shop;
using viewer_fitting::Step;

static std::vector<uint8_t> ram(ram_size,0);
static void w8(uint32_t a,uint8_t v){ram[a-ram_base]=v;}
static void w16(uint32_t a,uint16_t v){w8(a,v&255);w8(a+1,v>>8);}
static void w32(uint32_t a,uint32_t v){w16(a,v&0xffff);w16(a+2,v>>16);}
static const char authored_charset[]=" ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
static uint8_t code(char c){const char* p=std::strchr(charset_head,c);return p && c?static_cast<uint8_t>(p-charset_head+1):1;}
static void group(uint32_t a,int count,const std::vector<std::pair<int,std::string>>& names){
    w16(a,static_cast<uint16_t>(count));
    uint32_t off=2u+10u*count;
    for(int i=0;i<count;++i){
        std::string s="x";
        for(auto& n:names)if(n.first==i)s=n.second;
        w32(a+2+10u*i,static_cast<uint32_t>(s.size()+1));w32(a+6+10u*i,off);
        for(size_t k=0;k<s.size();++k)w8(a+off+static_cast<uint32_t>(k),code(s[k]));
        w8(a+off+static_cast<uint32_t>(s.size()),0);
        off+=static_cast<uint32_t>(s.size()+1);
    }
}
static void item(int id,int cat,std::initializer_list<std::pair<int,int>> stats,std::initializer_list<std::pair<int,int>> teaches={}){
    const uint32_t a=item_table_addr+static_cast<uint32_t>(id*item_size);
    for(int k=0;k<item_size;++k)w8(a+static_cast<uint32_t>(k),0);
    w16(a,static_cast<uint16_t>(cat));
    for(auto s:stats)w8(a+stat_offset[s.first],static_cast<uint8_t>(s.second));
    int k=0;for(auto t:teaches){w8(a+0x1B+k,static_cast<uint8_t>(t.first));w16(a+0x1E + 2u*k,static_cast<uint16_t>(t.second));++k;}
}
// A made-up unit in roster slot 2 (job 3 "Knight", name 12 "Pell").
constexpr uint32_t rec=viewer_fitting::roster_addr+2*viewer_fitting::record_size;
static void build_ram(){
    for(int i=1;i<=equipment_last;++i)item(i,1+i%0x23,{});
    item(10,2,{{attack,20}},{{3,50}});                  // the equipped weapon
    item(11,26,{{defense,10},{evasion,4}});             // a shield
    item(12,2,{{attack,26},{evasion,1}},{{3,51},{9,51}}); // the weapon tried on
    item(13,29,{{defense,3},{move,1}});                 // a hat with Move +1
    std::memcpy(&ram[0x00331000],authored_charset,sizeof(authored_charset));
    group(0x02310000,item_name_count,{{10,"Blade"},{11,"Buckler"},{12,"Saber"},{13,"Cap"}});
    group(0x02320000,ability_name_count,{{50,"Rush"},{51,"Guard"}});
    group(0x02328000,job_name_count,{{3,"Knight"},{9,"Fencer"}});
    group(0x02330000,viewer_fitting::unit_name_count,{{12,"Pell"}});
    w8(rec+0x06,3);w16(rec+0x0C,0x8000|12);w8(rec+0x1A,7);w8(rec+0x1C,55);
    w16(rec+0x34,80);w16(rec+0x36,90);w16(rec+0x38,5);w16(rec+0x3A,20);
    w16(rec+0x3C,100);w16(rec+0x3E,82);w16(rec+0x40,40);w16(rec+0x42,63); // shown 25 20 10 15 before gear
    w16(rec+0x44,10);w16(rec+0x46,11);
    w32(viewer_fitting::unit_ptr_addr,rec);
    w32(viewer_fitting::fitting_flag_addr,1); // the shop's fitting room (0 = the Unit Info menu)
}
static std::vector<uint32_t> screen(uint32_t c){return std::vector<uint32_t>(256*192,c);}
static void put(std::vector<uint32_t>& s,int x,int y,uint32_t c){s[static_cast<size_t>(y)*256+x]=c;}

int main(){
    build_ram();
    auto info=screen(0x00405a);put(info,60,4,0x0082a2);put(info,200,4,0x00598a);put(info,128,20,0x002830);
    auto scene=screen(0x6d8a5a),black=screen(0x000000),room=screen(0x8a6d4d),dim=screen(0x101410);
    CHECK(viewer_fitting::info_top(info.data()) && !viewer_fitting::info_top(scene.data()));
    CHECK(viewer_fitting::dark(black.data()) && viewer_fitting::dark(dim.data()) && !viewer_fitting::dark(scene.data()));

    viewer_fitting::Tracker t;
    // Choosing a unit: the record, the names and the stat rule (internal / 4 + gear).
    w32(viewer_fitting::step_addr,0);w32(selected_item_addr,43);
    t.update(info.data(),scene.data(),ram.data());
    CHECK(t.active && t.step==Step::choose_unit && t.unit.ok && t.unit.level==7 && t.unit.hp==80 && t.unit.max_mp==20);
    CHECK(std::strcmp(t.name,"Pell")==0 && std::strcmp(t.job_name,"Knight")==0);
    CHECK(std::strcmp(t.gear[0].name,"Blade")==0 && std::strcmp(t.gear[1].name,"Buckler")==0 && !t.gear[2].ok);
    CHECK(t.now(0)==25+20 && t.now(1)==20+10 && t.now(2)==10 && t.now(3)==15 && t.now(4)==55 && t.now(5)==4);
    // Choosing a slot: the hovered slot's item is the one replaced later.
    w32(viewer_fitting::step_addr,2);w32(selected_item_addr,10);
    t.update(info.data(),scene.data(),ram.data());
    CHECK(t.step==Step::choose_slot && t.was_id==10 && t.shown.id==10);
    // Trying an item from the shop list: now vs with it.
    w32(viewer_fitting::step_addr,1);w32(selected_item_addr,12);
    t.update(info.data(),scene.data(),ram.data());
    CHECK(t.step==Step::try_item && t.was_id==10 && std::strcmp(t.shown.name,"Saber")==0);
    CHECK(t.with_tried(attack)==51 && t.with_tried(evasion)==5 && t.with_tried(defense)==30);
    CHECK(t.shown.ability_count==2 && std::strcmp(t.shown.job_name[1].data(),"Fencer")==0);
    // An empty slot: the tried item adds to what is worn.
    w32(viewer_fitting::step_addr,2);w32(selected_item_addr,0);
    t.update(info.data(),scene.data(),ram.data());
    CHECK(t.was_id==0);
    w32(viewer_fitting::step_addr,1);w32(selected_item_addr,13);
    t.update(info.data(),scene.data(),ram.data());
    CHECK(t.with_tried(defense)==33 && t.with_tried(attack)==45 && t.with_tried(move)==1);

    // Drawing: frame, rows and the foot, deterministic; no writes outside the panel.
    {
        const int pw=118,ph=220;
        std::vector<uint32_t> a(static_cast<size_t>(pw)*(ph+2),0xabcdefu),b(a);
        viewer_fitting::render(t,a.data()+pw,pw,ph);
        viewer_fitting::render(t,b.data()+pw,pw,ph);
        CHECK(a==b);
        for(int x=0;x<pw;++x)CHECK(a[static_cast<size_t>(x)]==0xabcdefu && a[static_cast<size_t>((ph+1)*pw+x)]==0xabcdefu);
        int green=0,red=0;
        for(uint32_t v:a){green+=v==0x86e7aeu;red+=v==0xd73c1cu;}
        CHECK(green>0 && red==0); // Defense up (hat), nothing down
        // Small panel: still drawn, nothing outside.
        std::vector<uint32_t> s(static_cast<size_t>(96)*150,0);
        viewer_fitting::render(t,s.data(),96,150);
        CHECK(s[0]==0 && s[96*75+48]!=0);
    }

    // The Unit Info menu (fitting flag 0): the same tracker and panel, in the
    // game's Unit Info colours, with "Equip" for A; flag 1 again is the shop's
    // fitting room, drawn exactly as before.
    {
        const int pw=118,ph=220;
        std::vector<uint32_t> shop_panel(static_cast<size_t>(pw)*ph,0),menu_panel(shop_panel),again(shop_panel);
        CHECK(!t.unit_menu && t.step==Step::try_item);
        viewer_fitting::render(t,shop_panel.data(),pw,ph);
        w32(viewer_fitting::fitting_flag_addr,0);
        const uint64_t before=t.version;
        t.update(info.data(),scene.data(),ram.data());
        CHECK(t.active && t.unit_menu && t.version!=before && t.step==Step::try_item && t.with_tried(defense)==33);
        viewer_fitting::render(t,menu_panel.data(),pw,ph);
        int shop_colours=0,menu_fill=0,menu_bar=0,green=0;
        for(uint32_t v:menu_panel){shop_colours+=v==c_fill||v==c_rim||v==c_bar||v==c_outer||v==c_line;
            menu_fill+=v==0x004979u;menu_bar+=v==0x1859bau;green+=v==0x86e7aeu;}
        CHECK(shop_colours==0 && menu_fill>0 && menu_bar>0 && green>0);
        int fill=0;for(uint32_t v:shop_panel)fill+=v==c_fill;
        CHECK(fill>0);
        // The foot's A label and the comparison bar differ ("Equip"/"Buy", "CHANGE TO"/"TRYING ON").
        bool foot_differs=false;
        for(int y=ph-18;y<ph-4;++y)for(int x=19;x<pw/2;++x){
            const size_t i=static_cast<size_t>(y)*pw+x;
            foot_differs|=(shop_panel[i]==c_outer)!=(menu_panel[i]==0x182038u);
        }
        CHECK(foot_differs);
        // Any other flag value keeps the fitting room's panel.
        w32(viewer_fitting::fitting_flag_addr,5);
        t.update(info.data(),scene.data(),ram.data());
        CHECK(!t.unit_menu);
        w32(viewer_fitting::fitting_flag_addr,1);
        t.update(info.data(),scene.data(),ram.data());
        viewer_fitting::render(t,again.data(),pw,ph);
        CHECK(!t.unit_menu && again==shop_panel);
    }

    // The info page at half brightness (the game's fade) is still the fitting
    // room, and the panel follows the fade; a one-frame redraw keeps it.
    {
        auto half=screen(0x00202d);put(half,60,4,0x004151);put(half,200,4,0x002c45);put(half,128,20,0x001418);
        CHECK(viewer_fitting::info_level(half.data())>=120 && viewer_fitting::info_level(half.data())<=136);
        CHECK(viewer_fitting::info_level(info.data())==256 && viewer_fitting::info_level(scene.data())==0 && viewer_fitting::info_level(room.data())==0);
        t.update(half.data(),scene.data(),ram.data());
        CHECK(t.active && t.fade>=120 && t.fade<=136);
        t.update(info.data(),scene.data(),ram.data());
        CHECK(t.fade==256);
        t.update(scene.data(),scene.data(),ram.data());
        CHECK(t.active);
    }
    // Leaving: the fade to black keeps the layout with the panel black, the shop room drops it.
    for(int i=0;i<12;++i)t.update(black.data(),black.data(),ram.data());
    CHECK(t.active && t.fade==0);
    {
        std::vector<uint32_t> p(static_cast<size_t>(118)*220,0x123456u);
        viewer_fitting::render(t,p.data(),118,220);
        for(uint32_t v:p)CHECK(v==0);
    }
    t.update(room.data(),room.data(),ram.data());
    CHECK(!t.active);
    // A screen that is not the fitting room's never holds it.
    t.update(info.data(),scene.data(),ram.data());
    for(unsigned i=0;i<=viewer_fitting::Tracker::hold_frames;++i)t.update(room.data(),room.data(),ram.data());
    CHECK(!t.active);
    // Entering: the unit is set while both screens are still dark.
    t.update(black.data(),black.data(),ram.data());
    CHECK(t.active && t.fade==0);
    // Outside the fitting room the unit pointer is zero.
    w32(viewer_fitting::unit_ptr_addr,0);
    t.update(info.data(),scene.data(),ram.data());
    CHECK(!t.active);
    // Invalid records are refused: misaligned, outside the roster, broken fields, unknown step.
    w32(viewer_fitting::unit_ptr_addr,rec+4);t.update(info.data(),scene.data(),ram.data());CHECK(!t.active);
    w32(viewer_fitting::unit_ptr_addr,viewer_fitting::roster_addr+40*viewer_fitting::record_size);t.update(info.data(),scene.data(),ram.data());CHECK(!t.active);
    w32(viewer_fitting::unit_ptr_addr,rec);w16(rec+0x34,200);t.update(info.data(),scene.data(),ram.data());CHECK(!t.active);
    w16(rec+0x34,80);w32(viewer_fitting::step_addr,7);t.update(info.data(),scene.data(),ram.data());CHECK(!t.active);
    w32(viewer_fitting::step_addr,0);t.update(info.data(),scene.data(),ram.data());CHECK(t.active);
    // No RAM view: nothing shown.
    t.update(info.data(),scene.data(),nullptr);CHECK(!t.active);
    std::puts("dev_window_fitting: record, stat rule, steps, Unit Info menu, enter/leave, drawing PASS");
    return 0;
}
