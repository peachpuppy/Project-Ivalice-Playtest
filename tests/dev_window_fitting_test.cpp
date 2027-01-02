// The unit whose page the game shows: record, stat rule, steps, entering/leaving.
// Authored data only (a made-up RAM image and screens); no game data.
#include "dev_window_fitting.hpp"
#include "dev_menu_cards.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"fitting check failed at %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace viewer_shop;
using viewer_fitting_room::Step;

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
constexpr uint32_t rec=viewer_fitting_room::roster_addr+2*viewer_fitting_room::unit_record_size;
static void build_ram(){
    for(int i=1;i<=equipment_last;++i)item(i,1+i%0x23,{});
    item(10,2,{{attack,20}},{{3,50}});                  // the equipped weapon
    item(11,26,{{defense,10},{evasion,4}});             // a shield
    item(12,2,{{attack,26},{evasion,1}},{{3,51},{9,51}}); // the weapon tried on
    item(13,29,{{defense,3},{move,1}});                 // a hat with Move +1
    std::memcpy(&ram[0x00331000],authored_charset,sizeof(authored_charset));
    group(0x02310000,item_name_count,{{10,"Blade"},{11,"Buckler"},{12,"Saber"},{13,"Cap"}});
    group(0x02320000,ability_name_count,{{50,"Rush"},{51,"Guard"},{830,"Riposte"}});
    group(0x02338000,viewer_fitting_room::ability_set_name_count,{{5,"Swordplay"},{40,"Tricks"}});
    w16(viewer_fitting_room::job_table_addr+3*viewer_fitting_room::job_row_size+viewer_fitting_room::job_a_ability_set,5); // Knight: Swordplay
    group(0x02328000,job_name_count,{{3,"Knight"},{9,"Fencer"}});
    group(0x02330000,viewer_fitting_room::unit_name_count,{{12,"Pell"}});
    w8(rec+0x06,3);w16(rec+0x0C,0x8000|12);w8(rec+0x1A,7);w8(rec+0x1C,55);
    w16(rec+0x34,80);w16(rec+0x36,90);w16(rec+0x38,5);w16(rec+0x3A,20);
    w16(rec+0x3C,100);w16(rec+0x3E,82);w16(rec+0x40,40);w16(rec+0x42,63); // shown 25 20 10 15 before equipment
    w16(rec+0x44,10);w16(rec+0x46,11);
    w8(rec+0x09,4);w8(rec+0x1B,42);w8(rec+0x0F,40);w16(rec+0x4E,830);w16(rec+0x50,0); // unit 04, EXP. 42, Tricks, Riposte, no P
    w32(viewer_fitting_room::unit_ptr_addr,rec);
    w32(viewer_fitting_room::fitting_room_flag_addr,1); // the shop's fitting room (0 = the Unit Info menu)
    for(int r=0;r<viewer_shop::learnable_jobs_count;++r)w8(viewer_shop::learnable_jobs_addr+4u*static_cast<uint32_t>(r),static_cast<uint8_t>(r)); // learnable-job list: row r -> job r
}
static std::vector<uint32_t> screen(uint32_t c){return std::vector<uint32_t>(256*192,c);}
static void put(std::vector<uint32_t>& s,int x,int y,uint32_t c){s[static_cast<size_t>(y)*256+x]=c;}

// The Unit Menu with only its list of items open, as the game keeps it in memory (dev_unit_pages.hpp).
static void open_item_list() {
    namespace pages = viewer_unit_pages;
    constexpr uint32_t first_widget = 0x02180000;
    constexpr uint32_t widget_size = 0x400;
    constexpr uint32_t record = 0x02184000;
    constexpr uint32_t on_the_screen = 7;
    constexpr uint32_t used_by_the_item_list = 2;

    uint32_t widget = first_widget;
    uint32_t place = viewer_parts::list;
    for (const uint32_t type : pages::menu) {
        w32(place, widget);
        w32(widget, type);
        widget += widget_size;
        place += 4;
    }
    const uint32_t party = first_widget + 3 * widget_size;
    w32(party + 0x7c, record);
    w32(record + 0xc4, party);

    const pages::Place list = pages::places[pages::item_list];
    w32(place, widget);
    w32(widget, list.type);
    w32(widget + 0x78, on_the_screen);
    w32(record + list.at, widget);
    w32(viewer_parts::list_count, static_cast<uint32_t>(pages::menu.size()) + 1);
    w32(pages::item_use, used_by_the_item_list);
}
static void close_item_list() {
    for (uint32_t place = 0; place < viewer_parts::places; ++place) {
        w32(viewer_parts::list + 4 * place, 0);
    }
    w32(viewer_parts::list_count, 0);
    w32(viewer_unit_pages::item_use, 0);
}
// The first picture of an enemy can leave the tracker waiting for Attack and Evasion.
// Normally one frame of the field keeps the record. Loading that field must start fresh.
static void check_load_while_waiting_for_unit(const uint32_t* info, const uint32_t* field) {
    struct PendingWindow {
        viewer_layout::Options layout{viewer_layout::Mode::single, false};
        unsigned wide_w = 342;
        viewer_hud::Tracker hud;
        viewer_fitting_room::Tracker fitting;
    } window;

    const auto flag = viewer_fitting_room::fitting_room_flag_addr;
    const uint32_t previous = viewer_shop::Ram{ram.data()}.u32(flag);
    w32(flag, 0);
    window.fitting.update(info, field, ram.data());
    CHECK(window.fitting.tracking && !window.fitting.active && window.fitting.unit.ok);
    auto uninterrupted = window.fitting;
    uninterrupted.update(field, field, ram.data());
    CHECK(uninterrupted.tracking && uninterrupted.unit.ok);

    viewer_menu_cards::leave_unit_after_load(&window);
    CHECK(window.fitting.tracking); // outside battle, the tracker belongs to the menus
    window.hud.battle_open = true;
    viewer_menu_cards::leave_unit_after_load(&window);
    window.fitting.update(field, field, ram.data());
    CHECK(!window.fitting.tracking && !window.fitting.unit.ok);
    w32(flag, previous);
}

static void test_equipment_help_evasion() {
    viewer_fitting_room::Tracker live;
    live.tracking = live.unit_menu = live.unit.ok = live.unit.roster = true;
    live.unit.record = rec;
    live.unit.equipment[0] = 10;
    live.step = Step::choose_slot;
    const auto slot = live.stable_menu_slot(true);
    CHECK(slot == 3 && !live.stable_menu_slot());
    CHECK(!live.save_equipment_hint()[0]);
    auto loaded = live;
    live.active = live.evasion_known = true;
    live.unit.evasion_base = 7;
    IconMemory original, restored;
    original.pal[10] = 2;
    const auto hint = live.save_equipment_hint(&original);
    // Any page of the unit keeps Evasion for a saved state, also where it was only read from the drawn page.
    CHECK(live.save_page_values() == live.save_equipment_hint());
    auto drawn = live;
    drawn.evasion_known = false;
    drawn.unit.evasion_base = 0;
    drawn.drawn_evasion = 7;
    CHECK(drawn.save_page_values() == live.save_page_values());
    drawn.active = false;
    CHECK(!drawn.save_page_values()[0]);
    loaded.restore_equipment_hint(slot + 1, hint);
    CHECK(!loaded.active && !loaded.evasion_known);
    loaded.unit.equipment[0] = 11;
    loaded.restore_equipment_hint(slot, hint, &restored);
    CHECK(!loaded.evasion_known && !restored.known(11));
    loaded.unit.equipment[0] = 10;
    auto damaged = hint;
    damaged[0] = 257;
    loaded.restore_equipment_hint(slot, damaged);
    CHECK(!loaded.evasion_known);
    loaded.restore_equipment_hint(slot, hint, &restored);
    CHECK(restored.get(10) == 2);
    CHECK(loaded.active && loaded.evasion_known && loaded.unit.evasion_base == 7);
    loaded.unit.evasion_base = 9;
    restored.pal[10] = 0;
    loaded.restore_equipment_hint(slot, hint, &restored);
    CHECK(restored.get(10) == 0);
    CHECK(loaded.unit.evasion_base == 9);
}

int main(){
    test_equipment_help_evasion();
    build_ram();
    auto info=screen(0x00405a);put(info,60,0,0x0082a2);put(info,60,4,0xcfe7df);/* a long name's letter */put(info,200,4,0x00598a);put(info,128,20,0x002830);
    auto scene=screen(0x6d8a5a),black=screen(0x000000),room=screen(0x8a6d4d),dim=screen(0x101410);
    CHECK(viewer_fitting_room::info_top(info.data()) && !viewer_fitting_room::info_top(scene.data()));
    CHECK(viewer_fitting_room::dark(black.data()) && viewer_fitting_room::dark(dim.data()) && !viewer_fitting_room::dark(scene.data()));

    viewer_fitting_room::Tracker t;
    // Choosing a unit: the record, the names and the stat rule (internal / 4 + equipment).
    w32(viewer_fitting_room::fitting_room_step_addr,0);w32(selected_item_addr,43);
    t.update(info.data(),scene.data(),ram.data());
    CHECK(t.tracking && t.step==Step::choose_unit && t.unit.ok && t.unit.level==7 && t.unit.hp==80 && t.unit.max_mp==20);
    CHECK(std::strcmp(t.name,"Pell")==0 && std::strcmp(t.job_name,"Knight")==0);
    CHECK(std::strcmp(t.equipment[0].name,"Blade")==0 && std::strcmp(t.equipment[1].name,"Buckler")==0 && !t.equipment[2].ok);
    const auto stat = [&](Stat which) { return viewer_fitting_room::stat_value(t.unit, which, t.equipment); };
    CHECK(stat(evasion) == 4 && stat(speed) == 55 && stat(attack) == 25 + 20);
    CHECK(stat(defense) == 20 + 10 && stat(magick) == 10 && stat(resistance) == 15);
    // Without a weapon the job's own power counts instead. A shield is held in a hand too, but it is no weapon.
    {
        using viewer_fitting_room::read_unit;
        using viewer_fitting_room::stat_value;
        const auto saved_ram = ram;
        constexpr uint32_t job = viewer_fitting_room::job_table_addr + 3 * viewer_fitting_room::job_row_size;
        constexpr int own_attack = 25, own_defense = 20, bare_hands = 18;
        w8(job + viewer_fitting_room::job_bare_hands, bare_hands);
        for (const int held : {10, 11, 12, 63}) {
            w8(item_table_addr + static_cast<uint32_t>(held * item_size) + viewer_shop::item_place, 1);
        }
        const auto value_with = [&](Stat which, std::array<int, viewer_fitting_room::equipment_slots> worn) {
            std::array<Item, viewer_fitting_room::equipment_slots> items{};
            for (size_t slot = 0; slot < worn.size(); ++slot) {
                items[slot] = viewer_shop::read_item(Ram{ram.data()}, worn[slot]);
            }
            return stat_value(read_unit(Ram{ram.data()}, rec), which, items);
        };
        CHECK(value_with(attack, {0, 0, 0, 0, 0}) == own_attack + bare_hands);
        CHECK(value_with(attack, {11, 0, 0, 0, 0}) == own_attack + bare_hands);  // a shield in the first slot
        CHECK(value_with(attack, {0, 13, 0, 0, 0}) == own_attack + bare_hands);  // a hat
        CHECK(value_with(attack, {10, 0, 0, 0, 0}) == own_attack + 20);          // one weapon
        CHECK(value_with(attack, {11, 0, 0, 0, 12}) == own_attack + 26);         // it may lie in any slot
        CHECK(value_with(attack, {10, 12, 0, 0, 0}) == own_attack + 20 + 26);    // two weapons
        CHECK(value_with(defense, {0, 0, 0, 0, 0}) == own_defense);              // only Attack
        // The two items that grow with the clan.
        w8(item_table_addr + 63u * item_size + viewer_shop::stat_offset[attack], 32);
        w8(item_table_addr + 338u * item_size + viewer_shop::stat_offset[defense], 3);
        w8(0x0212D839u, 7);
        w8(0x0212D83Au, 9);
        CHECK(value_with(attack, {63, 0, 0, 0, 0}) == own_attack + 32 + 7);
        CHECK(value_with(defense, {338, 0, 0, 0, 0}) == own_defense + 3 + 9);
        CHECK(value_with(defense, {10, 0, 0, 0, 0}) == own_defense);
        w16(rec + 0x3C, 3990); // the game stops at 999
        CHECK(value_with(attack, {10, 0, 0, 0, 0}) == 999);
        ram = saved_ram;
    }
    // The hero carries the name the player chose, also when it changes with another save; without one the list's name stays.
    {
        const auto chosen=[&](const std::string& s){
            for(int o=0;o<viewer_fitting_room::hero_name_bytes;++o)
                w8(viewer_fitting_room::hero_name_addr+static_cast<uint32_t>(o),o<static_cast<int>(s.size())?code(s[static_cast<size_t>(o)]):0);
            t.update(info.data(),scene.data(),ram.data());
            return std::string(t.name);
        };
        CHECK(chosen("Saber")=="Pell"); // another unit
        group(0x02330000,viewer_fitting_room::unit_name_count,{{1,"Bell"},{12,"Pell"}});
        w16(rec+0x0C,0x8000|viewer_fitting_room::hero_name_id);
        CHECK(chosen("Saber")=="Saber");
        CHECK(chosen("Cap")=="Cap");
        CHECK(chosen("")=="Bell");
        w16(rec+0x0C,0x8000|12);
        CHECK(chosen("")=="Pell");
    }
    // v0.4 Unit Info: number, EXP., the ABILITIES lines (job's set, second set, R; no P).
    for(unsigned i=0;i<viewer_shop::Tracker::scan_frames+2 && !t.set_names;++i)t.update(info.data(),scene.data(),ram.data());
    CHECK(t.unit.unit_number==4 && t.unit.exp==42 && t.unit.a_ability_set_1==5 && t.unit.a_ability_set_2==40 && t.unit.r_ability==830 && t.unit.p_ability==0);
    CHECK(std::strcmp(t.ability_line[0].data(),"Swordplay")==0 && std::strcmp(t.ability_line[1].data(),"Tricks")==0 &&
          std::strcmp(t.ability_line[2].data(),"Riposte")==0 && t.ability_line[3][0]==0);
    // Five items, three digits, the job's Move and Jump, and the race of every job.
    {
        w16(rec+0x48,13);w16(rec+0x4A,12);w16(rec+0x4C,13);            // five items
        w16(rec+0x3C,996);w16(rec+0x3E,960);                           // Attack and Defense in three digits
        const uint32_t job=viewer_fitting_room::job_table_addr+3*viewer_fitting_room::job_row_size;
        w8(job+viewer_fitting_room::job_move,4);w8(job+viewer_fitting_room::job_jump,3);
        w32(viewer_fitting_room::fitting_room_step_addr,0);t.update(info.data(),scene.data(),ram.data());
        CHECK(t.unit.move==4 && t.unit.jump==3 && stat(attack)>=200);
        CHECK(viewer_fitting_room::stat_value(t.unit,move,t.equipment)==4+2); // two hats, Move +1 each
        CHECK(std::count_if(t.equipment.begin(),t.equipment.end(),[](const auto& e){return e.ok;})==5);
        w16(rec+0x48,0);w16(rec+0x4A,0);w16(rec+0x4C,0);t.update(info.data(),scene.data(),ram.data());
        CHECK(std::count_if(t.equipment.begin(),t.equipment.end(),[](const auto& e){return e.ok;})==2);
        {
            const int races[]={0,1,2,4,7,10,40};
            for(int k=0;k<7;++k){
                w8(job+viewer_fitting_room::job_race,static_cast<uint8_t>(races[k])); // re-read the unit (read on a step change)
                w32(viewer_fitting_room::fitting_room_step_addr,2);t.update(info.data(),scene.data(),ram.data());
                w32(viewer_fitting_room::fitting_room_step_addr,0);t.update(info.data(),scene.data(),ram.data());
                CHECK(t.unit.race==races[k]);
            }
            w8(job+viewer_fitting_room::job_race,0);t.update(info.data(),scene.data(),ram.data());
        }
        // The effect of the item the game shows, in the game's words from the asset file (authored text).
        {
            const uint32_t cap=item_table_addr+13u*item_size;w8(cap+0x12,5); // the Cap: effect line 5
            std::vector<std::string> fx(equipment_effect_count,std::string());
            std::string line;for(char c:std::string("Equip Reflect"))line.push_back(static_cast<char>(code(c)));
            fx[4]=line;
            t.effect_texts=&fx;
            w32(viewer_fitting_room::fitting_room_step_addr,2);w32(selected_item_addr,13);t.update(info.data(),scene.data(),ram.data());
            CHECK(std::strcmp(t.shown_effect_line.data(),"Equip Reflect")==0);
            t.effect_texts=nullptr;w8(cap+0x12,0);
            w32(viewer_fitting_room::fitting_room_step_addr,0);w32(selected_item_addr,43);t.update(info.data(),scene.data(),ram.data());
        }
        w16(rec+0x3C,100);w16(rec+0x3E,82);t.update(info.data(),scene.data(),ram.data());
    }
    // The game's "(X) Item List" tab at the play screen's lower right (authored stand-in: its edge,
    // highlight, body, shade and bottom rows at the right end); the selected-unit card looks for it.
    {
        auto lower=screen(0x405a40);
        for(int x=160;x<256;++x){put(lower,x,177,viewer_fitting_room::c_tab_edge);put(lower,x,178,viewer_fitting_room::c_tab_light);
            for(int y=179;y<189;++y)put(lower,x,y,viewer_fitting_room::c_tab_body);
            put(lower,x,189,viewer_fitting_room::c_tab_shade);put(lower,x,190,viewer_fitting_room::c_tab_black);}
        CHECK(viewer_fitting_room::x_tab_at_bottom(lower.data()) && !viewer_fitting_room::x_tab_at_bottom(scene.data()));
        // A longer label's letters and their shadow reach column 250 (Spanish): still the tab.
        for(int x=180;x<=250;++x)for(int y=179;y<189;++y)put(lower,x,y,(x+y)%3?0x1c243c:0xcfe7df);
        CHECK(viewer_fitting_room::x_tab_at_bottom(lower.data()));
        // Not the tab: no body at its end, or one of its edge rows missing at one place.
        {auto other=lower;put(other,254,182,0x405a40);CHECK(!viewer_fitting_room::x_tab_at_bottom(other.data()));}
        for(const int x:{236,246,254})for(const int y:{177,178,189,190}){
            auto other=lower;put(other,x,y,0x405a40);CHECK(!viewer_fitting_room::x_tab_at_bottom(other.data()));
        }
    }
    // Choosing a slot: the hovered slot's item is the one replaced later.
    w32(viewer_fitting_room::fitting_room_step_addr,2);w32(selected_item_addr,10);
    t.update(info.data(),scene.data(),ram.data());
    CHECK(t.step==Step::choose_slot && t.was_id==10 && t.shown.id==10);
    // Trying an item from the shop list.
    w32(viewer_fitting_room::fitting_room_step_addr,1);w32(selected_item_addr,12);
    t.update(info.data(),scene.data(),ram.data());
    CHECK(t.step==Step::try_item && t.was_id==10 && std::strcmp(t.shown.name,"Saber")==0);
    CHECK(t.shown.ability_count==2 && std::strcmp(t.shown.job_name[1].data(),"Fencer")==0);
    // An empty slot.
    w32(viewer_fitting_room::fitting_room_step_addr,2);w32(selected_item_addr,0);
    t.update(info.data(),scene.data(),ram.data());
    CHECK(t.was_id==0);
    w32(viewer_fitting_room::fitting_room_step_addr,1);w32(selected_item_addr,13);
    t.update(info.data(),scene.data(),ram.data());

    // The Unit Info menu (fitting flag 0): the same tracker; flag 1 again is the shop's fitting room.
    {
        CHECK(!t.unit_menu && t.step==Step::try_item);
        w32(viewer_fitting_room::fitting_room_flag_addr,0);
        const uint64_t before=t.version;
        t.update(info.data(),scene.data(),ram.data());
        CHECK(t.tracking && t.unit_menu && t.version!=before && t.step==Step::try_item);
        // Set Abilities (966-74 capture, campaign replay frame 20520): the game's
        // ability page replaces the drawn panel; back on the unit page it returns.
        auto abil=info;put(abil,223,55,0x101008);put(abil,247,56,0x101008);put(abil,24,75,0x182038);
        put(abil,52,75,0x08b2b2);put(abil,75,77,0x08b2b2);put(abil,29,98,0x182038);
        CHECK(viewer_fitting_room::abilities_top(abil.data()) && !viewer_fitting_room::abilities_top(info.data()));
        // v0.4 (no snapping): with the drawn page up for this unit, the layout stays and the game's own
        // ability page is shown in the panel's place; with no drawn page, the viewer's info layout shows it.
        const bool was_active=t.active;
        t.update(abil.data(),scene.data(),ram.data());
        CHECK(was_active?(t.tracking && t.active && t.set_abilities):!t.tracking);
        t.update(info.data(),scene.data(),ram.data());
        CHECK(t.tracking && t.unit_menu);
        // View Abilities of a guest in a battle: the game's menu does not name that page, so a loaded state does.
        w32(viewer_fitting_room::fitting_room_step_addr,0);
        for(const bool is_loaded:{false,true}){
            viewer_fitting_room::Tracker guest;guest.is_battle_ability_page_loaded=is_loaded;
            guest.update(abil.data(),scene.data(),ram.data());
            CHECK(guest.tracking==is_loaded && !guest.is_battle_ability_page_loaded);
        }
        w32(viewer_fitting_room::fitting_room_step_addr,1);
        // Any other flag value is the fitting room.
        w32(viewer_fitting_room::fitting_room_flag_addr,5);
        t.update(info.data(),scene.data(),ram.data());
        CHECK(!t.unit_menu);
        w32(viewer_fitting_room::fitting_room_flag_addr,1);
        t.update(info.data(),scene.data(),ram.data());
        CHECK(!t.unit_menu);
    }

    // The info page at half brightness (the game's fade) is still the fitting
    // room, and the panel follows the fade; a one-frame redraw keeps it.
    {
        auto half=screen(0x00202d);put(half,60,0,0x004151);put(half,60,4,0x67736f);put(half,200,4,0x002c45);put(half,128,20,0x001418);
        CHECK(viewer_fitting_room::info_level(half.data())>=120 && viewer_fitting_room::info_level(half.data())<=136);
        CHECK(viewer_fitting_room::info_level(info.data())==256 && viewer_fitting_room::info_level(scene.data())==0 && viewer_fitting_room::info_level(room.data())==0);
        {   // The upper screen's fade after the Item List, as recorded (2975-2987, the three points): the light
            // rises in every picture, also in 2980, where the title bar's gleam covers the second point.
            struct Row {int level;uint32_t a,b,c;};
            static constexpr Row fade[]={{0,0,0,0},{19,0x00080c,0x000408,0x000404},{32,0x001014,0x000c10,0x000408},{63,0x002028,0x001824,0x000c0c},
                {82,0x002834,0x001c2c,0x000c10},{115,0x003849,0x143061,0x001014},{128,0x004151,0x002c45,0x001418},{160,0x005165,0x003855,0x001820},
                {179,0x005971,0x003c5d,0x001c20},{212,0x006986,0x004971,0x002028},{224,0x00718e,0x004d79,0x00242c},{243,0x00799a,0x005582,0x00242c},
                {256,0x0082a2,0x00598a,0x002830}};
            std::vector<uint32_t> top(256*192,0);int before=-1;
            for(const auto& r:fade){
                top[60]=r.a;top[4*256+200]=r.b;
                top[4*256+60]=static_cast<uint32_t>((0xcf*r.level/256)<<16|(0xe7*r.level/256)<<8|(0xdf*r.level/256)); // a long name's letter
                top[20*256+128]=r.c;
                const int light=viewer_fitting_room::info_light(top.data());
                const int sure=r.level<32?0:r.level; // almost black, it could be the jobs table as well
                CHECK(light==sure && light>=before);before=light;
            }
            top[60]=0x9ad3ff; // the gleam on the first point
            CHECK(viewer_fitting_room::info_light(top.data())==256);
            CHECK(viewer_fitting_room::info_light(scene.data())==0 && viewer_fitting_room::info_light(room.data())==0);
        }
        t.update(half.data(),scene.data(),ram.data());
        CHECK(t.tracking && t.fade>=120 && t.fade<=136);
        t.update(info.data(),scene.data(),ram.data());
        CHECK(t.fade==256);
        t.update(scene.data(),scene.data(),ram.data());
        CHECK(t.tracking);
    }
    // Leaving: the fade to black keeps the layout with the panel black, the shop room drops it.
    for(int i=0;i<12;++i)t.update(black.data(),black.data(),ram.data());
    CHECK(t.tracking && t.fade==0);
    t.update(room.data(),room.data(),ram.data());
    CHECK(!t.tracking);
    // A screen that is not the fitting room's never holds it.
    t.update(info.data(),scene.data(),ram.data());
    for(unsigned i=0;i<=viewer_fitting_room::Tracker::hold_frames;++i)t.update(room.data(),room.data(),ram.data());
    CHECK(!t.tracking);
    // Entering: the unit is set while both screens are still dark.
    t.update(black.data(),black.data(),ram.data());
    CHECK(t.tracking && t.fade==0);
    // Outside the fitting room the unit pointer is zero.
    w32(viewer_fitting_room::unit_ptr_addr,0);
    t.update(info.data(),scene.data(),ram.data());
    CHECK(!t.tracking);
    // Invalid records are refused: misaligned, outside the roster, broken fields, unknown step.
    w32(viewer_fitting_room::unit_ptr_addr,rec+4);t.update(info.data(),scene.data(),ram.data());CHECK(!t.tracking);
    w32(viewer_fitting_room::unit_ptr_addr,viewer_fitting_room::roster_addr+40*viewer_fitting_room::unit_record_size);t.update(info.data(),scene.data(),ram.data());CHECK(!t.tracking);
    w32(viewer_fitting_room::unit_ptr_addr,rec);w16(rec+0x34,200);t.update(info.data(),scene.data(),ram.data());CHECK(!t.tracking);
    w16(rec+0x34,80);w32(viewer_fitting_room::fitting_room_step_addr,7);t.update(info.data(),scene.data(),ram.data());CHECK(!t.tracking);
    w32(viewer_fitting_room::fitting_room_step_addr,0);t.update(info.data(),scene.data(),ram.data());CHECK(t.tracking);
    {   // The Item List at the step of Change Equipment shows no unit; Change Equipment itself does.
        constexpr uint32_t inventory_step = 1;
        w32(viewer_fitting_room::fitting_room_step_addr, inventory_step);
        t.update(info.data(), scene.data(), ram.data());
        CHECK(t.tracking);
        open_item_list();
        CHECK(viewer_unit_pages::items({ram.data()}).open);
        t.update(info.data(), scene.data(), ram.data());
        CHECK(!t.tracking && !t.active);
        close_item_list();
        w32(viewer_fitting_room::fitting_room_step_addr, 0);
        t.update(info.data(), scene.data(), ram.data());
        CHECK(t.tracking);
    }
    // Evasion as the game shows it: its page values (ten u16 in its working memory, found by the seven
    // stats the panel computes) give the unit's own Evasion; until then only the equipment's counts.
    {
        viewer_fitting_room::Tracker e;
        w32(viewer_fitting_room::fitting_room_step_addr,0);w32(viewer_fitting_room::unit_ptr_addr,rec);
        e.update(info.data(),scene.data(),ram.data());
        CHECK(e.tracking && !e.evasion_known);
        const int items=viewer_fitting_room::stat_value(e.unit,evasion,e.equipment);
        auto sv=[&](Stat s){return static_cast<uint16_t>(viewer_fitting_room::stat_value(e.unit,s,e.equipment));};
        const uint32_t blk=0x02240000u;
        const uint16_t vals[10]={50,235,sv(attack),sv(defense),sv(magick),sv(resistance),sv(move),sv(jump),static_cast<uint16_t>(items+5),sv(speed)};
        for(int k=0;k<10;++k)w16(blk+2u*k,vals[k]);
        for(unsigned i=0;i<viewer_fitting_room::Tracker::evasion_retry_frames;++i)e.update(info.data(),scene.data(),ram.data());
        CHECK(e.evasion_known && e.unit.evasion_base==5 && viewer_fitting_room::stat_value(e.unit,evasion,e.equipment)==items+5);
        for(int k=0;k<10;++k)w16(blk+2u*k,0);
        {   // In Spanish the values come one picture after the unit, and the next picture has them no more.
            viewer_fitting_room::Tracker late;
            late.update(info.data(), scene.data(), ram.data());
            CHECK(late.tracking && !late.evasion_known);
            for (int k = 0; k < 10; ++k) {
                w16(blk + 2u * k, vals[k]);
            }
            late.update(info.data(), scene.data(), ram.data());
            for (int k = 0; k < 10; ++k) {
                w16(blk + 2u * k, 0);
            }
            late.update(info.data(), scene.data(), ram.data());
            CHECK(late.active && late.evasion_known && late.unit.evasion_base == 5);
        }
        // A block whose other values do not match is never used.
        CHECK(viewer_fitting_room::page_evasion(Ram{ram.data()},1,2,3,4,5,6,7)==-1);
    }
    // v0.4: a battle unit outside the roster (enemy, guest): a record of the same layout in the battle
    // array, used only while the game's battle unit list names it. Its Attack and Evasion are read from
    // the digits drawn on the game's page; the panel shows only once both are read (else the game's page).
    {
        using namespace viewer_fitting_room;
        using PD=viewer_fitting_room::PageDigits;
        const uint32_t foe=battle_records_addr+unit_record_size;
        for(uint32_t o=0;o<unit_record_size;++o)w8(foe+o,ram[rec+o-ram_base]);
        w8(foe+0x09,0);                                                   // a guest's "00"
        // Made-up digit shapes (authored, not the game's) drawn in the page's value colour.
        auto shape=[](int d,int y){return static_cast<uint8_t>(((d*37+y*11+5)%113)|1);};
        auto draw=[&](std::vector<uint32_t>& s,int row,int v){
            for(int c=0;c<PD::cells;++c)for(int y=0;y<PD::glyph_h;++y)for(int x=0;x<PD::cell_w;++x)
                put(s,PD::cell_right-PD::cell_w*(c+1)+1+x,PD::row_y[row]+y,0x00405a);
            int c=0;do{const int d=v%10;
                for(int y=0;y<PD::glyph_h;++y)for(int x=0;x<PD::cell_w;++x)
                    if(shape(d,y)>>x&1)put(s,PD::cell_right-PD::cell_w*(c+1)+1+x,PD::row_y[row]+y,PD::ink);
                v/=10;++c;}while(v);
        };
        viewer_fitting_room::Tracker b;
        w32(unit_ptr_addr,foe);b.update(info.data(),scene.data(),ram.data());CHECK(!b.tracking && !b.active);   // not listed: refused
        b.job_bar=40; // of the unit before; this page shows none
        w32(battle_unit_list_addr+8,foe);b.update(info.data(),scene.data(),ram.data());
        CHECK(b.job_bar==0);
        CHECK(b.tracking && !b.active && !b.unit.roster && b.unit.level==7 && b.unit.unit_number==0); // nothing read yet: the game's page
        CHECK(b.value(attack)<0 && b.value(evasion)<0 && b.value(defense)>=0 && b.value(speed)>=0);
        check_load_while_waiting_for_unit(info.data(), scene.data());
        auto sv=[&](Stat s){return viewer_fitting_room::stat_value(b.unit,s,b.equipment);};
        auto page=[&](int attack_v,int evasion_v){
            auto s=info;
            const int vals[8]={sv(move),sv(jump),evasion_v,sv(speed),attack_v,sv(defense),sv(magick),sv(resistance)};
            for(int row=0;row<8;++row)draw(s,row,vals[row]);
            return s;
        };
        // Only digits seen in the page's known rows can be read: here Attack/Evasion reuse two known values.
        std::string seen;for(Stat s:{move,jump,speed,defense,magick,resistance})seen+=std::to_string(sv(s));
        auto good=page(sv(defense),sv(magick));                                  // Attack/Evasion use learned digits
        for(int i=0;i<8;++i)b.update(good.data(),scene.data(),ram.data());
        CHECK(b.active && b.value(attack)==sv(defense) && b.value(evasion)==sv(magick));
        {   // The next enemy by R: its record is known one picture before its page. Nothing of it is shown until then.
            const uint32_t next_foe=foe+unit_record_size;
            for(uint32_t o=0;o<unit_record_size;++o)w8(next_foe+o,ram[foe+o-ram_base]);
            w8(next_foe+0x09,2);
            const uint32_t shop_flag=viewer_shop::Ram{ram.data()}.u32(fitting_room_flag_addr);
            w32(fitting_room_flag_addr,0); // Unit Info, not the shop's Fitting Room
            viewer_fitting_room::Tracker next;
            for(int i=0;i<8;++i)next.update(good.data(),scene.data(),ram.data());
            CHECK(next.active && next.unit.record==foe);
            w32(battle_unit_list_addr+12,next_foe);w32(unit_ptr_addr,next_foe);
            next.update(good.data(),scene.data(),ram.data());
            CHECK(next.active && next.unit.record==foe);
            auto next_page=good;put(next_page,20,5,0x123456); // another number is drawn
            next.update(next_page.data(),scene.data(),ram.data());
            CHECK(next.unit.record==next_foe);
            w32(battle_unit_list_addr+12,0);w32(unit_ptr_addr,foe);w32(fitting_room_flag_addr,shop_flag);
        }
        // A digit never seen on a page: not read, the game's page is shown (no guess, no dash).
        viewer_fitting_room::Tracker c;w32(unit_ptr_addr,foe);
        int unseen=-1;for(int d=9;d>=0;--d)if(seen.find(static_cast<char>('0'+d))==std::string::npos){unseen=d;break;}
        if(unseen>=0){auto bad=page(unseen,sv(magick));for(int i=0;i<8;++i)c.update(bad.data(),scene.data(),ram.data());CHECK(c.tracking && !c.active);}
        // A page that disagrees with the record's known values teaches nothing.
        viewer_fitting_room::Tracker d2;auto wrong=page(sv(defense),sv(magick));draw(wrong,5,sv(defense)+1);
        for(int i=0;i<8;++i)d2.update(wrong.data(),scene.data(),ram.data());CHECK(d2.tracking && !d2.active);
        // A roster unit: Attack from its record; Evasion from the game's working value or its page.
        w32(unit_ptr_addr,rec);viewer_fitting_room::Tracker p;auto ppage=page(sv(attack),sv(magick));
        for(int i=0;i<8;++i)p.update(ppage.data(),scene.data(),ram.data());
        CHECK(p.tracking && p.unit.roster && p.value(attack)>=0 && p.active && p.value(evasion)==sv(magick));
        w32(unit_ptr_addr,foe+4);w32(battle_unit_list_addr+12,foe+4);b.update(info.data(),scene.data(),ram.data());CHECK(!b.tracking); // misaligned
        w32(battle_unit_list_addr+8,0);w32(battle_unit_list_addr+12,0);w32(unit_ptr_addr,rec);
    }
    // v0.4 next: the page's value digits seeded from its sprites (the page art copied at Setup): all ten
    // digits are known before any page is seen. Authored shapes at the game's tile numbers (digit d in
    // the 8x16 sprite PageDigits::digit_tile(d), ink colour 10 from its second row, outline colour 9).
    {
        using PD=viewer_fitting_room::PageDigits;
        auto shape=[](int d,int y){return static_cast<uint8_t>(((d*29+y*13+3)%127)|2);};
        std::vector<uint8_t> tiles(static_cast<size_t>(viewer_shop::page_art_tiles*viewer_shop::page_art_tile_bytes),0),pals(viewer_shop::page_art_palettes*32u,0);
        auto set_px=[&](int tile,int x,int y,int v){
            const int row_tile=tile+y/8;
            uint8_t& b=tiles[static_cast<size_t>(row_tile*viewer_shop::page_art_tile_bytes+(y%8)*4+x/2)];
            b=static_cast<uint8_t>(x&1?(b&0x0f)|(v<<4):(b&0xf0)|v);
        };
        for(int d=0;d<10;++d)for(int y=0;y<16;++y)for(int x=0;x<8;++x){
            const bool ink=y>=1 && y<=8 && x<7 && (shape(d,y-1)>>x&1);
            set_px(PD::digit_tile(d),x,y,ink?PD::digit_ink:(y<=9?9:0));
        }
        viewer_shop::PageArt art;CHECK(art.set(tiles.data(),tiles.size(),pals.data(),pals.size()));
        PD digits;digits.seed(art);
        for(int d=0;d<10;++d)CHECK(digits.known[static_cast<size_t>(d)]);
        // Every digit read back from a drawn page (values using all ten digits, one to three cells).
        const int values[8]={0,9,12,345,678,90,123,987};
        auto s=info;
        for(int row=0;row<8;++row){
            int v=values[row],c=0;
            do{const int d=v%10;
                for(int y=0;y<PD::glyph_h;++y)for(int x=0;x<PD::cell_w;++x)
                    if(shape(d,y)>>x&1)put(s,PD::cell_right-PD::cell_w*(c+1)+1+x,PD::row_y[row]+y,PD::ink);
                v/=10;++c;}while(v);
        }
        for(int row=0;row<8;++row)CHECK(digits.read(s.data(),row)==values[row]);
        // The changes beside the values: a sign, then the same digits in another colour.
        const std::array<int, 8> changes{0, 5, -4, 28, -17, 100, -9, 90};
        for (int row = 0; row < 8; ++row) {
            const int change = changes[static_cast<size_t>(row)];
            const uint32_t colour = change > 0 ? 0x28d3e3 : 0xeb8271;
            int right = 119;
            for (int rest = std::abs(change); rest; rest /= 10, right -= PD::cell_w) {
                for (int y = 0; y < PD::glyph_h; ++y) {
                    for (int x = 0; x < PD::cell_w; ++x) {
                        if (shape(rest % 10, y) >> x & 1) {
                            put(s, right - PD::cell_w + 1 + x, PD::row_y[row] + y, colour);
                        }
                    }
                }
            }
            for (int x = 1; change && x <= 5; ++x) { // the sign is not in line with the digits
                put(s, right - x, PD::row_y[row] + 3, colour);
                if (change > 0) {
                    put(s, right - 3, PD::row_y[row] + x, colour);
                }
            }
        }
        for (int row = 0; row < 8; ++row) {
            CHECK(digits.read_change(s.data(), row) == changes[static_cast<size_t>(row)]);
            CHECK(digits.read(s.data(), row) == values[row]);
        }
        // A digit that is not known yet is not the sign: "+28" is not "+8", and "-17" not "-7".
        for (const auto& [digit, row] : {std::pair{2, 3}, std::pair{1, 4}}) {
            PD learning = digits;
            learning.known[static_cast<size_t>(digit)] = false;
            CHECK(!learning.read_change(s.data(), row));
            CHECK(learning.read_change(s.data(), 1) == 5);
        }
        auto damaged = s;
        put(damaged, 119, PD::row_y[1], 0x28d3e3);
        put(damaged, 118, PD::row_y[1], 0x28d3e3);
        put(damaged, 117, PD::row_y[1] + 7, 0x28d3e3);
        put(damaged, 119, PD::row_y[1] + 7, 0x28d3e3);
        CHECK(!digits.read_change(damaged.data(), 1));
        // No page art (an older asset file): nothing seeded, the run-time learning stays the only source.
        PD none;none.seed(viewer_shop::PageArt{});for(int d=0;d<10;++d)CHECK(!none.known[static_cast<size_t>(d)]);
        // A tracker with the art reads an enemy's Attack/Evasion on its first settled page, any digits.
        using namespace viewer_fitting_room;
        const uint32_t foe=battle_records_addr+unit_record_size;
        w32(unit_ptr_addr,foe);w32(battle_unit_list_addr+8,foe);
        viewer_fitting_room::Tracker b;b.page_art=&art;b.update(info.data(),scene.data(),ram.data());
        auto sv=[&](Stat st){return viewer_fitting_room::stat_value(b.unit,st,b.equipment);};
        const int vals[8]={sv(move),sv(jump),87,sv(speed),906,sv(defense),sv(magick),sv(resistance)};
        auto pg=info;
        for(int row=0;row<8;++row){
            int v=vals[row],c=0;
            do{const int d=v%10;
                for(int y=0;y<PD::glyph_h;++y)for(int x=0;x<PD::cell_w;++x)
                    if(shape(d,y)>>x&1)put(pg,PD::cell_right-PD::cell_w*(c+1)+1+x,PD::row_y[row]+y,PD::ink);
                v/=10;++c;}while(v);
        }
        for(int i=0;i<8;++i)b.update(pg.data(),scene.data(),ram.data());
        CHECK(b.active && b.value(attack)==906 && b.value(evasion)==87);
        w32(battle_unit_list_addr+8,0);w32(unit_ptr_addr,rec);
    }
    // No RAM view: nothing shown.
    t.update(info.data(),scene.data(),nullptr);CHECK(!t.tracking);
    std::puts("dev_window_fitting: record, stat rule, steps, Unit Info menu, enter/leave PASS");
    return 0;
}
