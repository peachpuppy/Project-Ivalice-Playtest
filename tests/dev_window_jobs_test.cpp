// Change Jobs in the 16:9 window: the step, the change column, the drawn page and touch.
// Authored data only (a made-up RAM image and screens); no game data.
#include "dev_window_fitting.hpp"
#include "dev_window_jobs.hpp"
#include "dev_selected_unit_state.hpp"
#include "dev_selected_unit_cards.hpp"
#include "dev_selected_unit_view.hpp"
#include "dev_jobs_cards.hpp"
#include "dev_ability_list.hpp"
#include "dev_ability_card_state.hpp"
#include "dev_window_layout.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"jobs check failed at %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace viewer_shop;
using viewer_fitting_room::Step;

static std::vector<uint8_t> ram(ram_size,0);
static void w8(uint32_t a,uint8_t v){ram[a-ram_base]=v;}
static void w16(uint32_t a,uint16_t v){w8(a,v&255);w8(a+1,v>>8);}
static void w32(uint32_t a,uint32_t v){w16(a,v&0xffff);w16(a+2,v>>16);}
static constexpr uint32_t sample_widget=0x02030000,sample_list=0x02031000;
static void menu_widget(unsigned slot,uint32_t type,unsigned flags,bool focus,int count,int row,int scroll=0){
    const uint32_t widget=sample_widget+slot*0x200,list=sample_list+slot*0x200;
    w32(0x02130fc8+slot*4,widget);w32(widget,type);w32(widget+8,list);w32(widget+0x78,flags);
    w32(list,0x020b31e8);w16(list+0x9c,count);w16(list+0xa4,row);w16(list+0xa6,scroll);w32(list+0xc4,focus?0x10:0);
}
static void test_job_widget(){
    using namespace viewer_jobs;
    const Ram r{ram.data()};
    w32(0x021310a8,1);menu_widget(0,0x0213c79c,7,true,13,4,8);
    CHECK(read_unit_menu(r,3).page==UnitMenuPage::jobs && read_unit_menu(r,3).row==12);
    {
        const auto model=read_unit_menu(r,3);
        CHECK(model.first==8 && model.length==13);
        std::vector<uint32_t> lower(256*192),canvas(384*216);
        // The visible right rim does not prove the native list has finished
        // sliding. With ten pixels left to travel, sampling would lose the cursor.
        lower[135*256+245]=0x2486a6;lower[136*256+245]=0x14559e;
        lower[128*256+76]=0x0c1424;lower[128*256+77]=0x55c7d7;
        CHECK(!viewer_jobs_cards::list_landed(lower.data()));
        lower[128*256+66]=0x0c1424;lower[128*256+67]=0x55c7d7;
        CHECK(viewer_jobs_cards::list_landed(lower.data()));
        viewer_clan::Layout hits;
        viewer_jobs_cards::list(canvas,{},hits,lower.data(),model,true);
        auto hit=[&](int x,int y){return viewer_clan::touch(hits,384,216,x,y);};
        // Rows 8..12 are displayed but the underlying control still expects rows 0..4. (v0.4.3: the list's box at
        // jobs_list, the old layout's points moved with it.)
        const int ox=viewer_jobs_cards::jobs_list.x-4,oy=viewer_jobs_cards::jobs_list.y-8;
        for(int i=0;i<5;++i){
            auto p=hit(65+ox,35+oy+15*i);CHECK(p.x==139 && p.y==192+61+16*i);
        }
        CHECK(hit(149+ox,35+oy).x<0 && hit(60+ox,105+oy).x<0);
        hits.pieces.clear();viewer_jobs_cards::list(canvas,{},hits,lower.data(),model,false);
        CHECK(hit(65+ox,35+oy).x<0);
        viewer_jobs_cards::State card;card.visible=card.can_help=card.can_back=true;
        card.update_list_job(4);card.list_pixels.assign(1,0xcfe700);
        card.update_list_job(4);CHECK(card.list_pixels.size()==1);
        card.update_list_job(8);CHECK(card.list_pixels.empty());
        CHECK(card.key_at(80,85)==DEV_BUTTON_Y && card.key_at(90,104)==DEV_BUTTON_B);
        CHECK(!card.key_at(30,104) && !card.key_at(80,75) && !card.key_at(90,113));
        card.can_help=false;CHECK(!card.key_at(80,85) && card.key_at(90,104)==DEV_BUTTON_B);
        card.can_back=false;CHECK(!card.key_at(90,104));
        viewer_layout::Rect area{4,18,246,68};
        viewer_jobs_cards::draw_dialog(canvas,hits,lower.data(),area,{viewer_jobs_cards::Overlay::confirm,false});
        CHECK(hits.pieces.empty());
        viewer_jobs_cards::draw_dialog(canvas,hits,lower.data(),area,{viewer_jobs_cards::Overlay::help,true});
        CHECK(hits.pieces.empty());
        viewer_jobs_cards::draw_dialog(canvas,hits,lower.data(),area,{viewer_jobs_cards::Overlay::confirm,true});
        // Aligned panel interior starts at 156. The old tap at x 144 now belongs to the vitals card.
        CHECK(hit(144,182).x<0 && hit(144,198).x<0 && hit(160,160).x<0 && hit(24,64).x<0);
        CHECK(hit(160,182).x==8 && hit(160,182).y==192+59 && hit(370,198).y==192+75);
        CHECK(hit(371,198).x<0);
        // Two native lines, with the first line's last word wrapping ahead of the second line.
        std::fill(lower.begin(),lower.end(),0x247d86);
        constexpr uint32_t glyph=0xcfe7df,untouched=0x123456;
        for(int x=8;x<174;++x)lower[24*256+x]=glyph;
        for(int x=180;x<200;++x)lower[24*256+x]=glyph;
        for(int x=8;x<21;++x)lower[40*256+x]=glyph;
        std::fill(canvas.begin(),canvas.end(),untouched);
        viewer_jobs_cards::draw_dialog(canvas,hits,lower.data(),area,{viewer_jobs_cards::Overlay::confirm,true});
        CHECK(canvas[147*384+160]==glyph && canvas[147*384+325]==glyph);
        CHECK(canvas[163*384+160]==glyph && canvas[163*384+179]==glyph);
        CHECK(canvas[163*384+183]==glyph && canvas[163*384+195]==glyph);
        CHECK(canvas[163*384+144]==untouched && canvas[163*384+182]!=glyph);
    }
    CHECK(read_unit_menu(r,0).page==UnitMenuPage::unknown); // Help still shown over the Unit Menu after Back.
    w16(sample_list+0xa6,9);CHECK(read_unit_menu(r,3).page==UnitMenuPage::unknown);
    menu_widget(0,0x0213c79c,3,false,13,1);
    const uint32_t manager=0x02033000,modal=0x02034000;
    w32(0x021299ec,manager);w32(manager,modal);w32(0x021299f0,modal);
    w32(modal+0x274,modal);w32(modal+0x288,7);w32(modal+0x270,0x76);
    w8(modal+0x318,2);w16(modal+0x320,16);w16(modal+0x322,17);
    for(unsigned answer:{1u,0u}){
        w16(modal+0x31c,answer);
        const auto state=read_unit_menu(r,3);
        CHECK(state.page==UnitMenuPage::job_confirmation && state.row==1 && state.choice==static_cast<int>(answer));
    }
    w32(manager,0);CHECK(read_unit_menu(r,3).page==UnitMenuPage::unknown);
    w32(manager,modal);w16(modal+0x320,3);CHECK(read_unit_menu(r,3).page==UnitMenuPage::unknown);
    w32(0x021310a8,0);w32(0x021299f0,0);w32(0x021299ec,0);
}
static void test_ability_handover(){
    using Page=viewer_jobs::UnitMenuPage;
    viewer_ability_cards::State state;
    viewer_fitting_room::Tracker tracker;
    tracker.unit.ok=tracker.active=tracker.unit_menu=true;
    tracker.unit.record=sample_widget;
    tracker.menu_state.page=Page::ability_transition;
    viewer_law::Assets assets;
    assets.font.chars.push_back(' ');
    assets.page_art.tiles.resize(viewer_shop::page_art_tiles*viewer_shop::page_art_tile_bytes);
    viewer_jobs::RosterBackdrop floor;
    std::vector<uint32_t> upper(256*192),lower(256*192);
    auto tick=[&](){state.update(upper.data(),lower.data(),nullptr,0,tracker,assets,floor,ram.data());};
    tick();CHECK(!state.visible && state.holding_parent); // The new page and the portrait have yet to arrive.
    state.face.pixels={1};
    tick();CHECK(!state.visible && state.holding_parent && !state.interactive);
    state.base.assign(384*216,0x123456);state.hits.map({0,0,4,4},0,0);
    tick();CHECK(state.visible && state.picture()==state.base && state.hits.pieces.empty() && state.key_at(300,198)==0);
    upper[120*256+255]=42;lower[125*256+6]=0x1c969e;
    lower[125*256+15]=lower[160*256+40]=0x006da6;
    tick();CHECK(!state.visible && !state.holding_parent && state.base.empty()); // The native R detail owns the screen.
    tracker.menu_state={};tick();CHECK(!state.visible && !state.holding_parent); // Back to the roster.
    // Help can remain open while Back closes the chooser. The Help text and
    // list owner must change together, and covered controls must remain inert.
    std::fill(upper.begin(),upper.end(),0x1882cb);upper[96*256+13]=0x08b2b2;
    std::fill(lower.begin(),lower.end(),0x1c969e);
    for(int y=6;y<58;++y)std::fill_n(lower.data()+y*256+5,245,0x247d86);
    lower[145*256+130]=0x0c1424;lower[145*256+131]=0x1ce7e7;
    lower[154*256+245]=0x146d86;lower[155*256+245]=0x0c1424;
    const uint32_t manager=0x02033000,modal=0x02034000;
    w32(0x021299ec,manager);w32(manager,modal);w32(modal+0x274,modal);
    w32(modal+0x270,0x1066);w32(modal+0x288,2);w32(modal+0x318,0);w32(modal+0x320,0xffffffffu);
    state.chooser=true;state.base.assign(384*216,42);assets.font.image.assign(12,0);
    tracker.menu_state={Page::ability_slots,1,-1,0,4};
    tick();CHECK(state.visible && state.help_open && !state.chooser && state.hits.pieces.empty());
    CHECK(state.key_at(210,195)==0 && state.key_at(335,195)==DEV_BUTTON_Y);
    w32(0x021299ec,0);
    // First-use tutorial: a passive text window (not Help) that the game keeps on
    // the lower screen until A or a tap. Draw its words, let a tap on them reach
    // the original box, and keep the covered card buttons inert.
    for(int y=6;y<58;++y)std::fill_n(lower.data()+y*256+5,245,0x1c969e);
    for(int y=16;y<72;++y)std::fill_n(lower.data()+y*256+5,245,0x247d86);
    for(int x=12;x<40;++x)lower[30*256+x]=0xcfe7df;
    const uint32_t lesson=0x02035000;
    w32(0x021299f0,0);w32(0x021299ec,manager);w32(manager,lesson);w32(lesson,0);w32(lesson+4,0);
    w32(lesson+0x274,lesson);w32(lesson+0x270,6);w32(lesson+0x288,2);
    w32(lesson+0x10,0x00100004);w32(lesson+0x14,0x003800f7); // Spare memory, frame 3220.
    w32(lesson+0x318,0);w32(lesson+0x320,0xffffffffu);
    state.base.assign(384*216,42);
    tick();CHECK(state.visible && state.help_open && state.tutorial_open && state.interactive);
    CHECK(std::count(state.canvas.begin(),state.canvas.end(),0xcfe7dfu)>=28 && state.canvas[141*384+165]==0xcfe7df);
    CHECK(state.key_at(335,195)==0 && state.key_at(210,195)==0);
    {const auto tap=viewer_clan::touch(state.hits,384,216,165,141);CHECK(tap.x==12 && tap.y==192+30);}
    CHECK(viewer_clan::touch(state.hits,384,216,40,40).x<0); // The card outside the box stays inert.
    w32(lesson+0x288,1);tick(); // Still revealing its text: shown, but no input yet.
    CHECK(state.visible && state.tutorial_open && !state.interactive && state.hits.pieces.empty());
    w32(lesson+0x288,2);w32(0x021299f0,lesson);tick();CHECK(state.tutorial_open && !state.interactive);
    w32(0x021299f0,0);
    w32(lesson+0x270,0x1066);tick(); // Ordinary Y Help keeps its own Y/B behaviour.
    CHECK(state.help_open && !state.tutorial_open && state.key_at(335,195)==DEV_BUTTON_Y);
    w32(lesson+0x270,6);w32(lesson+0x10,0x00500004);tick();CHECK(!state.tutorial_open); // Another window.
    w32(lesson+0x10,0x00100000);w32(lesson+0x14,0x003800ff);tick();CHECK(state.tutorial_open); // Parent menu width.
    w32(lesson+0x288,4);tick();CHECK(state.tutorial_open && !state.interactive); // Closing (A at 3400).
    w32(lesson+0x288,2);w32(lesson+0x14,0x003000f7);tick();CHECK(!state.tutorial_open); // Shorter: not this window.
    // A tutorial before this visit's card exists shows the original pair, never the held roster.
    state.base.clear();w32(lesson+0x14,0x003800f7);tick();
    CHECK(!state.visible && !state.holding_parent);
    w32(0x021299ec,0);
    // The native help text stays in the lower right of the card. A long line
    // expands left so both its first letter and its last symbol survive.
    std::vector<uint32_t> help(384*216,0);
    lower[10*256+6]=0xcfe7df;lower[10*256+242]=0xffcf6d;
    viewer_ability_cards::draw_help(help,lower.data(),{4,5,246,50},true);
    auto first=std::find(help.begin(),help.end(),0xcfe7df);
    CHECK(first!=help.end() && (first-help.begin())/384>100 && first[236]==0xffcf6d);
}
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
static void item(int id,int cat,std::initializer_list<std::pair<int,int>> stats){
    const uint32_t a=item_table_addr+static_cast<uint32_t>(id*item_size);
    for(int k=0;k<item_size;++k)w8(a+static_cast<uint32_t>(k),0);
    w16(a,static_cast<uint16_t>(cat));
    for(auto s:stats)w8(a+stat_offset[s.first],static_cast<uint8_t>(s.second));
}
// A made-up unit in roster slot 1 (job 3 "Knight", name 12 "Pell"), in the Unit Info menu.
constexpr uint32_t rec=viewer_fitting_room::roster_addr+viewer_fitting_room::unit_record_size;
static void build_ram(){
    for(int i=1;i<=equipment_last;++i)item(i,1+i%0x23,{});
    item(10,2,{{attack,20}});
    item(11,26,{{defense,10},{evasion,4}});
    std::memcpy(&ram[0x00331000],authored_charset,sizeof(authored_charset));
    group(0x02310000,item_name_count,{{10,"Blade"},{11,"Buckler"}});
    group(0x02320000,ability_name_count,{{830,"Riposte"}});
    group(0x02338000,viewer_fitting_room::ability_set_name_count,{{5,"Swordplay"}});
    const uint32_t job=viewer_fitting_room::job_table_addr+3*viewer_fitting_room::job_row_size;
    w16(job+viewer_fitting_room::job_a_ability_set,5);w8(job+viewer_fitting_room::job_move,4);w8(job+viewer_fitting_room::job_jump,2);
    group(0x02328000,job_name_count,{{3,"Knight"}});
    group(0x02330000,viewer_fitting_room::unit_name_count,{{12,"Pell"}});
    w8(rec+0x06,3);w16(rec+0x0C,0x8000|12);w8(rec+0x1A,7);w8(rec+0x1C,55);
    w16(rec+0x34,80);w16(rec+0x36,90);w16(rec+0x38,5);w16(rec+0x3A,20);
    w16(rec+0x3C,100);w16(rec+0x3E,82);w16(rec+0x40,40);w16(rec+0x42,63);
    w16(rec+0x44,10);w16(rec+0x46,11);
    w8(rec+0x09,1);w8(rec+0x1B,42);w16(rec+0x4E,830);
    w32(viewer_fitting_room::unit_ptr_addr,rec);
    w32(viewer_fitting_room::fitting_room_flag_addr,0); // the Unit Info menu
}
static std::vector<uint32_t> screen(uint32_t c){return std::vector<uint32_t>(256*192,c);}
static void put(std::vector<uint32_t>& s,int x,int y,uint32_t c){s[static_cast<size_t>(y)*256+x]=c;}
static void column(int16_t m,int16_t j,int16_t e,int16_t s){
    const int16_t v[4]={m,j,e,s};
    for(int k=0;k<4;++k)w16(viewer_jobs::job_change_addr+2u*k,static_cast<uint16_t>(v[k]));
}
// Pixels of a colour in the stat rows' change column (left half of the page, right of the values).
static int column_pixels(const std::vector<uint32_t>& p,int pw,uint32_t ink){
    int n=0;
    for(int y=viewer_fitting_room::page_columns_y;y<viewer_fitting_room::page_columns_y+viewer_fitting_room::page_columns_h;++y)
        for(int x=pw/4;x<pw/2;++x)n+=p[static_cast<size_t>(y)*pw+x]==ink;
    return n;
}

// Authored RAM and artificial widgets; no private inputs.
static void test_selected_unit_commands(){
    std::fill(ram.begin(),ram.end(),0);
    constexpr uint32_t manager=0x02007000,command=0x02008000,desc=0x02009000;
    constexpr uint32_t party=0x02006000,roster=0x02006010,rows=0x0200a000;
    w32(0x021310a8,7);w32(0x02130fc8+12,party);w32(party,0x02132fc0);
    w32(0x02130fc8+16,roster);w32(roster,0x020ddc10);w32(0x021299ec,manager);
    auto read=[](){return viewer_selected_unit::read({ram.data()});};
    CHECK(!read().visible); // Just browsing a party member.
    w32(manager,desc);w32(desc+4,command);w32(command,desc);
    w32(desc+0x270,0x1066);w32(desc+0x274,desc);w32(desc+0x288,2);
    w16(desc+0x14,252);w16(desc+0x12,4);w32(0x021299f0,command);
    w32(command+0x10,0x0048009c);w32(command+0x14,0x00640064);
    w32(command+0x270,0x616);w16(command+0x68c,0x0505);
    w32(command+0x69c,0x00050003);w32(command+0x6a0,0x00070006);w16(command+0x6a4,8);
    for(int i=0;i<5;++i){
        const auto line=rows+i*0x200;
        w32(command+0x274+i*4,line);w32(line+0x11c,line+0x130);
        w32(line+0x120,command);w16(line+0x124,i==4?0x4210:0x7fff);
    }
    for(int i=0;i<5;++i){
        w8(command+0x68e,static_cast<uint8_t>(i));
        const auto s=read();
        CHECK(s.visible && s.interactive && !s.closing && !s.opening && s.row==i);
        CHECK(s.x==156 && s.y==72 && s.description_ready && !s.enabled[4] && s.enabled[0]);
    }
    w16(command+0x10,256);
    CHECK(read().pre_entry && !read().visible && !read().interactive && !read().description_ready);
    w32(0x021299f0,0);CHECK(!read().pre_entry);w32(0x021299f0,command);
    w16(command+0x10,240);CHECK(!read().pre_entry && read().visible && read().opening);
    w16(command+0x10,156);
    // Generic command help can sit lower than the job description (Set Abilities).
    w16(desc+0x12,16);CHECK(read().description_ready);
    w16(desc+0x12,100);CHECK(!read().description_ready);w16(desc+0x12,4);
    w32(desc+0x288,1);CHECK(!read().description_ready);
    w32(0x021299f0,desc);CHECK(!read().visible); // Another dialog now owns input.
    w32(0x021299f0,command);w32(command+0x270,0x610);w16(command+0x10,220);
    CHECK(read().visible && read().opening && !read().interactive);
    w32(0x021299f0,0);w32(command+0x270,0x606);
    CHECK(read().visible && read().closing && !read().interactive);
    // The selected command remains at rest behind a text-only explanation.
    // This is distinct from a closing menu and must refresh the Help words.
    w16(command+0x10,156);w32(desc+0x270,6);w32(desc+0x288,2);
    w32(desc+0x10,0x00100000);w32(desc+0x14,0x003800ff);
    CHECK(read().passive_help && read().description_ready && !read().interactive);
    viewer_clan::Layout targets;
    auto touch=[&](int x,int y){return viewer_clan::touch(targets,384,216,x,y);};
    viewer_selected_unit::map_help(targets,read());
    {   // The description box (v0.4.3: x 78-265, y 97-160) maps onto the native text box interior.
        const auto& box=viewer_selected_unit::words_box;
        CHECK(touch(box.x+68,box.y+17).x==75 && touch(box.x+68,box.y+17).y==192+40); // Native tutorial tap.
        CHECK(touch(box.x+box.w-4,box.y+40).x>=0); // Empty space inside the description still belongs to it.
        CHECK(touch(box.x-1,box.y+17).x<0 && touch(box.x+20,box.y+box.h).x<0);
    }
    CHECK(touch(22,47).x<0 && touch(203,201).x<0 && touch(346,201).x<0);
    w32(desc+0x288,1);CHECK(!read().passive_help && !read().description_ready);w32(desc+0x288,2);
    w16(command+0x10,220);CHECK(!read().passive_help);
    targets.pieces.clear();viewer_selected_unit::map_help(targets,read());
    CHECK(targets.pieces.empty()); // Closing list slides, no tutorial underneath.
    w16(command+0x10,256);w32(command+0x270,0x600);CHECK(!read().visible);
    w16(command+0x10,156);w32(command+0x270,0x616);w32(0x021299f0,command);
    w32(0x021326d4,3);CHECK(!read().visible);w32(0x021326d4,0);
    w32(0x02132434,1);CHECK(!read().visible);w32(0x02132434,0);
    w32(rows+0x120,desc);CHECK(!read().visible);w32(rows+0x120,command);
    w32(command+4,command);CHECK(!read().visible);w32(command+4,0);
    w32(command+0x69c,0x00050004);CHECK(!read().visible);w32(command+0x69c,0x00050003);
    CHECK(read().visible && read().commands==5);
    // Dispatch > Equip Units: four commands in a 100x84 window at y 88 (main PC, 10905-11002).
    w32(command+0x14,0x00540064);CHECK(!read().visible);          // four-row size, five-row fields
    w16(command+0x68c,0x0404);w16(command+0x6a4,0);CHECK(!read().visible); // still at y 72
    w16(command+0x12,88);w8(command+0x68e,3);
    CHECK(read().visible && read().interactive && read().commands==4 && read().row==3 && read().y==88);
    w8(command+0x68e,4);CHECK(!read().visible);                     // no fifth row
    w8(command+0x68e,0);w16(command+0x10,256);CHECK(read().pre_entry && read().commands==4);
    CHECK(!viewer_selected_unit::read({nullptr}).visible);
    std::fill(ram.begin(),ram.end(),0);
}
// Roster mode (authored pixels only): the field is copied whole from the 16:9
// frame, the game's own 2D pieces stay out, and taps keep their DS point.
static void test_selected_unit_roster(){
    {
        viewer_selected_unit::View v;
        viewer_fitting_room::Tracker t;
        t.active=t.unit_menu=t.unit.ok=t.unit.roster=true;
        t.step=Step::choose_unit;t.fade=0;
        viewer_law::Assets a;
        a.font.chars.push_back(' ');a.font.image.assign(12,0);
        a.page_art.tiles.resize(page_art_tiles*page_art_tile_bytes);
        std::vector<uint32_t> black(342*192);
        IconMemory icons;
        auto tick=[&](int stride){v.update(black.data(),black.data(),black.data(),stride,t,a,icons,ram.data());};
        tick(342);CHECK(v.preparing && !v.visible && !v.interactive && !v.holding_parent);
        tick(256);CHECK(!v.preparing);
        tick(342);t.unit_menu=false;tick(342);CHECK(!v.preparing);
    }
    namespace su=viewer_selected_unit;
    std::fill(ram.begin(),ram.end(),0);
    constexpr uint32_t party=0x02006000,roster=0x02006010;
    w32(0x021310a8,7);w32(0x02130fc8+12,party);w32(party,0x02132fc0);
    w32(0x02130fc8+16,roster);w32(roster,0x020ddc10);
    CHECK(su::roster_idle({ram.data()}));
    w32(0x021299f0,0x02007000);CHECK(!su::roster_idle({ram.data()})); // a dialog owns input
    {   // a focused command window parked wholly off-screen (x 256) blocks nothing
        constexpr uint32_t manager=0x02007100,parked=0x02007200;
        w32(0x021299ec,manager);w32(manager,parked);w32(parked,0);w32(parked+4,0);w16(parked+0x10,256);w16(parked+0x12,88);
        w32(0x021299f0,parked);CHECK(su::roster_idle({ram.data()}));
        w16(parked+0x10,152);CHECK(!su::roster_idle({ram.data()}));
        w32(0x021299ec,0);
    }
    w32(0x021299f0,0);w32(0x021326d4,2);CHECK(!su::roster_idle({ram.data()})); // a child page
    w32(0x021326d4,0);w32(roster,0x020ddc14);CHECK(!su::roster_idle({ram.data()})); // another scene
    // v0.4.3 B + rework: the roster card is the Back target, so none of its panels or pills may cover the formation,
    // its plinths or the selection crystal (measured on the roster screen, rc3740: canvas x 81-289, y 46-178, row by
    // row below), nor the game's portrait (x < 76 from y 116) and HP card (x < 132 from y 164).
    struct Band {int top,bottom,left,right;};
    // Include the crystal above slots 13, 14 and 19 as it bobs (p73 large).
    constexpr Band formation[]={{56,86,125,136},{64,94,141,152},{72,102,93,104},
                                {46,47,189,197},{48,59,186,213},{60,71,179,243},{72,83,155,265},{84,95,148,283},
                                {96,107,116,284},{108,119,84,289},{120,131,81,288},{132,143,81,257},{144,155,105,244},
                                {156,167,129,217},{168,178,153,193}};
    auto clear=[&](viewer_layout::Rect r){
        // a box's shadow reaches one column right and two rows down
        const int x0=r.x,x1=r.x+r.w,y0=r.y,y1=r.y+r.h+1;
        for(const auto& f:formation)if(y0<=f.bottom && y1>=f.top && x0<=f.right && x1>=f.left)return false;
        if(x0<76 && y1>=116)return false;
        if(x0<132 && y1>=164)return false;
        return x0>=0 && y0>=0 && x1<384 && y1<216;
    };
    for(const auto r:{su::roster_header,su::roster_stats,su::roster_gear,su::roster_skills,
                      su::roster_pills.select,su::roster_pills.items,su::roster_pills.back})CHECK(clear(r));
    // The Unit Menu's pills sit inside its box's heading row, right of the heading, and do not overlap.
    const auto inside=[](viewer_layout::Rect r,viewer_layout::Rect box){return r.x>=box.x+60 && r.y>=box.y+2 && r.x+r.w<=box.x+box.w-2 &&
                                                                         r.y+r.h<=su::command_top;};
    CHECK(inside(su::menu_pills.select,su::menu_box) && inside(su::menu_pills.items,su::menu_box) && inside(su::menu_pills.back,su::menu_box));
    CHECK(su::menu_pills.select.x+su::menu_pills.select.w<su::menu_pills.items.x && su::menu_pills.items.x+su::menu_pills.items.w<su::menu_pills.back.x);
    CHECK(su::command_top+2*su::command_h<=su::menu_box.y+su::menu_box.h-2 && su::menu_box.y+su::menu_box.h+2<=su::words_box.y);
    CHECK(su::words_box.y+su::words_box.h+1<164); // above the game's HP card
    CHECK(su::key_at(100,60,su::menu_pills)==DEV_BUTTON_A && su::key_at(230,60,su::menu_pills)==DEV_BUTTON_B &&
          su::key_at(230,205,su::roster_pills)==DEV_BUTTON_B && !su::key_at(230,205,su::menu_pills));
    // The formation's taps reach the same point of the game's screen (DS -> canvas +43,+24 at the 16:9 frame's width),
    // never from a panel.
    constexpr int stride=342;
    viewer_clan::Layout hits;
    su::map_roster(hits,stride);
    CHECK(viewer_clan::touch(hits,384,216,79,115).x<0);
    CHECK(viewer_clan::touch(hits,384,216,80,115).x==37);
    CHECK(viewer_clan::touch(hits,384,216,79,116).x==36);
    for(int row=0;row<4;++row)for(int slot=0;slot<6;++slot){
        const int x=194+(row?1:0)-32*row+16*slot,y=64+16*row+8*slot;
        const auto hit=viewer_clan::touch(hits,384,216,x,y);
        CHECK(hit.x==x-43 && hit.y==192+y-24);
    }
    const auto unit=viewer_clan::touch(hits,384,216,43+150,24+80);
    CHECK(unit.x==150 && unit.y==192+80);
    const auto low=viewer_clan::touch(hits,384,216,43+140,24+145);
    CHECK(low.x==140 && low.y==192+145);
    for(const auto r:{su::roster_header,su::roster_stats,su::roster_gear,su::roster_skills,
                      su::roster_pills.select,su::roster_pills.items,su::roster_pills.back})
        for(int y=r.y;y<r.y+r.h;y+=3)for(int x=r.x;x<r.x+r.w;x+=3)CHECK(viewer_clan::touch(hits,384,216,x,y).x<0);
    CHECK(viewer_clan::touch(hits,384,216,30,150).x<0); // the portrait
    CHECK(viewer_clan::touch(hits,384,216,100,190).x<0); // the HP card
}
int main(){
    test_selected_unit_roster();
    test_selected_unit_commands();
    {
        constexpr int w=256;
        constexpr uint32_t base=0x1882cb,rim=0x1861cb;
        std::vector<uint32_t> src(w*192,base),scratch;
        for(int y=96;y<192;++y){src[y*w+13]=0x08b2b2;src[y*w+14]=src[y*w+255]=rim;}
        CHECK(viewer_ability_list::compose(src.data(),scratch)==src.data());
        for(int i=0;i<8;++i){
            int x=i%2?146:18,y=96+(i/2)*24;
            src[y*w+x]=10+i;src[(y+12)*w+x+5]=20+i;
        }
        auto result=viewer_ability_list::compose(src.data(),scratch);
        CHECK(result!=src.data() && std::equal(src.begin(),src.begin()+96*w,result));
        for(int i=0;i<8;++i){
            CHECK(result[(96+i*12)*w+18]==10u+i && result[(96+i*12)*w+249]==20u+i);
        }
        // Replace the whole page with one partly learned ability. Old mastered rows disappear.
        for(int y=96;y<192;++y)std::fill_n(src.data()+y*w+15,240,base);
        src[96*w+146]=0x1234;src[108*w+175]=0x5678;src[108*w+176]=0x2345;
        result=viewer_ability_list::compose(src.data(),scratch);
        CHECK(result[96*w+18]==0x1234 && result[96*w+248]==0x5678 && result[96*w+249]==0x2345);
        CHECK(result[108*w+18]==base && result[180*w+249]==base);
          src[107*w+175]=0x3456; // Low letter touches the progress band on a short page.
          result=viewer_ability_list::compose(src.data(),scratch);
          CHECK(result!=src.data() && result[107*w+47]==0x3456 && result[108*w+47]==0x5678);
          src[107*w+175]=base;
        // A dimmer copy of the same shaped page keeps its layout through a fade.
        auto dim=src;
        for(auto& px:dim)px=(px>>1)&0x7f7f7fu;
        result=viewer_ability_list::compose(dim.data(),scratch);
        CHECK(result!=dim.data() && result[96*w+18]==dim[96*w+146]);
        src[100*w+142]=0x8765; // A different layout spans the columns.
        CHECK(viewer_ability_list::compose(src.data(),scratch)==src.data());
        src[100*w+142]=base;
        std::fill_n(src.data()+96*w+15,127,11);
        std::fill_n(src.data()+108*w+15,127,22);
        CHECK(viewer_ability_list::compose(src.data(),scratch)==src.data()); // The two runs would collide.
    }
    build_ram();
    auto info=screen(0x00405a);put(info,60,4,0x0082a2);put(info,200,4,0x00598a);put(info,128,20,0x002830);
    const auto scene=screen(0x6d8a5a);

    // The change column: four signed values in the page's order; anything implausible is not used.
    {
        column(-1,0,5,0);
        const viewer_jobs::JobChange c=viewer_jobs::read_job_change(Ram{ram.data()});
        CHECK(c.ok && c.of(move)==-1 && c.of(jump)==0 && c.of(evasion)==5 && c.of(speed)==0 && c.of(attack)==0);
        column(0,1,120,0);
        CHECK(!viewer_jobs::read_job_change(Ram{ram.data()}).ok && viewer_jobs::read_job_change(Ram{ram.data()}).of(evasion)==0);
        CHECK(!viewer_jobs::read_job_change(Ram{nullptr}).ok);
        column(0,0,0,0);
    }

    viewer_fitting_room::Tracker t;
    // The unit's page first (Unit Info > unit): its Evasion from the game's page values.
    w32(viewer_fitting_room::fitting_room_step_addr,0);
    for(int i=0;i<viewer_shop::Tracker::scan_frames+2 && !t.set_names;++i)t.update(info.data(),scene.data(),ram.data());
    CHECK(t.tracking && t.step==Step::choose_unit && !t.evasion_known);
    {
        auto sv=[&](Stat s){return static_cast<uint16_t>(viewer_fitting_room::stat_value(t.unit,s,t.equipment));};
        const uint16_t vals[10]={50,235,sv(attack),sv(defense),sv(magick),sv(resistance),sv(move),sv(jump),static_cast<uint16_t>(4+5),sv(speed)};
        for(int k=0;k<10;++k)w16(0x02240000u+2u*k,vals[k]);
        for(unsigned i=0;i<viewer_fitting_room::Tracker::evasion_retry_frames;++i)t.update(info.data(),scene.data(),ram.data());
        CHECK(t.evasion_known && t.active && t.value(evasion)==9);
    }
    const Layout L=layout(1280,720);
    CHECK(viewer_fitting_room::two_column_page(L.pw,L.ph));
    std::vector<uint32_t> unit_page(static_cast<size_t>(L.pw)*L.ph,0);
    viewer_fitting_room::render(t,unit_page.data(),L.pw,L.ph);
    CHECK(column_pixels(unit_page,L.pw,viewer_fitting_room::c_page_up)==0 && column_pixels(unit_page,L.pw,viewer_fitting_room::c_page_down)==0);

    // Change Jobs: step 3. The game's page values are gone there; the panel stays up from the first
    // frame with the same numbers (same unit, job and equipment), on the highlighted job's own job row.
    for(int k=0;k<10;++k)w16(0x02240000u+2u*k,0);
    w32(viewer_fitting_room::fitting_room_step_addr,viewer_jobs::change_jobs_step);
    column(0,0,0,0);                                   // the unit's own job highlighted: no column
    const uint64_t before=t.version;
    t.update(info.data(),scene.data(),ram.data());
    CHECK(t.tracking && t.active && t.step==Step::change_job && t.version!=before);
    CHECK(t.evasion_known && t.value(evasion)==9 && t.value(move)==4 && t.value(jump)==2);
    CHECK(!viewer_fitting_room::shows_game_page(t));    // Change Jobs: the drawn page
    std::vector<uint32_t> own(static_cast<size_t>(L.pw)*L.ph,0);
    viewer_fitting_room::render(t,own.data(),L.pw,L.ph);
    CHECK(own==unit_page);                             // the same page as the unit's own
    // Another job highlighted (a thief-like column: Jump +1, Evasion +5): cyan changes, values unchanged.
    column(0,1,5,0);
    t.update(info.data(),scene.data(),ram.data());
    CHECK(t.active && t.job_change.ok && t.job_change.of(jump)==1 && t.job_change.of(evasion)==5 && t.value(jump)==2);
    std::vector<uint32_t> thief(static_cast<size_t>(L.pw)*L.ph,0);
    viewer_fitting_room::render(t,thief.data(),L.pw,L.ph);
    const int up=column_pixels(thief,L.pw,viewer_fitting_room::c_page_up);
    CHECK(up>0 && column_pixels(thief,L.pw,viewer_fitting_room::c_page_down)==0);
    // Only the change column differs from the unit's page (nothing else moves).
    for(int y=0;y<L.ph;++y)for(int x=0;x<L.pw;++x){
        const size_t i=static_cast<size_t>(y)*L.pw+x;
        if(thief[i]!=unit_page[i])CHECK(x>=L.pw/4 && x<L.pw/2 && y>=viewer_fitting_room::page_columns_y &&
                                        y<viewer_fitting_room::page_columns_y+viewer_fitting_room::page_columns_h);
    }
    // A mage-like column (Move -1): salmon; the Yes / Cancel question keeps step 3 and its column.
    column(-1,0,0,0);
    t.update(info.data(),scene.data(),ram.data());
    std::vector<uint32_t> mage(static_cast<size_t>(L.pw)*L.ph,0);
    viewer_fitting_room::render(t,mage.data(),L.pw,L.ph);
    CHECK(column_pixels(mage,L.pw,viewer_fitting_room::c_page_down)>0 && column_pixels(mage,L.pw,viewer_fitting_room::c_page_up)==0);
    // Back to the unit menu (step 0): no column, even if the game left values behind.
    column(0,1,5,0);
    w32(viewer_fitting_room::fitting_room_step_addr,0);
    t.update(info.data(),scene.data(),ram.data());
    CHECK(t.step==Step::choose_unit && !t.job_change.ok);
    viewer_fitting_room::render(t,own.data(),L.pw,L.ph);
    CHECK(column_pixels(own,L.pw,viewer_fitting_room::c_page_up)==0);
    // A job change that went through (Yes): another job in the record; its Evasion is not carried over.
    w32(viewer_fitting_room::fitting_room_step_addr,viewer_jobs::change_jobs_step);column(0,0,0,0);
    w8(rec+0x06,4);
    {
        viewer_fitting_room::Tracker u=t;
        u.update(info.data(),scene.data(),ram.data());
        CHECK(u.unit.job==4 && !u.evasion_known);
    }
    w8(rec+0x06,3);
    // Leaving the page (another page on the upper screen) leaves the panel.
    t.update(scene.data(),scene.data(),ram.data());
    t.update(scene.data(),scene.data(),ram.data());
    for(unsigned i=0;i<viewer_fitting_room::Tracker::hold_frames+2;++i)t.update(scene.data(),scene.data(),ram.data());
    CHECK(!t.tracking && !t.active);

    // A job change that went through, as the game shows it: the record changes at once (new job, an
    // item taken off) while the game's page keeps the old unit through the animation; the panel keeps
    // the old unit too, and turns to the new one on the frame the game's page does.
    {
        using PD=viewer_fitting_room::PageDigits;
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
        auto page=[&](const int (&v)[8]){auto s=info;for(int row=0;row<8;++row)draw(s,row,v[row]);return s;};
        const uint32_t job4=viewer_fitting_room::job_table_addr+4*viewer_fitting_room::job_row_size;
        w8(job4+viewer_fitting_room::job_move,3);w8(job4+viewer_fitting_room::job_jump,3);
        // Before: Move 4, Jump 2, Evasion 9, Speed 55, Attack 45, Defense 30, Magick 10, Resistance 15.
        const int before_v[8]={4,2,9,55,45,30,10,15},after_v[8]={3,3,5,55,53,20,10,15}; // after: the page's Attack 53, not the rule's 45
        auto old_page=page(before_v),new_page=page(after_v);
        w8(rec+0x06,3);w16(rec+0x46,11);
        viewer_fitting_room::Tracker j;
        w32(viewer_fitting_room::fitting_room_step_addr,0);column(0,0,0,0);
        const uint16_t vals[10]={50,235,45,30,10,15,4,2,9,55};
        for(int k=0;k<10;++k)w16(0x02240000u+2u*k,vals[k]);
        for(unsigned i=0;i<viewer_fitting_room::Tracker::evasion_retry_frames+viewer_shop::Tracker::scan_frames+8;++i)
            j.update(old_page.data(),scene.data(),ram.data());
        CHECK(j.active && j.evasion_known && j.value(evasion)==9);
        for(int k=0;k<10;++k)w16(0x02240000u+2u*k,0);
        w32(viewer_fitting_room::fitting_room_step_addr,viewer_jobs::change_jobs_step);column(0,1,5,0);
        for(int i=0;i<6;++i)j.update(old_page.data(),scene.data(),ram.data());
        CHECK(j.active && j.step==Step::change_job && j.value(evasion)==9 && j.job_change.of(jump)==1);
        std::vector<uint32_t> held_before(static_cast<size_t>(L.pw)*L.ph,0),held(held_before);
        viewer_fitting_room::render(j,held_before.data(),L.pw,L.ph);
        // Yes: job 4, the shield taken off; the game's page is still the old one (with its column).
        w8(rec+0x06,4);w16(rec+0x46,0);
        for(int i=0;i<150;++i){
            j.update(old_page.data(),scene.data(),ram.data());
            CHECK(j.active && j.unit.job==3 && j.value(defense)==30 && j.value(evasion)==9);
        }
        viewer_fitting_room::render(j,held.data(),L.pw,L.ph);
        CHECK(held==held_before);
        auto resumed=j;
        w32(0x021310a8,1);menu_widget(0,0x0213c79c,7,true,13,1);
        resumed.update(old_page.data(),scene.data(),ram.data());
        CHECK(resumed.unit.job==3); // The old values are still explicitly visible.
        resumed.update(info.data(),scene.data(),ram.data());
        CHECK(resumed.menu_state.page==viewer_jobs::UnitMenuPage::jobs && resumed.unit.job==4);
        w32(0x021310a8,0);
        // The list returns: the game redraws its page for the new unit (no column): so does the panel,
        // on that frame, with every row known (Evasion and Attack read from the game's new page).
        column(0,0,0,0);
        j.update(new_page.data(),scene.data(),ram.data());
        CHECK(j.active && j.unit.job==4 && j.value(move)==3 && j.value(jump)==3 && j.value(defense)==20 && j.value(evasion)==5);
        CHECK(j.page_attack && j.value(attack)==53 && viewer_fitting_room::stat_value(j.unit,attack,j.equipment)==45); // the game's number wins
        CHECK(!j.equipment[1].ok);
        w8(rec+0x06,3);w16(rec+0x46,11);
        w8(job4+viewer_fitting_room::job_move,0);w8(job4+viewer_fitting_room::job_jump,0);
    }

    // Fitting room (candidate 5, Moorabella route fs-b): the unit's Evasion was read from the game's drawn
    // unit page (no page-values block in RAM); the slot step's page shows no stat digits. The reading is
    // kept for the same unit, so the panel stays up (before: it fell back to the side-by-side view after
    // pending_frames updates). A different unit is read afresh.
    {
        using PD=viewer_fitting_room::PageDigits;
        auto shape=[](int d,int y){return static_cast<uint8_t>(((d*37+y*11+5)%113)|1);};
        auto draw=[&](std::vector<uint32_t>& s,int row,int v){
            for(int c=0;c<PD::cells;++c)for(int y=0;y<PD::glyph_h;++y)for(int x=0;x<PD::cell_w;++x)
                put(s,PD::cell_right-PD::cell_w*(c+1)+1+x,PD::row_y[row]+y,0x00405a);
            int c=0;do{const int d=v%10;
                for(int y=0;y<PD::glyph_h;++y)for(int x=0;x<PD::cell_w;++x)
                    if(shape(d,y)>>x&1)put(s,PD::cell_right-PD::cell_w*(c+1)+1+x,PD::row_y[row]+y,PD::ink);
                v/=10;++c;}while(v);
        };
        w8(rec+0x06,3);w16(rec+0x46,11);column(0,0,0,0);
        for(int k=0;k<10;++k)w16(0x02240000u+2u*k,0);           // no page-values block anywhere
        w32(viewer_fitting_room::fitting_room_flag_addr,1);       // the shop's fitting room
        viewer_fitting_room::Tracker f;
        auto sv=[&](Stat st){return viewer_fitting_room::stat_value(f.unit,st,f.equipment);};
        w32(viewer_fitting_room::fitting_room_step_addr,0);
        f.update(info.data(),scene.data(),ram.data());
        // The unit page with digits: Evasion 5 (the record rule gives 4 from the Buckler), Attack as the rule.
        auto digit_page=info;const int v[8]={sv(move),sv(jump),5,sv(speed),sv(attack),sv(defense),sv(magick),sv(resistance)};
        for(int row=0;row<8;++row)draw(digit_page,row,v[row]);
        for(int i=0;i<viewer_shop::Tracker::scan_frames+10;++i)f.update(digit_page.data(),scene.data(),ram.data());
        if(f.digits.read(digit_page.data(),2)==5){        // the authored digits of these values were learnable
            CHECK(f.active && !f.evasion_known && f.value(evasion)==5);
            CHECK(!viewer_fitting_room::shows_game_page(f)); // the unit page: drawn
            // The slot step: an info page without digits, a hovered equipped item.
            w32(viewer_fitting_room::fitting_room_step_addr,2);w32(selected_item_addr,10);
            for(unsigned i=0;i<viewer_fitting_room::Tracker::pending_frames*3;++i){
                f.update(info.data(),scene.data(),ram.data());
                CHECK(f.active && f.step==Step::choose_slot && f.value(evasion)==5);
                CHECK(viewer_fitting_room::shows_game_page(f)); // the game's item page (AP progress) in the panel's place
            }
            // Trying an item: the same unit, still known.
            w32(viewer_fitting_room::fitting_room_step_addr,1);w32(selected_item_addr,11);
            for(int i=0;i<5;++i)f.update(info.data(),scene.data(),ram.data());
            CHECK(f.active && f.step==Step::try_item && f.value(evasion)==5);
            CHECK(!viewer_fitting_room::shows_game_page(f)); // try-on: the drawn page with the change column
            // Another job (a different unit state): not carried over.
            w8(rec+0x06,4);w32(viewer_fitting_room::fitting_room_step_addr,2);
            f.update(info.data(),scene.data(),ram.data());
            CHECK(f.value(evasion)<0);
            w8(rec+0x06,3);
        }else CHECK(false); // the test's authored digits must be readable
        w32(viewer_fitting_room::fitting_room_flag_addr,0);w32(viewer_fitting_room::fitting_room_step_addr,0);
    }

    // The empty-slot disc (owner, 2026-12-01): the game's blue sprite on the blue Unit Info page; on the brown
    // shop / fitting-room page the same sprite in the brown panel's own ramp, no blue.
    {
        std::vector<uint8_t> tiles(static_cast<size_t>(page_art_tiles*page_art_tile_bytes),0x21),pals(page_art_palettes*32u,0);
        for(int p=0;p<page_art_palettes;++p){pals[static_cast<size_t>(p*32+2)]=0x1f;pals[static_cast<size_t>(p*32+4)]=0x1f;} // colours 1, 2 red
        const int disc=sprite_empty_slot.pal;                                         // the disc's palette: two blues
        pals[static_cast<size_t>(disc*32+2)]=0x00;pals[static_cast<size_t>(disc*32+3)]=0x7c; // colour 1: blue
        pals[static_cast<size_t>(disc*32+4)]=0x00;pals[static_cast<size_t>(disc*32+5)]=0x40; // colour 2: dark blue
        PageArt art;CHECK(art.set(tiles.data(),tiles.size(),pals.data(),pals.size()));
        w8(rec+0x06,3);w16(rec+0x46,11);column(0,0,0,0);
        w32(viewer_fitting_room::fitting_room_step_addr,0);
        const uint16_t vals[10]={50,235,45,30,10,15,4,2,9,55};
        for(int k=0;k<10;++k)w16(0x02240000u+2u*k,vals[k]);
        auto blue=[](uint32_t v){return (v&255u)>=0x40 && ((v>>16)&255u)<0x20 && ((v>>8)&255u)<0x20;};
        for(int menu=0;menu<2;++menu){
            w32(viewer_fitting_room::fitting_room_flag_addr,menu?0u:1u);           // 0 = Unit Info menu (blue), 1 = fitting room (brown)
            viewer_fitting_room::Tracker d;
            for(unsigned i=0;i<viewer_fitting_room::Tracker::evasion_retry_frames+viewer_shop::Tracker::scan_frames+4;++i)d.update(info.data(),scene.data(),ram.data());
            CHECK(d.active && d.unit_menu==(menu==1) && !d.equipment[2].ok);       // three empty slots
            std::vector<uint32_t> px(static_cast<size_t>(L.pw)*L.ph,0);
            viewer_fitting_room::render(d,px.data(),L.pw,L.ph,nullptr,nullptr,&art);
            int b=0,dark=0,light=0;
            for(uint32_t v:px){b+=blue(v);dark+=v==viewer_fitting_room::c_slot_dark;light+=v==viewer_fitting_room::c_slot_light;}
            if(menu)CHECK(b>0);                                  // the Unit Info page keeps the game's blue disc
            else CHECK(b==0 && dark>=3*16*16/2 && light>0);       // brown: the darker shade and the lighter one, no blue
        }
        for(int k=0;k<10;++k)w16(0x02240000u+2u*k,0);
        w32(viewer_fitting_room::fitting_room_flag_addr,0);
    }

    // Set Abilities (moor-g capture 20392..20460): the unit page, a blank page between, then the game's
    // CATEGORY page. With the drawn page up, the layout stays: the game's page is shown in the panel's place
    // (no A tab: the game's lower screen as it is); back on the unit page the drawn page returns.
    {
        auto abil=info;put(abil,223,55,0x101008);put(abil,247,56,0x101008);put(abil,24,75,0x182038);
        put(abil,52,75,0x08b2b2);put(abil,75,77,0x08b2b2);put(abil,29,98,0x182038);
        w8(rec+0x06,3);w16(rec+0x46,11);column(0,0,0,0);
        w32(viewer_fitting_room::fitting_room_flag_addr,0);w32(viewer_fitting_room::fitting_room_step_addr,0);
        const uint16_t vals[10]={50,235,45,30,10,15,4,2,9,55};
        for(int k=0;k<10;++k)w16(0x02240000u+2u*k,vals[k]);
        viewer_fitting_room::Tracker a;
        for(unsigned i=0;i<viewer_fitting_room::Tracker::evasion_retry_frames+viewer_shop::Tracker::scan_frames+4;++i)a.update(info.data(),scene.data(),ram.data());
        CHECK(a.active && !viewer_fitting_room::shows_game_page(a));
        test_job_widget();
        test_ability_handover();
        using viewer_jobs::UnitMenuPage;
        w32(0x021310a8,1);
        menu_widget(0,0x021367e4,0x11f,false,4,1);
        a.update(info.data(),scene.data(),ram.data());CHECK(!a.set_abilities); // Allocated before native entry.
        for(int row=0;row<4;++row){
            menu_widget(0,0x021367e4,7,true,4,row);
            a.update(info.data(),scene.data(),ram.data()); // No category-arrow pixels on most of these pages.
            CHECK(a.active && a.set_abilities && a.menu_state.page==UnitMenuPage::ability_slots && a.menu_state.row==row);
        }
        menu_widget(0,0x021367e4,3,false,4,1);menu_widget(1,0x0213b864,7,true,3,2);w32(0x021310a8,2);
        a.update(info.data(),scene.data(),ram.data());
        CHECK(a.set_abilities && a.menu_state.page==UnitMenuPage::ability_choices && a.menu_state.row==2);
        // During Back, neither list has focus. The original upper screen
        // still shows the ability and must keep animating until the parent changes.
        menu_widget(1,0x0213b864,3,false,3,2);
        for(unsigned i=2;i<6;++i)menu_widget(i,0x020deb14,3,false,1,0);
        const uint32_t footer=sample_widget+5*0x200;
        w32(footer+0x20,0x001000c8);w32(footer+0x7c,0x20);w32(0x021310a8,6);
        a.update(info.data(),scene.data(),ram.data());
        CHECK(a.set_abilities && a.menu_state.page==UnitMenuPage::ability_transition && a.menu_state.row==-1);
        CHECK(viewer_jobs::read_unit_menu(Ram{ram.data()},0).page==UnitMenuPage::unknown);
        w32(footer+0x7c,0x23);a.update(info.data(),scene.data(),ram.data());CHECK(!a.set_abilities);
        w32(0x021310a8,1);a.update(info.data(),scene.data(),ram.data());CHECK(!a.set_abilities); // Child closed, parent remains allocated.
        menu_widget(0,0x021367e4,7,true,4,3);w32(viewer_fitting_room::fitting_room_flag_addr,1);
        a.update(info.data(),scene.data(),ram.data());CHECK(!a.set_abilities); // Merchant negative.
        w32(0x021310a8,0);w32(viewer_fitting_room::fitting_room_flag_addr,0);
        for(int k=0;k<10;++k)w16(0x02240000u+2u*k,0);               // the game drops its page values meanwhile
        for(int i=0;i<200;++i){
            a.update(abil.data(),scene.data(),ram.data());
            CHECK(a.active && a.set_abilities && viewer_fitting_room::shows_game_page(a));
        }
        a.update(info.data(),scene.data(),ram.data());               // back on the unit page
        CHECK(a.active && !a.set_abilities && !viewer_fitting_room::shows_game_page(a) && a.value(evasion)==9);
        // Another unit while the ability page shows: not this panel's unit, the info layout takes it.
        a.update(abil.data(),scene.data(),ram.data());CHECK(a.set_abilities);
        w32(viewer_fitting_room::unit_ptr_addr,viewer_fitting_room::roster_addr);
        a.update(abil.data(),scene.data(),ram.data());CHECK(!a.tracking && !a.active && !a.set_abilities);
        w32(viewer_fitting_room::unit_ptr_addr,rec);
        // With no drawn page yet, the ability page leaves it to the info layout (as before).
        viewer_fitting_room::Tracker n;n.update(abil.data(),scene.data(),ram.data());CHECK(!n.tracking && !viewer_fitting_room::shows_game_page(n));
    }

    // Touch: in the merchant layout the whole lower screen (the JOBS list, Yes / Cancel, (Y) Help)
    // is the play screen at the left, so a click reaches the DS touch point under it.
    for(const auto& wh:{std::pair<int,int>{1280,720},{1920,1080},{1616,909}}){
        const Layout M=layout(wh.first,wh.second);
        viewer_layout::Plan p;p.main=M.main;
        auto at=[&](int dx,int dy){ // window point at the centre of DS lower-screen pixel (dx, dy)
            return viewer_layout::to_stacked(p,M.main.x+(2*dx+1)*M.main.w/(2*256),M.main.y+(2*dy+1)*M.main.h/(2*192));};
        for(const auto& ds:{std::pair<int,int>{120,61},{200,125},{150,173},{20,20},{255,191},{0,0}}){
            const viewer_layout::Point q=at(ds.first,ds.second);
            CHECK(q.x==ds.first && q.y==viewer_layout::screen_h+ds.second);
        }
        CHECK(viewer_layout::to_stacked(p,M.panel.x+M.panel.w/2,M.panel.y+M.panel.h/2).x<0); // the drawn page is not a touch area
        CHECK(in_panel(M,M.panel.x+1,M.panel.y+1) && !in_panel(M,M.main.x+1,M.main.y+1));
    }
    std::puts("dev_window_jobs: PASS");
    return 0;
}
