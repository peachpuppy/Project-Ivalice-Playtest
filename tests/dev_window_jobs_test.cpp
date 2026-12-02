// Change Jobs in the 16:9 window: the step, the change column, the drawn page and touch.
// Authored data only (a made-up RAM image and screens); no game data.
#include "dev_window_fitting.hpp"
#include "dev_window_jobs.hpp"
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

int main(){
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
        CHECK(std::strcmp(viewer_fitting_room::a_tab_label(t),"Select")==0);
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
    CHECK(viewer_fitting_room::a_tab_label(t)[0]==0);  // the game's lower screen stays as it is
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
        for(int k=0;k<10;++k)w16(0x02240000u+2u*k,0);               // the game drops its page values meanwhile
        for(int i=0;i<200;++i){
            a.update(abil.data(),scene.data(),ram.data());
            CHECK(a.active && a.set_abilities && viewer_fitting_room::shows_game_page(a) && viewer_fitting_room::a_tab_label(a)[0]==0);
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
