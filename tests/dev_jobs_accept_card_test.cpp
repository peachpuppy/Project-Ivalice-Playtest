// v0.4.3: the Change Jobs accept card (runtime/dev_jobs_accept_card.hpp, via dev_jobs_cards.hpp).
// Authored data only: a made-up RAM image, a made-up font and a made-up 16:9 frame; no game data.
#include "dev_battle_unit_info.hpp"
#include "open_parts_fixture.hpp"
#include "dev_jobs_cards.hpp"
#include "dev_selected_unit_view.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"jobs accept check failed at %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace viewer_shop;
namespace accept=viewer_jobs_cards::accept;
using UnitTracker=viewer_fitting_room::Tracker;

static std::vector<uint8_t> ram(ram_size,0);
static void w8(uint32_t a,uint8_t v){ram[a-ram_base]=v;}
static void w16(uint32_t a,uint16_t v){w8(a,v&255);w8(a+1,v>>8);}
static uint32_t r32(uint32_t a){return viewer_shop::Ram{ram.data()}.u32(a);}
static void w32(uint32_t a,uint32_t v){w16(a,v&0xffff);w16(a+2,v>>16);}
// The game's list of jobs among its open parts: its state and, while it moves, how far it is in.
constexpr uint32_t list_stands = 7;
constexpr uint32_t list_moves = 0x107;
constexpr uint32_t list_is_away = 3;
static void put_job_list(uint32_t state, uint16_t way) {
    constexpr uint32_t object = 0x02038000;
    constexpr uint32_t place_in_list = 0x02130fc8 + 4 * 20;
    w32(place_in_list, object);
    w32(object, viewer_jobs_list::list_kind);
    w32(object + 0x78, state);
    w16(object + 0x60, way);
}
template<size_t N>static void copy(char (&out)[N],const char* s){std::snprintf(out,N,"%s",s);}
static void copy(std::array<char,name_cap>& out,const char* s){std::snprintf(out.data(),out.size(),"%s",s);}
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
constexpr uint32_t items_at=0x02310000,abilities_at=0x02320000,jobs_at=0x02328000,units_at=0x02330000,
                   sets_at=0x02338000,charset_at=0x02331000;
constexpr uint32_t rec=viewer_fitting_room::roster_addr+viewer_fitting_room::unit_record_size;
static void job_row(int job,int set,int move,int jump){
    const uint32_t row=viewer_fitting_room::job_table_addr+static_cast<uint32_t>(job)*viewer_fitting_room::job_row_size;
    w16(row+viewer_fitting_room::job_a_ability_set,static_cast<uint16_t>(set));
    w8(row+viewer_fitting_room::job_move,static_cast<uint8_t>(move));w8(row+viewer_fitting_room::job_jump,static_cast<uint8_t>(jump));
}
// A made-up unit "Pell" (job 3 "Knight"): sword 10, shield 11, cap 12, mail 13, ring 14 (every slot filled).
static void build_ram(){
    for(int i=1;i<=equipment_last;++i)item(i,0x1d,{});
    item(10,2,{{attack,20}});
    item(11,26,{{defense,10},{evasion,4}});
    item(12,0x1c,{{defense,2},{resistance,3}});
    item(13,0x1e,{{defense,12}});
    item(14,0x22,{{speed,1}});
    item(15,1,{{attack,9}});
    w8(charset_at,'A');
    group(items_at,item_name_count,{{10,"Blade"},{11,"Buckler"},{12,"Cap"},{13,"Mail"},{14,"Ring"},{15,"Knife"},
                                    {16,"Extraordinarily Long Name"}});
    group(abilities_at,ability_name_count,{{830,"Riposte"},{831,"Shieldbearer"}});
    group(sets_at,viewer_fitting_room::ability_set_name_count,{{5,"Swordplay"},{6,"Thievery"},{7,"Items"}});
    group(jobs_at,job_name_count,{{3,"Knight"},{4,"Thief"}});
    group(units_at,viewer_fitting_room::unit_name_count,{{12,"Pell"}});
    job_row(3,5,4,2);job_row(4,6,4,3);
    w8(rec+0x06,3);w16(rec+0x0C,0x8000|12);w8(rec+0x1A,7);w8(rec+0x1C,55);
    w16(rec+0x34,80);w16(rec+0x36,90);w16(rec+0x38,5);w16(rec+0x3A,20);
    w16(rec+0x3C,100);w16(rec+0x3E,82);w16(rec+0x40,40);w16(rec+0x42,63);
    for(int k=0;k<5;++k)w16(rec+0x44+2u*k,static_cast<uint16_t>(10+k));
    w8(rec+0x0F,7);w8(rec+0x09,1);w8(rec+0x1B,42);w16(rec+0x4E,830);w16(rec+0x50,831);
}
// The Tracker as it stands on Change Jobs for that unit (its values exact).
static UnitTracker tracker(){
    UnitTracker t;
    const Ram r{ram.data()};
    t.active=t.tracking=t.unit_menu=true;t.step=viewer_fitting_room::Step::change_job;
    t.unit=viewer_fitting_room::read_unit(r,rec);
    CHECK(t.unit.ok && t.unit.job==3);
    t.text.charset=charset_at;t.text.item_names=items_at;t.text.ability_names=abilities_at;t.text.job_names=jobs_at;
    t.unit_names=units_at;t.set_names=sets_at;
    for(int g=0;g<5;++g){
        t.equipment[static_cast<size_t>(g)]=read_item(r,t.unit.equipment[static_cast<size_t>(g)]);
        decode(r,charset_at,items_at,t.unit.equipment[static_cast<size_t>(g)],t.equipment[static_cast<size_t>(g)].name,name_cap);
    }
    copy(t.name,"Pell");copy(t.job_name,"Knight");
    copy(t.ability_line[0],"Swordplay");copy(t.ability_line[1],"Items");
    copy(t.ability_line[2],"Riposte");copy(t.ability_line[3],"Shieldbearer");
    t.evasion_known=true;t.unit.evasion_base=3; // the page's Evasion: 3 + the Buckler's 4 = 7
    return t;
}
// A made-up font: every printable character is a 3x8 ink block, 4 pixels apart.
static void font(viewer_law::Assets& a){
    auto& f=a.font;
    f.chars.clear();f.width.clear();f.image.clear();
    const unsigned count=95;
    f.image.resize(2+4*count);f.image[0]=count&255;f.image[1]=0;
    for(unsigned i=0;i<count;++i){
        f.chars.push_back(32+i);f.width.push_back(i==0?3:4);
        const unsigned o=static_cast<unsigned>(f.image.size());
        f.image[2+4*i]=o&255;f.image[3+4*i]=(o>>8)&255;f.image[4+4*i]=(o>>16)&255;f.image[5+4*i]=0;
        f.image.push_back(4+4*8);f.image.push_back(4<<4);f.image.push_back(0);f.image.push_back(0);
        for(int row=0;row<8;++row){const uint32_t v=i==0?0u:0x3fu;for(int k=0;k<4;++k)f.image.push_back(static_cast<uint8_t>(v>>(8*k)));}
    }
    a.page_art.tiles.assign(page_art_tiles*page_art_tile_bytes,0);
}
// A made-up 16:9 lower frame: a floor that repeats every 32 columns and 16 rows, a roster block and a beam.
constexpr int frame_w=342;
static uint32_t floor_at(int x,int y){return ((x%32)<16)!=((y%16)<8)?0xc7be86u:0xa6a271u;}
static std::vector<uint32_t> frame(){
    std::vector<uint32_t> f(static_cast<size_t>(frame_w)*192);
    for(int y=0;y<192;++y)for(int x=0;x<frame_w;++x)f[static_cast<size_t>(y)*frame_w+x]=floor_at(x,y);
    for(int y=100;y<192;++y)for(int x=0;x<266;++x)if(x+y>220)f[static_cast<size_t>(y)*frame_w+x]=0x5a2828; // plinths
    for(int y=27;y<130;++y)for(int x=152;x<186;++x)f[static_cast<size_t>(y)*frame_w+x]=0xaaf0ff;              // the beam
    return f;
}
static bool inside(int x,int y,viewer_layout::Rect r){return x>=r.x && x<=r.x+r.w && y>=r.y && y<=r.y+r.h+1;} // + the box shadow

// The rows of the five slots and of the four ability tags, as the page places them.
static int slot_y(int i){return viewer_jobs_cards::unit_page::slot_at(accept::gear_box,i,5,1).y;}
static int skill_y(int i){return viewer_jobs_cards::unit_page::slot_at(accept::skills_box,i,4,1).y;}
constexpr int roster_right=235; // the first column beside the units, plinths and the beam: nothing is drawn before it

static void test_scene(){
    const auto f=frame();
    viewer_shop_cards::Canvas c;
    accept::scene(c,f.data(),frame_w);
    CHECK(c.size()==static_cast<size_t>(viewer_jobs_cards::width)*viewer_jobs_cards::height);
    // The frame sits at the canvas's left edge, its last row on the canvas's last (owner, Dec 12: no cutoffs, no fake
    // backgrounds): frame (x, y) on canvas (x, y + 24), whole; where it does not reach, plain black, never a floor.
    const int dx=viewer_jobs::roster_x;
    CHECK(dx==0 && viewer_jobs::roster_y==24);
    for(int y=0;y<216;++y)for(int x=0;x<384;++x){
        const int sx=x-dx,sy=y-viewer_jobs::roster_y;
        const uint32_t want=sx>=0 && sx<frame_w && sy>=0?f[static_cast<size_t>(sy)*frame_w+sx]:viewer_jobs::outside_frame;
        CHECK(c[static_cast<size_t>(y)*384+x]==want);
    }
    // Floor is found by its pattern place and row colour: a long flat run (plinths, a nameplate) is never floor.
    const auto model=viewer_jobs::floor_of(f.data(),frame_w);
    const auto is_floor = [](const viewer_jobs::Floor& floor, const std::vector<uint32_t>& frame, int x, int y) {
        const auto& row_colour = floor.at(x, y) ? floor.row_light : floor.row_dark;
        return (frame[static_cast<size_t>(y) * frame_w + x] & 0xffffffu) == row_colour[static_cast<size_t>(y)];
    };
    for(int y=0;y<192;++y)for(int x=0;x<frame_w;++x)
        CHECK(is_floor(model,f,x,y)==(f[static_cast<size_t>(y)*frame_w+x]==floor_at(x,y)));
    // The whole scene (floor included) is the roster layer the hand-off dissolve never fades.
    std::vector<uint32_t> marked,c2;
    accept::scene(c2,f.data(),frame_w,&marked);
    CHECK(c2==c && marked.size()==c2.size());
    for(size_t i=0;i<c2.size();++i)CHECK(marked[i]==(0xff000000u|c2[i]));
    // The real floor slips one pattern row at frame row 96 (native frames 21090, 21250), and a game window may cover
    // the left margin with its own colours, even in the floor's pattern (jobsback: the JOBS list's blue). The model
    // follows the slip and never takes the window's colours.
    std::vector<uint32_t> g(f.size());
    auto real=[](int x,int y){return floor_at(x,y>=96?y+1:y);};
    for(int y=0;y<192;++y)for(int x=0;x<frame_w;++x)g[static_cast<size_t>(y)*frame_w+x]=real(x,y);
    for(int y=40;y<150;++y)for(int x=0;x<200;++x)
        g[static_cast<size_t>(y)*frame_w+x]=x<120?(((x%32)<16)!=((y%16)<8)?0x55c7d7u:0x2486a6u):0x2486a6u;
    const auto slipped=viewer_jobs::floor_of(g.data(),frame_w);
    for(int y=0;y<192;++y){
        CHECK(slipped.row_light[static_cast<size_t>(y)]==0xc7be86u && slipped.row_dark[static_cast<size_t>(y)]==0xa6a271u);
        for(int x=0;x<frame_w;++x)
            CHECK(is_floor(slipped,g,x,y)==(g[static_cast<size_t>(y)*frame_w+x]==real(x,y)));
    }
}

static void test_sheets(){
    build_ram();
    const Ram r{ram.data()};
    UnitTracker t=tracker();
    t.job_change.ok=true;t.job_change.d={0,1,5,0}; // the page's change column for the highlighted Thief
    // The unit as the game's page shows it: every value exact, the change column beside the upper row.
    auto before=accept::from_tracker(t,nullptr);
    CHECK(before.ok && before.job=="Knight" && before.name=="Pell" && before.race==t.unit.race);
    const int want_before[8]={4,2,7,55+1,25+20,20+10+2+12,10,15+3};
    for(int i=0;i<8;++i)CHECK(before.stat[static_cast<size_t>(i)]==want_before[i]);
    const int want_change[8]={0,1,5,0,0,0,0,0};
    for(int i=0;i<8;++i)CHECK(before.change[static_cast<size_t>(i)]==want_change[i]);
    for(int g=0;g<5;++g)CHECK(before.item[static_cast<size_t>(g)]==10+g);
    CHECK(before.ability[0]=="Swordplay" && before.ability[3]=="Shieldbearer");
    // The game rewrites the record mid-beam, but its page still shows the Knight: so does the card.
    w8(rec+0x06,4);w16(rec+0x44,0);w16(rec+0x46,0);w16(rec+0x4A,0);
    auto during=accept::from_tracker(t,nullptr);
    CHECK(during.job=="Knight" && during.item[0]==10 && during.stat[4]==45);
    // The page draws its change column one frame after memory clears it: a row still drawn keeps its value.
    {
        std::vector<uint32_t> page(256*192,0x00405a);
        page[60]=0x0082a2;page[4*256+200]=0x00598a;page[20*256+128]=0x002830; // the Unit Info page
        page[(viewer_fitting_room::PageDigits::row_y[1]+3)*256+100]=0x28d3e3;        // Jump's "+1" still drawn
        const std::array<int,8> shown{0,1,5,0,0,0,0,0};
        UnitTracker cleared=t;cleared.job_change.d={0,0,0,0};
        CHECK(accept::page_change_ink(page.data(),1) && !accept::page_change_ink(page.data(),2));
        const auto lag=accept::from_tracker(cleared,page.data(),&shown);
        CHECK(lag.page && lag.change[1]==1 && lag.change[2]==0 && lag.change[0]==0);
        CHECK(accept::from_tracker(cleared,page.data(),nullptr).change[1]==0);
        CHECK(accept::from_tracker(cleared,nullptr,&shown).change[1]==0); // no page, nothing kept
    }
    // Outside Change Jobs there is no change column.
    t.step=viewer_fitting_room::Step::choose_unit;
    for(int v:accept::from_tracker(t,nullptr).change)CHECK(v==0);
    (void)r;
}

static void test_draw(){
    build_ram();
    viewer_law::Assets assets;font(assets);
    const viewer_clan::DrawData d{&assets};
    const IconMemory icons;
    const auto f=frame();
    viewer_shop_cards::Canvas scene,c;
    accept::scene(scene,f.data(),frame_w);
    UnitTracker t=tracker();
    auto sheet=accept::from_tracker(t,nullptr);
    // Every slot filled (five items, four abilities): it fits and is drawn.
    CHECK(accept::draw(c,d,sheet,nullptr,f.data(),frame_w,icons));
    auto changed=[&](int x,int y){return c[static_cast<size_t>(y)*384+x]!=scene[static_cast<size_t>(y)*384+x];};
    int band=0,column=0;
    for(int y=0;y<216;++y)for(int x=0;x<384;++x){
        if(!changed(x,y))continue;
        // Only the band and the column change the picture; the roster (x 0-265 below the band) and
        // the beam are untouched, and a margin is kept at every edge.
        const bool in_band=inside(x,y,accept::band_box),
                   in_column=inside(x,y,accept::grown(accept::vitals_box)) || inside(x,y,accept::grown(accept::gear_box)) || inside(x,y,accept::grown(accept::skills_box));
        CHECK(in_band || in_column);
        CHECK(x>=3 && x<=383 && y>=3 && y<=214);
        band+=in_band;column+=in_column;
        CHECK(!(x<roster_right && y>=49));
    }
    CHECK(band>2000 && column>2000);
    for(int y=27+24;y<130+24;++y)for(int x=152;x<186;++x)CHECK(!changed(x,y)); // the whole beam
    // Each filled slot and ability row carries its name (ink right of the icon / tag).
    auto ink_in=[&](int x0,int y0,int x1,int y1){
        for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x)if(c[static_cast<size_t>(y)*384+x]==0xcfe7df)return true;
        return false;
    };
    for(int g=0;g<5;++g)CHECK(ink_in(accept::name_x,slot_y(g),accept::name_end,slot_y(g)+14));
    for(int i=0;i<4;++i)CHECK(ink_in(accept::name_x,skill_y(i),accept::name_end,skill_y(i)+14));
    // Rows: slots and tags 16 apart inside their boxes (a 16-row icon or tag never covers the next one).
    CHECK(slot_y(0)>=accept::gear_box.y+10 && slot_y(4)+16<=accept::gear_box.y+accept::gear_box.h-2);
    CHECK(skill_y(0)>=accept::skills_box.y+10 && skill_y(3)+16<=accept::skills_box.y+accept::skills_box.h-2);
    CHECK(accept::vitals_box.y+accept::vitals_box.h<=accept::gear_box.y && accept::gear_box.y+accept::gear_box.h<=accept::skills_box.y); // rims never overlap
    CHECK(accept::skills_box.y+accept::skills_box.h+1<=214); // its shadow; a margin row remains
    // Nothing is drawn past a name's end column.
    for(int y=0;y<216;++y)for(int x=accept::name_end+1;x<384;++x)CHECK(c[static_cast<size_t>(y)*384+x]!=0xcfe7df);
    // The change column (Jump +1, Evasion +5) is drawn in the page's colours right of the values.
    auto colour_in=[&](uint32_t ink,int x0,int y0,int x1,int y1){
        for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x)if(c[static_cast<size_t>(y)*384+x]==ink)return true;
        return false;
    };
    t.job_change.ok=true;t.job_change.d={0,1,5,0};
    sheet=accept::from_tracker(t,nullptr);
    CHECK(accept::draw(c,d,sheet,nullptr,f.data(),frame_w,icons));
    const auto col=accept::columns(d,sheet);
    CHECK(col.ok && col.x[0]==accept::band_left);
    CHECK(!colour_in(0x28d3e3,col.value[0],19,col.x[1],31));                 // Move: no change drawn
    CHECK(colour_in(0x28d3e3,col.value[1],19,col.x[2],31));                  // Jump +1
    CHECK(colour_in(0x28d3e3,col.value[2],19,col.x[3],31));                  // Evasion +5
    for(int k=0;k<4;++k)CHECK(colour_in(0x61fbfb,col.value[static_cast<size_t>(k)]-12,31,col.value[static_cast<size_t>(k)]+1,43)); // lower-row values
    CHECK(col.x[3]+1<accept::band_right && col.value[3]<accept::band_right);
    // A removed item leaves the slot empty (no name).
    auto slot_ink=[&](int g){return ink_in(accept::name_x,slot_y(g),accept::name_end,slot_y(g)+14);};
    t.equipment[0]=Item{};t.equipment[3]=Item{};
    CHECK(accept::draw(c,d,accept::from_tracker(t,nullptr),nullptr,f.data(),frame_w,icons));
    CHECK(!slot_ink(0) && slot_ink(1) && slot_ink(2) && !slot_ink(3) && slot_ink(4));
    // A name wider than its place never takes the page away and is never cut (test_long_names).
    t.equipment[1]=read_item(Ram{ram.data()},16);
    decode(Ram{ram.data()},charset_at,items_at,16,t.equipment[1].name,name_cap);
    sheet=accept::from_tracker(t,nullptr);
    CHECK(accept::fits_all(d,sheet,nullptr) && accept::draw(c,d,sheet,nullptr,f.data(),frame_w,icons) && slot_ink(1));
    // No 16:9 frame: nothing is drawn.
    t=tracker();
    sheet=accept::from_tracker(t,nullptr);
    CHECK(!accept::draw(c,d,sheet,nullptr,nullptr,0,icons) && !accept::draw(c,d,sheet,nullptr,f.data(),256,icons));
}

// The Jobs card's state: after Yes the accept card owns the frame (no touch targets) until the JOBS
// list slides back; it follows the record ahead of the game's page.
// The Jobs card's state: after Yes the accept card owns the frame (no touch targets) until the JOBS
// list slides back, and shows the unit as the game's page does even when the record is ahead of it.
static void test_state(){
    build_ram();
    viewer_law::Assets assets;font(assets);
    const IconMemory icons;
    const auto f=frame();
    std::vector<uint32_t> upper(256*192,0),lower(256*192,0);
    UnitTracker t=tracker();
    viewer_jobs_cards::State s;
    auto tick=[&](){s.update(upper.data(),lower.data(),f.data(),frame_w,t,assets,icons,ram.data());};
    tick();
    // v0.4.3 B + rework: the Jobs card is the accept card's scene and panels (no portrait needed); the list is not up yet.
    CHECK(s.visible && s.accept_phase==0 && s.shown==3 && s.hits.pieces.empty());
    {   // The JOBS list comes and goes over fade_frames pictures, never in one.
        const auto at=[&]{return s.canvas[static_cast<size_t>(viewer_jobs_cards::jobs_list.y+40)*384+static_cast<size_t>(viewer_jobs_cards::jobs_list.x+40)]&0xffffffu;};
        const auto bare=at();
        s.list_pixels.assign(147*106,0x000000);
        uint32_t last=bare;
        for(int i=0;i<=viewer_jobs_cards::State::fade_frames;++i){
            tick();const uint32_t now=at();
            CHECK((now&255u)<(last&255u) && (now==0u)==(i==viewer_jobs_cards::State::fade_frames));last=now;
        }
        CHECK(s.shown==1);
        {   // Another unit by L or R: the game takes the list away in one picture. Ours fades out, and what stands beside
            // it (here the frame's top left corner and the band) is the new unit's at once.
            const auto old=s.canvas;const auto size=viewer_fitting_room::unit_record_size;
            t.unit.record+=size;last=0;
            for(int i=0;i<=viewer_jobs_cards::State::fade_frames;++i){
                tick();const uint32_t now=at();
                CHECK(s.visible && s.shown==3 && (now&255u)>(last&255u) && (now==bare)==(i==viewer_jobs_cards::State::fade_frames));last=now;
            }
            const auto rest=s.canvas;
            t.unit.record-=size;s.reset();tick();                      // from nothing: no list to fade
            CHECK(at()==bare && s.fade_left==0);
            s.list_pixels.assign(147*106,0x000000);
            for(int i=0;i<=viewer_jobs_cards::State::fade_frames;++i)tick();
            CHECK(s.canvas==old);t.unit.record+=size;tick();
            for(size_t k=0;k<rest.size();++k){
                const int x=static_cast<int>(k%384),y=static_cast<int>(k/384);
                const auto& l=viewer_jobs_cards::jobs_list;
                if(x>=l.x-1 && x<l.x+146 && y>=l.y-1 && y<l.y+105)continue;
                if(viewer_jobs_cards::help_button.contains(x,y) || viewer_jobs_cards::back_button.contains(x,y))continue;
                CHECK(s.canvas[k]==rest[k]);
            }
            t.unit.record-=size;s.reset();tick();s.list_pixels.assign(147*106,0x000000);
            for(int i=0;i<=viewer_jobs_cards::State::fade_frames;++i)tick();
            {   // While the page is still the old unit's, its two buttons stay, without a touch place.
                put_job_list(list_stands,3784);tick(); // its first picture on the screen is the next one
                const auto spots=[&]{int n=0;for(const auto& b:{viewer_jobs_cards::help_button,viewer_jobs_cards::back_place(s.language)})
                    n+=s.canvas[static_cast<size_t>(b.y+2)*384+static_cast<size_t>(b.x+b.w-8)]!=old[static_cast<size_t>(b.y+2)*384+static_cast<size_t>(b.x+b.w-8)];return n;};
                tick();CHECK(spots()==0);
                t.unit_wait=1;tick();CHECK(spots()==2 && !s.can_help && !s.can_back && s.shown==1);
                t.unit_wait=0;tick();CHECK(spots()==0);
                put_job_list(list_is_away,0);tick();tick();
            }
            last=0;
        }
        s.list_pixels.clear();
        for(int i=0;i<=viewer_jobs_cards::State::fade_frames;++i){
            tick();const uint32_t now=at();
            CHECK((now&255u)>(last&255u) && (now==bare)==(i==viewer_jobs_cards::State::fade_frames));last=now;
        }
        CHECK(s.shown==3);
    }
    s.changing_job=true;
    tick();
    CHECK(s.visible && s.accept_phase==1 && s.hits.pieces.empty() && s.key_at(320,200)==0 && s.key_at(250,200)==0);
    const auto first=s.canvas;
    // The record changes mid-beam; the Tracker (the game's page) has not: the picture stays the same.
    w8(rec+0x06,4);w16(rec+0x44,0);w16(rec+0x46,0);w16(rec+0x4A,0);
    tick();
    CHECK(s.visible && s.accept_phase==1 && s.canvas==first);
    // A sheet that cannot fit stands the card down for the rest of this change (no flicker back).
    const auto kept=t.unit;
    t.unit.hp=t.unit.max_hp=1999999999; // names always fit (test_long_names); a number no unit has does not
    tick();CHECK(!s.visible && s.accept_phase==2);
    t.unit=kept;
    tick();CHECK(!s.visible && s.accept_phase==2);
    // The JOBS list slides back in: the change is over.
    put_job_list(list_moves,2896);
    tick();CHECK(s.changing_job); // memory is one picture ahead of the screen
    tick();
    CHECK(!s.changing_job && s.accept_phase==0);
    s.reset();CHECK(!s.accept_declined && s.accept_phase==0 && !s.changing_job);
    // The change begins once the question is gone after Yes: not while it is still closing, not after Cancel.
    put_job_list(list_is_away,0);tick();
    constexpr uint32_t manager=0x02033000,node=0x02034000;
    w32(0x021299ec,manager);w32(manager,node);w32(node,0);w32(node+4,0);w32(0x021299f0,node);
    w32(node+0x274,node);w32(node+0x270,0x76);w32(node+0x288,4);w8(node+0x318,2);w16(node+0x320,16);w16(node+0x322,17);
    auto closing=[&](int scale,int choice){
        w16(node+0x1a8,static_cast<uint16_t>(scale));
        s.prior_choice=choice;tick();
        return s.changing_job;
    };
    tick();
    CHECK(viewer_jobs_cards::dialog(Ram{ram.data()}).kind==viewer_jobs_cards::Overlay::confirm);
    // A message that the page does not know: the page keeps its picture and takes no clicks. The layer over all pages
    // (dev_message_layer.hpp) shows the message.
    CHECK(s.visible);
    const auto before_message = s.canvas;
    w16(node+0x1a8,4096);w8(node+0x318,1);w16(node+0x322,0xffff);
    tick();
    CHECK(s.visible && s.canvas==before_message && s.hits.pieces.empty());
    w16(node+0x1a8,0);w8(node+0x318,2);w16(node+0x322,17);
    tick();
    CHECK(s.visible);
    CHECK(!closing(1792,0) && !closing(256,0));  // Yes, but the box is still there
    CHECK(!closing(256,1));                      // Cancel
    w32(0x021299ec,0);w32(0x021299f0,0);tick();
    CHECK(!s.changing_job);
    w32(0x021299ec,manager);w32(0x021299f0,node);
    // B (cancel) with the cursor on Yes (spare build 67 jobsnoyes): the box closes the same way, but nothing changes;
    // the game's held buttons show B while it closes. No accept card once the box is gone.
    w32(node+0x288,4);w16(0x02125fe4,2);
    CHECK(!closing(1024,0) && !closing(256,0) && s.cancelled);
    w16(0x02125fe4,0);CHECK(!closing(256,0));                  // B released: still the cancelled question
    w32(0x021299ec,0);w32(0x021299f0,0);tick();
    CHECK(!s.changing_job && s.accept_phase==0);
    // The next question (open, nothing held) clears it; A on Yes changes the job.
    w32(0x021299ec,manager);w32(0x021299f0,node);w32(node+0x288,7);w16(node+0x31c,0);
    s.prior_choice=0;tick();CHECK(!s.cancelled);
    w32(node+0x288,4);w16(0x02125fe4,1);CHECK(!closing(1024,0));
    w16(0x02125fe4,0);
    w32(0x021299ec,0);w32(0x021299f0,0);tick();
    CHECK(s.changing_job && s.accept_phase==1);
    s.reset();CHECK(!s.changing_job);
}

// Hand-off dissolve (owner, Dec 12: no snapping): Jobs card -> accept card (and back) fades over fade_frames pictures,
// the first picture mostly the old card, the last mostly the new one, then the new card alone. No fade from nothing,
// none when the same card goes on.
static void test_dissolve(){
    using viewer_jobs_cards::State;
    constexpr size_t n=static_cast<size_t>(viewer_jobs_cards::width)*viewer_jobs_cards::height;
    State s;
    auto draw=[&](int card,uint32_t colour){s.begin(card);s.canvas.assign(n,colour);s.dissolve();return s.canvas[n/2];};
    CHECK(draw(1,0x000000)==0x000000);           // first card: no fade from nothing
    CHECK(draw(1,0x000000)==0x000000 && s.fade_left==0);
    std::vector<uint32_t> seen;
    for(int i=0;i<State::fade_frames+1;++i)seen.push_back(draw(2,0xffffff));
    CHECK(seen[0]==0x1c1c1c);                    // 8/9 old (black), 1/9 new (white)
    for(int i=1;i<State::fade_frames;++i)CHECK((seen[static_cast<size_t>(i)]&255u)>(seen[static_cast<size_t>(i-1)]&255u));
    CHECK(seen[State::fade_frames-1]!=0xffffff && seen[State::fade_frames]==0xffffff);
    // And back: from the accept card's last picture (white) to the Jobs card (black).
    CHECK(draw(1,0x000000)==0xe2e2e2 && s.fade_left==State::fade_frames-1);
    s.reset();CHECK(s.shown==0 && s.fade_left==0);
    CHECK(draw(2,0x123456)==0x123456);           // after a reset: no fade
    // The game's own picture (units, portrait) where both pictures show it is the live one, never a fading copy: the
    // game may be sliding it. A pixel that is the game's in only one of the two pictures fades like a panel.
    s.reset();
    s.begin(1);s.canvas.assign(n,0x000000);s.mark[0]=0xff000000u;s.dissolve();
    s.begin(2);s.canvas.assign(n,0xffffff);s.mark[0]=0xffffffffu;s.mark[1]=0xffffffffu;s.dissolve();
    CHECK(s.canvas[0]==0xffffff && s.canvas[1]==0x1c1c1c && s.canvas[2]==0x1c1c1c);
    // A mark that something was drawn over afterwards is dropped.
    s.begin(2);s.canvas.assign(n,0x123456);s.mark[5]=0xff654321u;s.mark[6]=0xff123456u;s.dissolve();
    CHECK(s.mark[5]==0 && s.mark[6]==0xff123456u);
}

// One roster placement (owner, Dec 12: "Yes, B + rework"): the plain roster screen (no card) shows the frame where every
// Unit Info card does, only while the frame shows the roster's own floor; taps reach the game 1:1.
static void test_plain_roster(){
    static constexpr int widths[16]={0,4,8,12,16,20,24,28,30,28,24,20,16,12,8,4};
    std::vector<uint32_t> f(static_cast<size_t>(frame_w)*192);
    for(int y=0;y<192;++y)for(int x=0;x<frame_w;++x){
        const int r=y%16,c=x%32,w=widths[r],start=(32-w)/2;
        f[static_cast<size_t>(y)*frame_w+x]=c>=start && c<start+w?0xc7be86u:0xa6a271u;
    }
    CHECK(viewer_jobs::roster_floor(f.data(),frame_w));
    viewer_jobs_cards::PlainRoster plain;
    plain.update(true,false,f.data(),frame_w);
    CHECK(plain.visible);
    std::vector<uint32_t> scene;viewer_jobs::roster_scene(scene,f.data(),frame_w);CHECK(plain.canvas==scene);
    std::vector<uint32_t> ac;accept::scene(ac,f.data(),frame_w);CHECK(ac==scene);      // the accept card's place too
    const auto tap=viewer_clan::touch(plain.hits,384,216,43+100,24+50);CHECK(tap.x==100 && tap.y==192+50);
    plain.update(true,true,f.data(),frame_w);CHECK(!plain.visible);   // a card is up
    plain.update(false,false,f.data(),frame_w);CHECK(!plain.visible); // not the Unit Info roster
    auto g=f;g[5*frame_w+3]=0x123456;CHECK(!viewer_jobs::roster_floor(g.data(),frame_w));   // a third colour
    g=f;std::swap(g[3*frame_w+0],g[3*frame_w+16]);                                           // same count, still floor
    g=f;g[8*frame_w+0]=0xc7be86u;g[8*frame_w+31]=0xc7be86u;CHECK(!viewer_jobs::roster_floor(g.data(),frame_w)); // wrong width
    std::fill(g.begin(),g.end(),0u);CHECK(!viewer_jobs::roster_floor(g.data(),frame_w));     // black (a fade)
    plain.update(true,false,g.data(),frame_w);CHECK(!plain.visible);
}

// The strip in every language: three digits everywhere and a change beside each stat that can have one. No word, number or
// change may touch the next one, and all of it stays inside the band.
static void test_strip_languages(){
    using dev_game_language::Language;
    build_ram();
    viewer_law::Assets assets;font(assets);
    const viewer_clan::DrawData d{&assets};
    auto t=tracker();
    const auto adv=[&](const std::string& s){return viewer_shop_cards::advance(d,s);};
    for(const auto l:{Language::english,Language::french,Language::spanish}){
        assets.words.language=l;
        auto s=accept::from_tracker(t,nullptr);
        const auto words=viewer_jobs_cards::stat_words(d);
        CHECK(accept::stat_rows(d,true)==(l==Language::spanish?3:2) && accept::stat_rows(d,false)==2);
        for(const bool changes:{false,true}){
            s.stat={9,9,88,188,888,888,888,888};
            s.change=changes?std::array<int,8>{1,-1,10,2}:std::array<int,8>{};
            const int rows=accept::stat_rows(d,changes);
            const auto at=accept::stat_places(d,s,accept::band_left,accept::band_right,rows);
            CHECK(at.ok && accept::fits_all(d,s,nullptr,rows));
            for(size_t i=0;i<8;++i){
                const int end=at.value[i]+(s.change[i]?2+adv(accept::signed_change(s.change[i])):0);
                CHECK(at.x[i]>=accept::band_left && end<=accept::band_right && at.row[i]>=0 && at.row[i]<rows);
                CHECK(at.x[i]+adv(words[i])+3+adv(std::to_string(s.stat[i]))<=at.value[i]);
                for(size_t k=0;k<8;++k)CHECK(k==i || at.row[k]!=at.row[i] || at.x[k]<at.x[i] || at.x[k]>=end+2);
            }
        }
        // A level that leaves the meter no room: the words move together, down to a meter of 8 columns, at the very
        // last (nine wide letters of the hero) to one of 4.
        std::string number,level,exp;
        s.name="Pell";s.job="Knight";
        const auto wide=accept::row1(d,s,number,level,exp);
        CHECK(wide.ok && wide.job_x==66 && accept::meter_end-wide.meter_x>=16);
        bool closer=false,closest=false;
        for(int n=1;n<40;++n){
            s.job=std::string(static_cast<size_t>(n),'J');
            const auto r=accept::row1(d,s,number,level,exp);
            const int room=accept::meter_end-r.meter_x,gap=r.job_x-10-adv(number);
            if(!r.ok)break; // a job no game has
            const int least=r.name_room<adv(number) || gap==3?3:4;
            CHECK(room>=(least==3?4:gap==4?8:16) && r.job_x>=10+r.name_room+least);
            CHECK(r.lv_x>=r.job_x+adv(s.job)+least && r.exp_x>=r.lv_x+adv(level)+least && r.meter_x>=r.exp_x+adv(exp)+(least==3?1:3));
            closer|=gap==4;closest|=gap==3;
        }
        CHECK(closer && closest);
    }
}

// The page's background layer (decorations, v0.4.3) in the private asset file: optional, older files simply have
// none; a file that has it still loads every other section the same way.
static void test_background_assets(){
    auto section=[](std::vector<uint8_t>& f,const char* tag,const std::vector<uint8_t>& body){
        f.insert(f.end(),tag,tag+4);
        const uint32_t n=static_cast<uint32_t>(body.size());
        for(int k=0;k<4;++k)f.push_back(static_cast<uint8_t>(n>>(8*k)));
        f.insert(f.end(),body.begin(),body.end());
    };
    auto file=[&](bool with_background){
        std::vector<uint8_t> f={'I','V','W','A',1,0,0,0};
        int count=0;
        std::vector<uint8_t> art(512*32,0),art_pal(512,0);art[188*32]=0x11;
        section(f,"UIOB",art);section(f,"UIOP",art_pal);count+=2;
        if(with_background){
            std::vector<uint8_t> tiles(1024*32,0),map(32*32*2,0),pal(512,0);
            tiles[5*32]=0x21;                                 // tile 5: colour 1 at x 0, colour 2 at x 1
            map[0]=5;map[1]=0x0c<<4;                          // entry 0: tile 5, palette bank 12
            map[2]=5;map[3]=static_cast<uint8_t>((0x0c<<4)|0x04); // entry 1: tile 5 flipped horizontally
            pal[(12*16+1)*2]=0x1f;pal[(12*16+2)*2+1]=0x7c;     // bank 12: colour 1 red, colour 2 blue
            section(f,"UIBT",tiles);section(f,"UIBM",map);section(f,"UIBP",pal);count+=3;
        }
        f[6]=static_cast<uint8_t>(count);
        return f;
    };
    viewer_law::Assets old_file,new_file;
    const auto a=file(false),b=file(true);
    old_file.parse(a.data(),a.size());new_file.parse(b.data(),b.size());
    CHECK(old_file.page_art.ok() && !old_file.page_bg.ok());            // an older file: no decorations
    CHECK(new_file.page_art.ok() && new_file.page_bg.ok());
    CHECK(new_file.page_art.tiles==old_file.page_art.tiles);            // the rest loads the same way
    const auto& bg=new_file.page_bg;
    CHECK(bg.at(0,0)==12*16+1 && bg.at(1,0)==12*16+2 && bg.at(2,0)==0); // palette bank and colour, 0 = transparent
    CHECK(bg.at(7,0)==0 && bg.at(8+7,0)==12*16+1 && bg.at(8+6,0)==12*16+2 && bg.at(8,0)==0); // entry 1: flipped
    CHECK(bg.rgb[12*16+1]==0xff0000u && bg.rgb[12*16+2]==0x0000ffu);
    CHECK(bg.at(-1,0)==0 && bg.at(256,0)==0);
}

// Decorations (owner, Dec 12): with the page's background layer the accept card draws the faint figure inside the
// band only (clipped below the header strip, under the stats), the emblem disc in the HP/MP box and the two heading
// ornaments over their panels' corners; never over the roster or the beam. Without it, none of them.
static void test_decorations(){
    build_ram();
    viewer_law::Assets plain;font(plain);
    viewer_law::Assets decorated;font(decorated);
    {
        std::vector<uint8_t> tiles(1024*32,0),map(32*32*2,0),pal(512,0);
        for(int k=0;k<32;++k)tiles[7*32+k]=0xaa;            // tile 7: colour 10 everywhere (figure ink in bank 12)
        for(int k=0;k<32;++k)tiles[8*32+k]=0x77;            // tile 8: colour 7 everywhere (the disc's fill in bank 10)
        for(int ty=0;ty<32;++ty)for(int tx=0;tx<32;++tx){
            const bool figure=tx>=12 && tx<16 && ty>=9 && ty<22;   // DS (96..127, 72..175)
            const bool disc=tx<4 && ty>=1 && ty<5;                  // DS (0..31, 8..39)
            const unsigned e=figure?(7u|12u<<12):disc?(8u|10u<<12):0u;
            map[static_cast<size_t>((ty*32+tx)*2)]=static_cast<uint8_t>(e);map[static_cast<size_t>((ty*32+tx)*2+1)]=static_cast<uint8_t>(e>>8);
        }
        pal[(12*16+10)*2]=0x20;pal[(12*16+10)*2+1]=0x3d;     // the figure's 0x3D20
        pal[(10*16+7)*2]=0xa0;pal[(10*16+7)*2+1]=0x55;      // the disc's 0x55A0
        CHECK(decorated.page_bg.set(tiles.data(),tiles.size(),map.data(),map.size(),pal.data(),pal.size()));
        // Ornaments (16x32, 1D tiles): drawn except the leftmost column, as the real diamond (its tip only, above the roster).
        for(int t:{135,143})for(int k=0;k<8*32;++k){
            const int tile=k/32,within=k%32;
            decorated.page_art.tiles[static_cast<size_t>(t*32+k)]=(tile%2==0 && within%4==0)?0x10:0x11;
        }
        decorated.page_art.rgb[11*16+1]=0x123456;decorated.page_art.rgb[10*16+1]=0x654321;
        // A diamond above row zero used to write before the first canvas
        // pixel. Check the old offset and the opposite corner as well.
        std::vector<uint32_t> edge(384*216,0);
        viewer_fitting_cards::page_sprite(edge,decorated.page_art,sprite_ornament_equipment,284,-5);
        CHECK(edge[285]==0x123456 && edge[284]==0 && edge[27*384+285]==0);
        viewer_fitting_cards::page_sprite(edge,decorated.page_art,sprite_ornament_equipment,382,215);
        CHECK(edge.back()==0x123456);
        viewer_fitting_cards::page_sprite(edge,decorated.page_art,sprite_ornament_equipment,-1,0);
        CHECK(edge.front()==0x123456 && edge[383]==0);
    }
    const IconMemory icons;
    const auto f=frame();
    UnitTracker t=tracker();
    const auto sheet=accept::from_tracker(t,nullptr);
    viewer_shop_cards::Canvas a,b;
    CHECK(accept::draw(a,{&plain},sheet,nullptr,f.data(),frame_w,icons));
    CHECK(accept::draw(b,{&decorated},sheet,nullptr,f.data(),frame_w,icons));
    const uint32_t figure=decorated.page_bg.rgb[12*16+10],disc=decorated.page_bg.rgb[10*16+7];
    int figure_px=0,disc_px=0,ornament_px=0;
    for(int y=0;y<216;++y)for(int x=0;x<384;++x){
        const uint32_t p=b[static_cast<size_t>(y)*384+x];
        if(p==a[static_cast<size_t>(y)*384+x])continue;
        if(p==figure){++figure_px;CHECK(x>=accept::figure_x && x<=accept::band_right && y>=20 && y<=44);}
        else if(p==disc){++disc_px;CHECK(x>=accept::medallion_x && x<accept::medallion_x+27 && y>=accept::vitals_box.y+2 && y<accept::vitals_box.y+2+32);}
        else if(p==0x123456 || p==0x654321){++ornament_px;CHECK(x>=accept::gear_box.x+viewer_jobs_cards::decor::diamond_dx && x<accept::gear_box.x+viewer_jobs_cards::decor::dot_dx+16);}
        CHECK(!(x<roster_right && y>=49));             // never over the roster or the beam
    }
    CHECK(figure_px>100 && disc_px>100 && ornament_px>100);
    // Every stat label and digit is drawn over the figure, never under it.
    for(int y=20;y<=44;++y)for(int x=accept::figure_x;x<=accept::band_right;++x){
        const uint32_t p=a[static_cast<size_t>(y)*384+x];
        if(p==0xcfe7df || p==0x61fbfb)CHECK(b[static_cast<size_t>(y)*384+x]==p);
    }
}

// The heading ornaments end in a piece of the panel's border, their stem (the game's: dark at column 8, light at 9, below
// the diamond). A panel that begins further left than its ornament has its border there: no second line inside it.
static void test_ornament_stem(){
    namespace decor=viewer_jobs_cards::decor;
    build_ram();
    viewer_law::Assets art;font(art);
    {
        std::vector<uint8_t> tiles(1024*32,0),map(32*32*2,0),pal(512,0);
        CHECK(art.page_bg.set(tiles.data(),tiles.size(),map.data(),map.size(),pal.data(),pal.size()));
        const auto set=[&](int tile,int x,int y,int v){
            uint8_t& at=art.page_art.tiles[static_cast<size_t>((tile+y/8*2+x/8)*32+y%8*4+x%8/2)];
            at=static_cast<uint8_t>(x&1?(at&15)|v<<4:(at&0xf0)|v);
        };
        // An outline that runs back to column 8 in row 20, filled inside; the stem below it.
        for(int tile:{143,135})for(int y=0;y<32;++y){
            const int edge=y<4?8-y:y<13?4:std::min(8,4+(y-12)/2);
            for(int x=edge;x<16;++x)set(tile,x,y,x==edge?2:y>=20 && x==9?3:1);
        }
        for(int bank:{10,11}){auto& c=art.page_art.rgb;const size_t k=static_cast<size_t>(bank*16);c[k+1]=0x111111;c[k+2]=0x222222;c[k+3]=0x333333;}
    }
    const viewer_clan::DrawData d{&art};
    using Draw=void(*)(viewer_shop_cards::Canvas&,const viewer_clan::DrawData&,int,int,int);
    const auto drawn=[&](Draw draw,int dx,int rim){
        std::vector<uint32_t> c(384*216,0);draw(c,d,270,60,rim);
        for(int y=0;y<32;++y)for(int x=0;x<16;++x){
            const uint32_t v=c[static_cast<size_t>((60+decor::ornament_dy+y)*384+270+dx+x)];
            const int edge=y<4?8-y:y<13?4:std::min(8,4+(y-12)/2);
            const bool inside=y>=16 && 270+dx+edge>rim;
            CHECK(v==(x<edge || inside?0u:x==edge?0x222222u:y>=20 && x==9?0x333333u:0x111111u));
        }
    };
    drawn(&decor::diamond,decor::diamond_dx,270);drawn(&decor::diamond,decor::diamond_dx,270-accept::column_grow);
    drawn(&decor::dot,decor::dot_dx,270);drawn(&decor::dot,decor::dot_dx,270-accept::column_grow);
    // The whole page: no stem colour inside the two boxes.
    const IconMemory icons;const auto f=frame();UnitTracker t=tracker();
    viewer_shop_cards::Canvas page;
    CHECK(accept::draw(page,{&art},accept::from_tracker(t,nullptr),nullptr,f.data(),frame_w,icons));
    int stem=0;for(uint32_t v:page)stem+=v==0x333333;
    CHECK(stem==0);
}

static void test_roster_wrap(){
    namespace up=viewer_jobs_cards::unit_page;
    viewer_law::Assets assets;font(assets);
    const viewer_clan::DrawData d{&assets};
    constexpr viewer_layout::Rect gear{292,7,91,94};
    accept::Sheet s{};
    s.item.fill(1);
    s.item_name.fill("Arbitrary Clothing"); // 71 pixels in the synthetic font
    auto wrap=up::wrap_names(d,s,gear);
    CHECK(wrap.extra==30 && wrap.split[0]==9 && wrap.split[4]==9);
    viewer_shop_cards::Canvas c(384*216,0);
    up::gear(c,d,s,nullptr,IconMemory{},gear,1,true,&wrap);
    CHECK(c[19*384+312]==0xcfe7df && c[118*384+312]==0xcfe7df);
    for(int y=134;y<216;++y)for(int x=292;x<384;++x)CHECK(!c[y*384+x]);
    CHECK(up::gear_break(d,"Arbitrary-Clothing",67)==10);
    CHECK(!up::gear_break(d,"ABCDEFGHIJKLMNOPQR",67));
    s.item_name.fill("Short");
    CHECK(!up::wrap_names(d,s,gear).extra);
    s.item_name[1]="Arbitrary Clothing";
    CHECK(up::wrap_names(d,s,gear).extra==6);
    s.item_name[1]="ABCDEFGHIJKLMNOPQR"; // no place to break it: one line, closer, inside the box
    wrap=up::wrap_names(d,s,gear);
    CHECK(!wrap.extra);
    std::fill(c.begin(),c.end(),0);
    up::gear(c,d,s,nullptr,IconMemory{},gear,1,true,&wrap);
    int last=0;
    for(int y=0;y<101;++y)for(int x=0;x<384;++x)if(c[static_cast<size_t>(y*384+x)]==0xcfe7df)last=std::max(last,x);
    CHECK(last>370 && last<=380);
}

// The right-hand column of the Unit Menu and Change Jobs: names of every length stand whole on one line and nothing else of
// the picture depends on them. 94 columns is the game's longest item, 97 its longest ability (French).
static void test_long_names(){
    namespace up=viewer_jobs_cards::unit_page;
    viewer_law::Assets assets;font(assets);
    const viewer_clan::DrawData d{&assets};
    const auto adv=[&](const std::string& n){return viewer_shop_cards::advance(d,n);};
    const auto name=[&](int w){ // of any width: letters of four columns, spaces of three between them
        const int spaces=(4-w%4)%4;
        std::string s(static_cast<size_t>((w-3*spaces)/4),'A');
        for(int i=0;i<spaces;++i)s.insert(static_cast<size_t>(2*i+1)," ");
        CHECK(adv(s)==w);
        return s;
    };
    const int room=accept::name_end-accept::name_x;
    CHECK(room==95);
    // Free columns only: behind the description box (its shadow ends at 266), before the picture's edge.
    for(const auto r:{accept::vitals_box,accept::gear_box,accept::skills_box})CHECK(accept::grown(r).x==267 && accept::grown(r).x+accept::grown(r).w==383);
    for(int w:{40,89,94,95,96,97,98,120,160}){
        const std::string wide=name(w);
        const auto step=accept::name_steps(d,wide,room);
        int sum=0;
        for(size_t i=0;i<step.size();++i){
            sum+=step[i];
            CHECK(step[i]>=(wide[i]==' '?2:adv(std::string(1,wide[i]))-1));
        }
        CHECK(sum==std::min(w,room) || (w>room && sum>room && w==160)); // 160: more than closer letters can save
        for(int skills=0;skills<2;++skills){
            accept::Sheet s{};
            s.item.fill(1);s.item_name.fill(name(40));s.ability.fill(name(40));
            viewer_shop_cards::Canvas before(384*216,0),after(384*216,0);
            const auto draw=[&](viewer_shop_cards::Canvas& c){
                if(skills)up::skills(c,d,s,accept::skills_box,1,true,up::row_h,true);
                else up::gear(c,d,s,nullptr,IconMemory{},accept::gear_box,1,true,nullptr,up::row_h,true);
            };
            draw(before);
            if(skills)s.ability[2]=wide;else s.item_name[2]=wide;
            draw(after);
            const int top=(skills?skill_y(2):slot_y(2))-1;
            int last=0;
            for(int y=0;y<216;++y)for(int x=0;x<384;++x){
                const size_t k=static_cast<size_t>(y)*384+static_cast<size_t>(x);
                if(after[k]==0xcfe7df)last=std::max(last,x);
                if(before[k]!=after[k])CHECK(y>=top && y<top+16 && x>=accept::name_x); // only this name's own row
            }
            if(w<=120)CHECK(last<=accept::name_end && last>=accept::name_x+std::min(w,room)-6);
        }
    }
    // The number and name of the band: whole up to the hero's nine wide letters, and a longer one still leaves the page.
    accept::Sheet s{};
    s.number=1;s.level=99;s.exp=99;s.job=name(40);
    std::string numbered,level,exp;
    bool squeezed=false;
    for(int w=40;w<=120;w+=4){
        s.name=name(w);
        const auto r=accept::row1(d,s,numbered,level,exp);
        CHECK(r.ok && accept::meter_end-r.meter_x>=4 && r.job_x>=10+r.name_room+3 && r.lv_x>=r.job_x+adv(s.job)+3 &&
              r.exp_x>=r.lv_x+adv(level)+3 && r.meter_x>=r.exp_x+adv(exp)+1);
        squeezed|=r.name_room<adv(numbered);
        if(w<=72)CHECK(r.name_room==adv(numbered));
    }
    CHECK(squeezed);
}

// The MVP monument in the roster's stats panel: one layout of the game's table per step, its own colours only, the plate
// below it in the game's language, and all of it from the unit the numbers are from. Made-up tiles, table and words.
static void test_monument(){
    namespace su=viewer_selected_unit;namespace vm=viewer_monument;namespace up=viewer_jobs_cards::unit_page;
    using dev_game_language::Language;
    build_ram();
    viewer_law::Assets assets;font(assets);
    std::vector<uint8_t> tiles(1024*32,0),map(32*32*2,0),pal(512,0);
    const auto tile=[&](int t,int colour){for(int k=0;k<32;++k)tiles[static_cast<size_t>(t*32+k)]=static_cast<uint8_t>(colour*17);};
    tile(1,3);tile(2,10);tile(3,12);tile(4,8);tile(5,15);
    tiles[1*32]=0x35;                                      // the built tile's top left pixel: another of its colours
    for(int tx=12;tx<16;++tx){map[static_cast<size_t>((22*32+tx)*2)]=5;map[static_cast<size_t>((22*32+tx)*2+1)]=10<<4;}
    for(int k=0;k<256;++k){pal[static_cast<size_t>(2*k)]=static_cast<uint8_t>(k);pal[static_cast<size_t>(2*k+1)]=static_cast<uint8_t>(k>>4);}
    CHECK(assets.page_bg.set(tiles.data(),tiles.size(),map.data(),map.size(),pal.data(),pal.size()));
    // Step n has its n lowest rows built, row 0 is the page's own ring (bank 10), rows 1-6 the figure, 7-12 its foot outside
    // the ring (colour 12). The first built cell of a row is flipped both ways.
    constexpr uint32_t table=0x02340000;
    const auto cell=[](int n,int row,int col){
        const int built=(n*12+19)/20;
        if(row==0)return 4|10<<12;
        if(row>=13-built)return 1|12<<12|(col==0?0xc00:0);
        return (row<7?2:3)|12<<12;
    };
    for(int n=0;n<=vm::most;++n)for(int i=0;i<52;++i)w16(table+static_cast<uint32_t>(2*(n*52+i)),static_cast<uint16_t>(cell(n,i/4,i%4)));
    const Ram r{ram.data()};
    vm::Layouts none,layouts;
    none.read(r);CHECK(!none.ok);                          // before the first unit page there is no table
    for(uint32_t n=0;n<=vm::most;++n)w32(vm::Layouts::pointers+4*n,table+104*n);
    w16(table+2*60,static_cast<uint16_t>(3<<12));none.read(r);CHECK(!none.ok); // not this page's tiles
    w16(table+2*60,static_cast<uint16_t>(cell(1,2,0)));
    w32(vm::Layouts::pointers+4*7,table);none.read(r);CHECK(!none.ok);         // not one table
    w32(vm::Layouts::pointers+4*7,table+104*7);layouts.read(r);CHECK(layouts.ok);

    const auto f=frame();
    const IconMemory icons;
    std::vector<uint32_t> upper(256*192,0),lower(256*192,0);
    UnitTracker t=tracker();t.step=viewer_fitting_room::Step::choose_unit;t.fade=256;
    viewer_clan::Layout hits;
    const auto card=[&](int count,const vm::Layouts& l,Language language){
        w8(rec+0x14,static_cast<uint8_t>(count));t.unit.mvp=viewer_fitting_room::read_unit(r,rec).mvp;
        viewer_shop_cards::Canvas c;
        CHECK(su::draw_roster(c,hits,t,assets,icons,upper.data(),lower.data(),f.data(),frame_w,l,language,su::Roster::fading));
        return c;
    };
    const auto bare=card(0,none,Language::english);
    const auto panel=su::roster_stats;
    auto rgb=assets.page_bg.rgb;
    for(auto& v:rgb)v=vm::shown(v);                        // the colours of the DS screen, not the file's
    CHECK(vm::shown(0x08396b)==0x083869 && vm::shown(0xffffff)==0xfbfbfb && vm::shown(0)==0);
    assets.french.mvp_plate.assign(26*8,static_cast<uint8_t>(10*16+15));assets.french.mvp_plate[3*26+5]=10*16+11;
    const int x0=panel.x+panel.w-33,y0=panel.y-3;
    CHECK(x0==77 && y0==22 && panel.w==107 && panel.h==113);
    for(const int count:{0,1,4,12,19,20,200})for(const auto language:{Language::english,Language::french,Language::spanish}){
        const auto c=card(count,layouts,language);
        const int n=std::min(count,20);
        for(int y=0;y<216;++y)for(int x=0;x<384;++x){
            const size_t p=static_cast<size_t>(y*384+x);
            const int i=x-x0,j=y-y0;
            uint32_t want=bare[p];
            if(i>=0 && i<32 && j>=0 && j<104){
                const int e=cell(n,j/8,i/8);
                if((e&1023)==1)want=rgb[static_cast<size_t>(12*16+((e&0x400?i%8==7 && j%8==7:i%8==0 && j%8==0)?5:3))];
                else if((e&1023)!=4){                      // the figure, and its foot where the page's ring has ended
                    const int px=96+i-58,py=72+j+2;
                    if((e&1023)==2 || px*px+py*py>=141*141)want=rgb[12*16+10];
                }
            }else if(i>=2 && i<28 && j>=104 && j<112)
                want=rgb[static_cast<size_t>(10*16+(language==Language::french && i==7 && j==107?11:15))];
            CHECK(c[p]==want);
            if(want!=bare[p] && i<30)CHECK(x>=panel.x+2 && x<panel.x+panel.w-2 && y>=panel.y+2 && y<panel.y+panel.h-2); // inside the rim (the real art ends in column 29)
        }
    }
    // The old plate is gone from the header, the meter goes on to its end.
    auto page=upper;
    for(int y=176;y<184;++y)for(int x=98;x<124;++x)page[static_cast<size_t>(y*256+x)]=0xabcdef;
    accept::Sheet s=accept::from_tracker(t,upper.data());s.page=true;s.exp=100;
    viewer_shop_cards::Canvas head(384*216,0),band=head;
    up::header(head,{&assets},s,page.data(),su::roster_header);up::header_text(band,{&assets},s,page.data(),0,0);
    CHECK(std::count(head.begin(),head.end(),0xabcdefu)==0 && std::count(band.begin(),band.end(),0xabcdefu)==26*8);
    CHECK(head[12*384+254]==0xf3aa32 && head[12*384+256]!=0xf3aa32 && band[12*384+226]==0xf3aa32 && band[12*384+230]==0);

    // Longer words (4 pixels a letter here) make the panel wider: every word keeps its size and its gap to three digits.
    const viewer_clan::DrawData d{&assets};
    auto words=up::stat_words(d);
    CHECK(up::stats_box(d,words,3,25).w==107);             // 40 + 3 + 12: room enough
    words[7]="Fourteen words";                             // 14 letters, one of them a space: 55 + 3 + 12
    const auto wide=up::stats_box(d,words,3,25);
    CHECK(wide.w==107+4 && wide.h==113 && wide.x==3 && wide.y==25);
    s.stat.fill(888);
    viewer_shop_cards::Canvas c(384*216,0);
    up::stats(c,d,s,words,wide);
    int last_word=0,first_digit=384,last_digit=0;
    for(int y=wide.y+92;y<wide.y+111;++y)for(int x=0;x<384;++x){
        const uint32_t v=c[static_cast<size_t>(y*384+x)];
        if(v==0xcfe7df)last_word=std::max(last_word,x);
        if(v==0x61fbfb){first_digit=std::min(first_digit,x);last_digit=std::max(last_digit,x);}
    }
    CHECK(last_word>50 && first_digit>last_word+2 && last_digit<wide.x+wide.w-33+4 && last_digit>first_digit);
    for(uint32_t n=0;n<=vm::most;++n)w32(vm::Layouts::pointers+4*n,0);
    w8(rec+0x14,0);
}

// Sort Units and Dismiss Unit: the page stays up, the game's window is a layer on it (it used to drop the page for the
// bare lower screen). Window places and steps as on a dual-screen run (private-test 102); the words are made up.
static void test_unit_menu_layers(){
    build_ram();
    viewer_law::Assets assets;font(assets);
    const IconMemory icons;
    const auto f=frame();
    std::vector<uint32_t> upper(256*192,0),lower(256*192,0),bare(256*192,0);
    UnitTracker t=tracker();t.step=viewer_fitting_room::Step::choose_unit;t.fade=256;
    constexpr uint32_t manager=0x02033000,menu=0x02034000,list=0x02035000,ask=0x02036000,lines=0x02037000,party=0x0203c000,
                       roster=0x0203c010,words=0x0203c100;
    set_open_part_count(w32,7);w32(0x02130fc8+12,party);w32(party,0x02132fc0);w32(0x02130fc8+16,roster);w32(roster,0x020ddc10);
    constexpr uint32_t targets=0x02131178,some_widget=0x02031000;
    w32(targets,some_widget);
    w32(0x021299ec,manager);w32(manager,menu);w32(menu,0);w32(menu+4,0);
    int next_line=0;
    auto name=[&](uint32_t node,int k,const std::string& s){
        const uint32_t line=lines+0x180u*static_cast<uint32_t>(next_line),at=words+16u*static_cast<uint32_t>(next_line);++next_line;
        w32(node+0x274+4u*static_cast<uint32_t>(k),line);w32(line+0x11c,at);w32(line+0x120,node);w32(line+0x124,0x7fff);
        for(size_t i=0;i<s.size();++i)w8(at+static_cast<uint32_t>(i),code(s[i]));
        w8(at+static_cast<uint32_t>(s.size()),0);
    };
    const char* commands[]={"Gear","Skills","Jobs","Order","Leave"};
    for(int k=0;k<5;++k)name(menu,k,commands[k]);
    w32(menu+0x10,0x0048009c);w32(menu+0x14,0x00640064);w32(menu+0x270,0x616);w32(menu+0x68c,0x03030505);
    w32(menu+0x69c,0x00050003);w32(menu+0x6a0,0x00070006);w32(menu+0x6a4,8);
    const char* sorts[]={"One","Two","Three","Four","Five","Six","Seven","Eight","Nine","Ten","Eleven","Twelve","Last"};
    for(int k=0;k<14;++k)name(list,k,k<13?sorts[k]:"By hand");
    w32(list+0x10,0x00280100);w32(list+0x14,0x00940056);w32(list+0x270,0x216);w32(list+0x68c,0x0000080e);
    for(uint32_t k=0;k<14;++k)w16(list+0x69c+2*k,static_cast<uint16_t>(k+1));
    const auto place=[&](int top_row,int shift){
        for(int k=0;k<14;++k)w16(r32(list+0x274+4u*static_cast<uint32_t>(k))+0x0c,static_cast<uint16_t>(54+16*(k-top_row)+shift));};
    place(0,0);
    w32(ask+0x10,0x00100013);w32(ask+0x14,0x004800da);w32(ask+0x274,ask);w8(ask+0x318,2);w16(ask+0x320,16);w16(ask+0x322,17);
    // The settled menu with its description, one line of ink in the game's own text box.
    constexpr uint32_t desc=0x0203b000;
    w32(menu+4,desc);w32(desc,menu);w32(desc+4,0);w32(desc+0x10,0x00040002);w32(desc+0x14,0x003800fc);
    w32(desc+0x270,0x1066);w32(desc+0x274,desc);w32(desc+0x288,2);w16(desc+0x1a8,4096);
    for(int y=7;y<58;++y)for(int x=5;x<251;++x)lower[static_cast<size_t>(y*256+x)]=0x247d86;
    for(int y=12;y<20;++y)for(int x=10;x<60;++x)if(x%6<3)lower[static_cast<size_t>(y*256+x)]=0xcfe7df;
    viewer_selected_unit::View v;
    scene_room::Room request[2]{};   // the runtime draws a request two pictures later and says so
    const auto tick=[&](const std::vector<uint32_t>& low){
        v.room_drawn=request[0];request[0]=request[1];
        v.update(upper.data(),low.data(),f.data(),frame_w,t,assets,icons,ram.data());
        request[1]=v.room();
    };
    w32(0x021299f0,menu);tick(lower);
    CHECK(v.visible && v.why==11 && v.interactive);
    const auto page=v.canvas;
    struct Box {int x0=384,y0=216,x1=-1,y1=-1;};
    // The heading's buttons: Item List, which does nothing under a window, goes and A Select takes its place.
    const auto heading=[](int x,int y){return x>=viewer_selected_unit::menu_pills.select.x && x<viewer_selected_unit::menu_pills.back.x && y>=51 && y<69;};
    const auto changed=[&]{Box b;
        for(int y=0;y<216;++y)for(int x=0;x<384;++x)if(!heading(x,y) && v.canvas[static_cast<size_t>(y*384+x)]!=page[static_cast<size_t>(y*384+x)])
            b={std::min(b.x0,x),std::min(b.y0,y),std::max(b.x1,x),std::max(b.y1,y)};
        return b;};
    const auto touch=[&](int x,int y){return viewer_clan::touch(v.hits,384,216,x,y);};
    // The panel at the menu's place: how many rows it has (its rim runs down the left side), and its ink.
    constexpr int px0=3,py0=49,pw=262,ph=48;
    const auto ink_in=[&](int x0,int y0,int w,int h,uint32_t ink){int n=0;
        for(int y=y0;y<y0+h;++y)for(int x=x0;x<x0+w;++x)n+=v.canvas[static_cast<size_t>(y*384+x)]==ink;return n;};
    // A on Sort Units: the description closes, the command list slides away and rests beyond the edge. Its words leave the
    // panel to the right in the same pictures, cut at the rim; nothing outside the page's left part changes.
    const auto quiet=[&](int bottom){const auto b=changed();return b.x1<0 || (b.x0>=px0 && b.x1<=266 && b.y0>=py0 && b.y1<=bottom);};
    const auto menu_away=[&](int row){
        w32(targets,0);w32(0x021299f0,0);w32(menu+0x68c,0x00000505u|static_cast<uint32_t>(row)<<16|static_cast<uint32_t>(row)<<24);w32(menu+0x270,0x606);w32(desc+0x270,0x1067);
        for(int x=156;x<256;x+=16){
            w16(menu+0x10,static_cast<uint16_t>(x));tick(bare);
            CHECK(v.visible && !v.interactive && v.hits.pieces.empty() && quiet(163));
            if(x>156)CHECK(ink_in(px0+3,py0+18,std::max(0,(x-156)*pw/100-2),28,0xf2e8d7)==0);   // gone from the left
        }
        w16(menu+0x10,256);w32(menu+0x270,0x600);w32(menu+4,0);
    };
    menu_away(3);
    // B goes back to the roster by the same steps, but the roster's touch targets are there at once: no page then.
    {auto back=v;w32(targets,some_widget);back.update(upper.data(),bare.data(),f.data(),frame_w,t,assets,icons,ram.data());
     CHECK(back.why!=15 && !back.interactive);w32(targets,0);}
    int room_now=v.panel_grown();
    for(int i=0;i<9;++i){
        tick(bare);CHECK(v.visible && !v.interactive && quiet(163) && v.button_at(100,60)==0);
        CHECK(v.panel_grown()>=room_now && v.panel_grown()-room_now<=4);room_now=v.panel_grown();   // no jump
        CHECK(ink_in(px0+3,py0+18,pw-6,26,0xf2e8d7)==0);
    }
    CHECK(room_now==20 && v.room().grown==20);   // four rows more than the menu's two, and the units have made room
    // SORT BY comes into the same panel, as far as the game's window has come.
    w32(menu+4,list);w32(list,menu);w32(list+4,0);w32(0x021299f0,list);
    int seen=0;
    for(const int x:{256,240,224,208,192,176}){
        w16(list+0x10,static_cast<uint16_t>(x));tick(bare);
        CHECK(v.visible && !v.interactive && v.hits.pieces.empty() && quiet(163));
        const int now=ink_in(px0+3,py0+18,pw-6,48,0xf2e8d7);CHECK(now>=seen);seen=now;
        if(x>200)CHECK(ink_in(px0+3,py0+18,80,48,0xf2e8d7)==0);
    }
    w16(list+0x10,170);tick(bare);
    CHECK(v.visible && v.interactive && quiet(163) && seen>0);
    {std::vector<uint32_t> scene;viewer_jobs::roster_scene(scene,f.data(),frame_w);
    for(int y=119;y<216;++y)for(int x=0;x<267;++x)CHECK(v.canvas[static_cast<size_t>(y*384+x)]==scene[static_cast<size_t>(y*384+x)]);} // units in sight
    // All fourteen names, in columns of four: ink in each place, the chosen one lit. A tap reaches the game's own row for
    // the eight names its window shows, and nothing for the others.
    std::array<std::string,viewer_selected_unit::Layer::rows> all;
    for(int k=0;k<14;++k)all[static_cast<size_t>(k)]=k<13?sorts[k]:"By hand";
    const viewer_clan::DrawData dd{&assets};
    const auto grid=viewer_selected_unit::sort_grid(dd,all);
    CHECK(grid.rows==4 && grid.grown()==20);
    const auto at=[&](int k){return viewer_layout::Rect{grid.x[static_cast<size_t>(k/4)],py0+18+12*(k%4),grid.w[static_cast<size_t>(k/4)],12};};
    const auto name_ink=[&](int k,uint32_t ink){const auto r=at(k);return ink_in(r.x+11,r.y,r.w-11,r.h,ink);};
    for(int k=0;k<14;++k){
        const auto r=at(k);
        CHECK(r.x>=px0+3 && r.x+r.w<=px0+pw-3 && r.y+r.h<=py0+20+ph-2);
        CHECK(name_ink(k,k==0?0xffe882u:0xf2e8d7u)>8);
        const auto p=touch(r.x+4,r.y+5),q=touch(r.x+r.w-3,r.y+5);
        if(k<8)CHECK(p.x>=177 && p.x<241 && p.y>=192+56+16*k && p.y<192+72+16*k && q.x>=177 && q.x<241 && q.y>=192+56+16*k && q.y<192+72+16*k);
        else CHECK(p.x<0 && q.x<0);
    }
    CHECK(touch(60,55).x<0 && touch(150,130).x<0 && touch(320,100).x<0);                    // nothing of the page below
    CHECK(v.button_at(180,60)==DEV_BUTTON_A && v.button_at(230,60)==DEV_BUTTON_B && v.button_at(100,60)==0 && v.button_at(145,60)==0); // no Item List here
    const auto gold=[&](int x0,int x1){int n=0;for(int y=51;y<67;++y)for(int x=x0;x<x1;++x){const uint32_t p=v.canvas[static_cast<size_t>(y*384+x)];n+=(p>>16)>0xc0 && ((p>>8)&255u)<0xc0 && (p&255u)<0x60;}return n;};
    CHECK(gold(85,159)==0 && gold(159,210)>150 && gold(213,262)>150);
    const auto first=v.canvas;
    w32(list+0x68c,0x0101080e);tick(bare);CHECK(v.canvas!=first && name_ink(1,0xffe882u)>8 && name_ink(0,0xffe882u)==0);
    // The game scrolls its eight names; here nothing moves but the light, and taps follow the game's window.
    w32(list+0x68c,0x070d080e);place(6,0);tick(bare);
    CHECK(name_ink(13,0xffe882u)>8 && touch(at(13).x+4,at(13).y+5).y>=192+168 && touch(at(0).x+4,at(0).y+5).x<0);
    const auto rest=v.canvas;
    for(const int shift:{16,12,8,4}){place(6,shift);tick(bare);CHECK(v.canvas==rest && v.hits.pieces.empty());}
    place(6,0);tick(bare);CHECK(v.canvas==rest && !v.hits.pieces.empty());
    // B: the names leave the panel, which keeps its height and stays until the game's command list and words are back.
    w32(0x021299f0,0);w32(list+0x270,0x206);
    for(const int x:{170,186,202,218,234,250}){w16(list+0x10,static_cast<uint16_t>(x));tick(bare);CHECK(v.visible && !v.interactive && v.hits.pieces.empty() && quiet(163));}
    w16(list+0x10,256);w32(list+0x270,0x200);tick(bare);CHECK(v.visible && quiet(163) && v.panel_grown()==20);
    const auto closed=v.canvas;
    CHECK(ink_in(px0+3,py0+18,pw-6,48,0xf2e8d7)==0);
    w32(menu+4,0);
    for(int i=0;i<4;++i){tick(bare);CHECK(v.visible && v.canvas==closed);}
    // The sorted order: "Change unit order?" in the same panel, its letters once the game's window has them.
    w32(menu+4,ask);w32(ask,menu);w32(ask+4,0);w32(ask+0x10,0x0010004f);w32(ask+0x14,0x00380062);w32(ask+0x320,0x00250024);
    w32(ask+0x270,0x66);w32(ask+0x288,0);w16(ask+0x1a8,2304);tick(bare);CHECK(v.visible && !v.interactive && v.canvas==closed);
    // Its words come from the game's own list of texts, where another window's stand too, never from the picture.
    {const auto& low=bare;
     uint32_t before_line=0x021299d0-4;
     const auto say=[&](uint32_t window,const std::string& s){
        const uint32_t line=lines+0x180u*static_cast<uint32_t>(next_line),at_text=words+16u*static_cast<uint32_t>(next_line);++next_line;
        w32(before_line+4,line);w32(line,before_line);w32(line+4,0);w32(line+0x11c,at_text);w32(line+0x120,window);
        for(size_t i=0;i<s.size();++i)w8(at_text+static_cast<uint32_t>(i),code(s[i]));
        w8(at_text+static_cast<uint32_t>(s.size()),0);before_line=line;return line;
     };
     say(menu,"Other");say(ask,"New order");const auto yes_line=say(ask,"Fine");say(ask,"No");
     w16(ask+0x1a8,4096);w32(ask+0x270,0x76);w32(ask+0x288,7);w16(ask+0x31c,1);w32(0x021299f0,ask);
     {auto lost=v;w32(yes_line+0x120,menu);lost.update(upper.data(),low.data(),f.data(),frame_w,t,assets,icons,ram.data());
      CHECK(!lost.visible && !lost.interactive);w32(yes_line+0x120,ask);} // words missing: the game's own picture
     // The game's cursor comes two pictures after the words: until then neither answer is marked.
     w32(ask+0x270,0x66);w32(ask+0x288,2);tick(low);
     CHECK(v.visible && !v.interactive && ink_in(px0+4,py0+18,74,24,0xffe882)==0 && ink_in(px0+4,py0+18,74,12,0xf2e8d7)>8 && ink_in(px0+4,py0+30,74,12,0xf2e8d7)>8);
     w32(ask+0x270,0x76);w32(ask+0x288,7);
     tick(low);
     CHECK(v.visible && v.interactive && quiet(163));
     const auto asked_now=v.canvas;
     CHECK(ink_in(px0+8,py0+4,80,13,0x92f1dd)>8 && ink_in(px0+4,py0+18,74,12,0xf2e8d7)>8 && ink_in(px0+4,py0+30,74,12,0xffe882)>8);
     w32(ask+0x320,0x00190018);tick(low);CHECK(v.visible && v.interactive && v.canvas==asked_now);   // other text numbers, same question
     CHECK(touch(30,py0+20).y>=192+36 && touch(30,py0+20).y<192+52 && touch(30,py0+34).y>=192+52 && touch(30,py0+34).y<192+68 && touch(150,py0+34).x<0);
     // Another language: a wider box, a question too long for the heading. It takes the first row and the answers the next.
     auto wide_box=v;const std::string longer="A question that is far too long for one row";
     const uint32_t text_at=words+0x1000;
     const uint32_t first_line=r32(r32(0x021299d0)+4),old_text=r32(first_line+0x11c);
     for(size_t i=0;i<longer.size();++i)w8(text_at+static_cast<uint32_t>(i),code(longer[i]));
     w8(text_at+static_cast<uint32_t>(longer.size()),0);w32(first_line+0x11c,text_at);
     w32(ask+0x10,0x00100017);w32(ask+0x14,0x003800d1);
     wide_box.update(upper.data(),low.data(),f.data(),frame_w,t,assets,icons,ram.data());
     const auto rows_of=[&](int y,uint32_t ink){int n=0;for(int yy=y;yy<y+12;++yy)for(int x=px0+4;x<px0+pw-4;++x)n+=wide_box.canvas[static_cast<size_t>(yy*384+x)]==ink;return n;};
     CHECK(wide_box.visible && wide_box.interactive && rows_of(py0+4,0x92f1dd)==0 && rows_of(py0+18,0x92f1dd)>30 && rows_of(py0+30,0xf2e8d7)>8 && rows_of(py0+42,0xffe882)>8);
     for(int k=0;k<2;++k){const auto p=viewer_clan::touch(wide_box.hits,384,216,30,py0+33+12*k);CHECK(p.y>=192+36+16*k && p.y<192+52+16*k && p.x>=23 && p.x<232);}
     w32(first_line+0x11c,old_text);w32(ask+0x10,0x0010004f);w32(ask+0x14,0x00380062);}
    w32(ask+0x288,4);w32(0x021299f0,0);w16(ask+0x1a8,256);tick(bare);CHECK(v.visible && !v.interactive);
    w32(menu+4,0);tick(bare);CHECK(v.visible && v.canvas==closed);
    const auto menu_back=[&]{
        w32(targets,0);w32(0x021299f0,menu);w32(menu+0x270,0x616);w32(menu+4,desc);w32(desc+0x270,0x1066);w32(desc+0x288,0);
        int g=v.panel_grown();
        const auto shrinks=[&]{const bool ok=v.panel_grown()<=g && g-v.panel_grown()<=4;g=v.panel_grown();return ok;};
        for(int x=256;x>=156;x-=20){w16(menu+0x10,static_cast<uint16_t>(x));tick(bare);CHECK(v.visible && shrinks());}
        w16(menu+0x10,156);w32(desc+0x288,2);
        for(int i=0;i<12;++i){tick(lower);CHECK(v.visible && v.why==11 && shrinks());}
        CHECK(v.interactive && v.panel_grown()==0 && !v.sorting);
        w32(targets,some_widget);
    };
    menu_back();CHECK(v.canvas==page);
    // Manual Sort (A on the last name): the list leaves the panel, then the roster's page takes this one's place and the
    // units go back to theirs a little at a time. Back is its only button; it answers, and the units do, once the game has
    // its (B) tab. When SORT BY comes back the page does too, without the menu's description or Item List.
    menu_away(3);
    for(int i=0;i<9;++i)tick(bare);
    w32(menu+4,list);w32(list,menu);w32(list+4,0);w32(list+0x270,0x216);w32(0x021299f0,list);w32(list+0x68c,0x070d080e);place(6,0);
    w16(list+0x10,170);tick(bare);CHECK(v.interactive && v.panel_grown()==20);
    const auto by_b=v;
    w32(0x02125fe4,1);w32(0x021299f0,0);w32(list+0x270,0x206);
    for(const int x:{170,186,202,218,234,250}){w16(list+0x10,static_cast<uint16_t>(x));tick(bare);w32(0x02125fe4,0);CHECK(v.visible && v.why==15 && v.panel_grown()==20);}
    w32(menu+4,0);
    {auto b=by_b;w16(list+0x10,186);w32(menu+4,list);b.update(upper.data(),bare.data(),f.data(),frame_w,t,assets,icons,ram.data());
     w32(menu+4,0);b.update(upper.data(),bare.data(),f.data(),frame_w,t,assets,icons,ram.data());CHECK(b.why==15 && !b.manual);} // B: the menu comes back
    std::vector<uint32_t> alone,hand;viewer_jobs::roster_scene(alone,f.data(),frame_w);
    {
        namespace su=viewer_selected_unit;namespace fr=viewer_fitting_room;
        const viewer_monument::Layouts none;viewer_clan::Layout h;
        const auto lang=dev_game_language::Language::english;
        CHECK(su::draw_roster(hand,h,t,assets,icons,upper.data(),bare.data(),f.data(),frame_w,none,lang,su::Roster::manual) && h.pieces.empty());
        // The very page of the roster, but for its buttons: no Select, no Item List.
        auto tab=bare;
        for(int x=160;x<256;++x){tab[177*256+x]=fr::c_tab_edge;tab[178*256+x]=fr::c_tab_light;tab[182*256+x]=fr::c_tab_body;
            tab[189*256+x]=fr::c_tab_shade;tab[190*256+x]=fr::c_tab_black;}
        std::vector<uint32_t> roster_page;
        CHECK(!su::draw_roster(roster_page,h,t,assets,icons,upper.data(),bare.data(),f.data(),frame_w,none,lang));
        CHECK(su::draw_roster(roster_page,h,t,assets,icons,upper.data(),tab.data(),f.data(),frame_w,none,lang));
        int gone=0,panels=0;
        for(size_t i=0;i<hand.size();++i){
            const int x=static_cast<int>(i%384),y=static_cast<int>(i/384);
            const auto in=[&](viewer_clan::Rect r){return x>=r.x && x<r.x+r.w+2 && y>=r.y && y<r.y+r.h+2;};
            const bool button=in(su::roster_pills.select) || in(su::roster_pills.items);
            if(button){CHECK(hand[i]==alone[i]);gone+=roster_page[i]!=alone[i];}else CHECK(hand[i]==roster_page[i]);
            panels+=hand[i]!=alone[i];
        }
        CHECK(gone>1000 && panels>25000);
    }
    int left=v.room().grown;
    for(int i=0;i<16;++i){
        tick(bare);CHECK(v.visible && v.why==16 && !v.interactive && v.canvas==hand && v.hits.pieces.empty());
        CHECK(v.room().grown<=left && left-v.room().grown<=4);left=v.room().grown;
    }
    CHECK(left==0);
    {auto low=bare;low[5*256+231]=0xe7a634;tick(low);
     CHECK(v.visible && v.interactive && v.button_at(230,205)==DEV_BUTTON_B && v.button_at(180,60)==0 && v.button_at(150,188)==0 && v.canvas==hand);
     CHECK(touch(43+150,24+80).x==150 && touch(60,100).x<0 && touch(300,50).x<0); // a unit; the stats; EQUIPMENT
     {auto wordy=v;auto big=t;std::fill(big.job_name,big.job_name+sizeof(big.job_name)-1,'W');std::fill(big.name,big.name+sizeof(big.name)-1,'W');
      wordy.update(upper.data(),low.data(),f.data(),frame_w,big,assets,icons,ram.data());
      int off=0;for(size_t i=0;i<alone.size();++i)if(wordy.canvas[i]!=alone[i]){CHECK(static_cast<int>(i%384)>=208 && static_cast<int>(i%384)<264 && i/384>=196);++off;}
      CHECK(wordy.why==16 && off>200 && wordy.button_at(230,205)==DEV_BUTTON_B);} // never the page before it, held
     // The hand on a place behind the stats panel: the formation steps aside for it and the page stands still.
     {
        namespace su=viewer_selected_unit;
        constexpr uint32_t bench_list=0x0203f200,unit=0x0203f300;
        const auto put_unit_at=[&](int bench,int slot){w8(unit+0x6e,static_cast<uint8_t>(slot));w8(unit+0x6f,static_cast<uint8_t>(2*bench+2));
            w16(unit+0x24,static_cast<uint16_t>(480-32*bench+16*slot));w16(unit+0x26,static_cast<uint16_t>(272+16*bench+8*slot));};
        w32(party+0x7c,bench_list);w32(unit,t.unit.record);
        for(uint32_t i:{1u,2u,3u})w32(bench_list+4*i,unit+0x100*(4-i)); // other units first, then the one in the hand
        w32(bench_list+16,unit);w32(bench_list+20,0);
        const viewer_shop::Ram r{ram.data()};
        for(int b=0;b<4;++b)for(int s=0;s<6;++s){put_unit_at(b,s);CHECK(su::hand_place(r,t.unit.record)==6*b+s && su::behind_stats(6*b+s)==(b==3 && s<2));}
        CHECK(su::hand_place(r,t.unit.record+4)==-1);                      // another unit's entry
        w16(unit+0x24,481);CHECK(su::hand_place(r,t.unit.record)==-1);     // not on a place
        put_unit_at(2,0);w8(unit+0x6f,7);CHECK(su::hand_place(r,t.unit.record)==-1);
        const int full=su::side_for(su::stats_panel({&assets}));
        CHECK(full==28 && su::hidden_left+full==su::roster_stats.x+su::roster_stats.w+2); // clear of the panel and its shadow
        put_unit_at(2,0);tick(low);CHECK(v.room()==scene_room::Room{});
        put_unit_at(3,0);int was=0,most=0;
        for(int i=0;i<8;++i){tick(low);const int now=v.room().side;CHECK(now>=was && now-was<=6 && v.canvas==hand && v.why==16);was=now;most=std::max(most,now);}
        CHECK(was==full && !v.room().grown);
        put_unit_at(3,1);for(int i=0;i<3;++i){tick(low);CHECK(v.room().side==full && v.canvas==hand);}   // from one to the other: no step
        // Clicks reach the same point of every unit, where it stands now; the hidden places too.
        for(int b=0;b<4;++b)for(int s=0;s<6;++s){
            const int x=194+(b?1:0)-32*b+16*s+full,y=64+16*b+8*s;const auto hit=touch(x,y);
            if((x<292 || y>=110) && (x<268 || y<134))CHECK(hit.x==x-full-43 && hit.y==192+y-24);
        }
        // Back, and half way there again: from where it stands, never a jump.
        put_unit_at(2,1);
        for(int i=0;i<4;++i){
            tick(low);
            const int now=v.room().side;
            CHECK(now<=was && was-now<=6);
            was=now;
        }
        CHECK(was>0 && was<full);
        put_unit_at(3,0);
        for(int i=0;i<4;++i){
            tick(low);
            const int now=v.room().side;
            CHECK(now>=was && now-was<=6);
            was=now;
        }
        CHECK(was==full);
        // Put down there: SORT BY's own room takes over once it is as wide, and the units never go back in between.
        {auto down=v;
         w32(menu+4,list);w32(list+0x270,0x216);w32(0x021299f0,list);w16(list+0x10,170);
         int x=full;
         for(int i=0;i<16;++i){down.room_drawn=down.room();down.update(upper.data(),bare.data(),f.data(),frame_w,t,assets,icons,ram.data());
             const int now=scene_room::shift(down.room(),0).x;CHECK(down.why==15 && now>=x && now-x<=6);x=now;}
         CHECK(x==scene_room::right && down.room().side==0);w32(menu+4,0);w32(0x021299f0,0);w32(list+0x270,0x206);}
        put_unit_at(0,0);
        for(int i=0;i<10;++i){
            tick(low);
            const int now=v.room().side;
            CHECK(now<=was && was-now<=6);
            was=now;
        }
        CHECK(was==0 && v.room()==scene_room::Room{} && touch(43+150,24+80).x==150);
        w32(party+0x7c,0);
     }
     auto moved=v;auto next=t;next.unit.record+=viewer_fitting_room::unit_record_size; // the hand passes another unit
     moved.update(upper.data(),low.data(),f.data(),frame_w,next,assets,icons,ram.data());CHECK(moved.visible && moved.why==16);}
    w32(menu+4,list);w32(list+0x270,0x216);w32(0x021299f0,list);
    left=0;
    for(const int x:{256,240,224,208,192,176,170,170,170,170,170,170,170,170}){
        w16(list+0x10,static_cast<uint16_t>(x));tick(bare);CHECK(v.visible && v.why==15 && v.panel_grown()>=left && v.panel_grown()-left<=4);left=v.panel_grown();
        CHECK(ink_in(78,130,188,34,0x124d61)==0 && v.button_at(145,60)==0 && gold(85,150)==0);
    }
    CHECK(left==20 && v.interactive);
    w32(0x021299f0,0);w32(list+0x270,0x206);
    for(const int x:{170,186,202,218,234,250}){w16(list+0x10,static_cast<uint16_t>(x));tick(bare);CHECK(v.visible && v.why==15);}
    w32(menu+4,0);tick(bare);
    menu_back();CHECK(v.canvas==page);
    // Another language's windows are as wide as its names: 98 for the command list, 110 for SORT BY (Spanish).
    {const auto one=viewer_selected_unit::read({ram.data()});
     w32(menu+0x14,0x00640062);w16(menu+0x10,158);const auto two=viewer_selected_unit::read({ram.data()});
     CHECK(one.visible && one.interactive && one.rest==156 && two.visible && two.interactive && two.rest==158);
     w16(menu+0x10,156);CHECK(!viewer_selected_unit::read({ram.data()}).visible);w32(menu+0x14,0x00640064);
     const auto next_node=r32(menu+4);
     w32(menu+4,list);w32(list,menu);w32(list+4,0);w32(list+0x270,0x216);w32(0x021299f0,list);w32(list+0x14,0x0094006e);w16(list+0x10,146);
     const auto s=viewer_selected_unit::read_layer({ram.data()});
     CHECK(s.kind==viewer_selected_unit::Layer::Kind::sort && s.interactive && s.size==viewer_prompt::full && s.rest==146);
     w32(list+0x14,0x00940056);w16(list+0x10,170);w32(menu+4,next_node);w32(0x021299f0,menu);}
    // Dismiss Unit: the same page under the question, which grows and shrinks with the game's window.
    w32(menu+0x68c,0x04040505);tick(lower);
    const auto leave=v.canvas;
    // That page with the words closed and without Item List, as the first question leaves it.
    std::vector<uint32_t> shut;
    const auto closed_leave=[&]{auto c=leave;if(shut.empty())shut=v.canvas;for(int y=0;y<216;++y)for(int x=0;x<384;++x)if(heading(x,y) || (y>=99 && y<164 && x>=78 && x<268))c[static_cast<size_t>(y*384+x)]=shut[static_cast<size_t>(y*384+x)];return c;};
    const auto grown=[&]{return std::count(v.canvas.begin(),v.canvas.end(),0x247d86u);};
    w32(targets,0);w32(0x021299f0,0);w16(menu+0x10,256);w32(menu+0x270,0x600);w32(menu+4,0);tick(bare);CHECK(v.canvas==leave);
    w32(menu+4,ask);w32(ask,menu);w32(ask+0x270,0x66);w32(ask+0x288,0);
    auto before=grown();
    w32(ask+0x10,0x00100013);w32(ask+0x14,0x004800da);w32(ask+0x320,0x00140010); // the answers' places can have a gap
    for(const int size:{768,1536,2304,3072,3840}){w16(ask+0x1a8,static_cast<uint16_t>(size));tick(bare);CHECK(v.visible && !v.interactive && grown()>before);before=grown();}
    auto asked=bare;
    for(int k=0;k<4;++k)for(int x=26+(k>1?14:0);x<60;++x)asked[static_cast<size_t>((24+16*k)*256+x)]=0xcfe7df; // two lines, two answers
    asked[57*256+30]=0xffcf55;
    w16(ask+0x1a8,4096);w32(ask+0x270,0x76);w32(ask+0x288,7);w16(ask+0x31c,1);w32(0x021299f0,ask);tick(asked);
    CHECK(v.visible && v.interactive);
    for(int k=0;k<4;++k)CHECK(v.canvas[static_cast<size_t>((100+24-18+16*k)*384+51+45-21)]==0xcfe7df);
    CHECK(v.canvas[static_cast<size_t>((100+57-18)*384+51+30-21)]==0xffcf55);
    for(int y=0;y<98;++y)for(int x=0;x<384;++x)CHECK(heading(x,y) || v.canvas[static_cast<size_t>(y*384+x)]==leave[static_cast<size_t>(y*384+x)]); // whose page it is
    CHECK(touch(80,140).y>=192+52 && touch(80,140).y<192+68 && touch(80,156).y>=192+68 && touch(80,110).x<0);
    w32(ask+0x288,4);
    for(const int size:{3328,1792,256}){w16(ask+0x1a8,static_cast<uint16_t>(size));tick(bare);CHECK(v.visible && !v.interactive);}
    w32(menu+4,0);w32(0x021299f0,0);tick(bare);CHECK(v.visible && v.canvas==closed_leave());
    // Yes: the unit's farewell slides in from the left edge, a bubble in the game's picture, with the page still up.
    for(int i=0;i<20;++i){tick(bare);CHECK(v.visible && v.canvas==closed_leave());}
    w32(menu+4,ask);w32(ask+0x270,6);w8(ask+0x318,0);w32(ask+0x320,0);w32(ask+0x14,0x004000c8);
    for(const int x:{-104,-32,0}){
        auto low=bare;
        for(int y=131;y<188;++y)for(int k=0;k<200+x;++k)low[static_cast<size_t>(y*256+k)]=k>=198+x?0x5d341cu:0xc79e65u;
        w32(ask+0x10,0x00800000u|(static_cast<uint32_t>(x)&0xffffu));tick(low);
        CHECK(v.visible && v.interactive==(x==0));
        CHECK(v.messages.has(ask)); // it waits for a button: unnamed, both DS screens would come up over this page
        const auto none=closed_leave();
        for(int y=0;y<216;++y)for(int k=0;k<384;++k){
            const bool in=y>=155 && y<212 && k<200+x;
            CHECK(v.canvas[static_cast<size_t>(y*384+k)]==(in?low[static_cast<size_t>((y-24)*256+k)]:none[static_cast<size_t>(y*384+k)]));
        }
    }
    CHECK(touch(80,180).x==80 && touch(80,180).y==192+156 && touch(80,60).x<0);
    {   // As wide as its words: 236 in Spanish. Whole, and nothing right of it.
        auto other=v;auto low=bare;
        for(int y=131;y<188;++y)for(int k=0;k<236;++k)low[static_cast<size_t>(y*256+k)]=k>=234?0x5d341cu:0xc79e65u;
        w32(ask+0x14,0x004000ec);
        other.update(upper.data(),low.data(),f.data(),frame_w,t,assets,icons,ram.data());
        CHECK(other.visible && other.interactive && other.why==15);
        const auto none=closed_leave();
        for(int y=0;y<216;++y)for(int k=0;k<384;++k){
            const bool in=y>=155 && y<212 && k<236;
            CHECK(other.canvas[static_cast<size_t>(y*384+k)]==(in?low[static_cast<size_t>((y-24)*256+k)]:none[static_cast<size_t>(y*384+k)]));
        }
        // The roster without its (X) tab holds the page only while no window is there.
        w32(ask+0x14,0x003000ec);
        other.update(upper.data(),low.data(),f.data(),frame_w,t,assets,icons,ram.data());
        CHECK(!other.visible && !other.leaving && !other.holding_parent && other.hits.pieces.empty());
        w32(ask+0x14,0x004000c8);
    }
    // The bubble is gone and the game shows the next unit, 14 pictures before the command list: the page is the next
    // unit's at once, without the words of the one that left.
    {
        auto gone=v;auto next=t;next.unit.record+=viewer_fitting_room::unit_record_size;next.unit.hp=next.unit.hp>1?next.unit.hp/2:next.unit.max_hp;
        w32(menu+4,0);
        for(int i=0;i<14;++i){
            gone.update(upper.data(),bare.data(),f.data(),frame_w,next,assets,icons,ram.data());
            CHECK(gone.visible && !gone.interactive && gone.why==15 && gone.canvas!=closed_leave() && !gone.description.ok());
        }
        w32(menu+4,ask);
    }
    // A window this page does not know is never covered.
    w32(ask+0x14,0x003000c8);tick(bare);
    CHECK(!v.visible && !v.interactive && v.hits.pieces.empty());
    // Another unit with R: the list stands without focus while the description is written anew. The page goes on: the old
    // words are gone at once with the game's, and an empty box is no reason to drop it.
    {
        auto flip=v;
        const auto go=[&](const std::vector<uint32_t>& low){flip.update(upper.data(),low.data(),f.data(),frame_w,t,assets,icons,ram.data());};
        w32(menu+0x68c,0x03030505);w32(menu+4,desc);w32(desc+0x270,0x1066);w32(desc+0x288,2);w32(menu+0x270,0x616);w16(menu+0x10,156);
        w32(0x021299f0,menu);go(lower);CHECK(flip.visible && flip.interactive);
        const auto with_words=flip.canvas;
        w32(0x021299f0,0);w32(menu+0x270,0x606);w32(desc+0x288,1);go(bare);
        CHECK(flip.visible && !flip.interactive && flip.canvas!=with_words);
        const auto blank=flip.canvas;
        w32(desc+0x288,2);go(bare);CHECK(flip.visible && flip.canvas==blank);
        go(lower);CHECK(flip.visible && !flip.interactive && flip.canvas==with_words);
        w32(desc+0x270,0x1067);go(bare);CHECK(flip.why==10 && flip.canvas==with_words);   // A or B: that window closes
        w32(desc+0x270,0x1066);
        // X for the Item List (2454-2459): the list leaves with the focus while the description closes. Our box closes with
        // it and stays away while the list waits outside, instead of standing there empty until the Item List comes.
        w32(menu+0x270,0x616);w32(0x021299f0,menu);go(lower);CHECK(flip.interactive && flip.canvas==with_words);
        const auto wide_box=[&]{
            const Rect b=viewer_selected_unit::words_box;const int row=b.y+b.h/2;int n=0;
            for(int x=b.x;x<b.x+b.w;++x)n+=flip.canvas[static_cast<size_t>(row*384+x)]==0x124d61u;
            return n;
        };
        int size=wide_box();CHECK(size>100);
        w32(desc+0x270,0x1067);
        for(const auto& m:{std::array<int,2>{2560,188},{1792,204},{1024,220},{256,236}}){
            w16(desc+0x1a8,static_cast<uint16_t>(m[0]));w16(menu+0x10,static_cast<uint16_t>(m[1]));go(bare);
            CHECK(flip.visible && !flip.interactive && flip.why==11);
            const int now=wide_box();CHECK(now<size);CHECK(now<=188*m[0]/4096);size=now;
        }
        CHECK(size==0);
        w32(menu+4,0);w16(menu+0x10,252);go(bare);CHECK(flip.visible && flip.why==11 && wide_box()==0);
        w16(menu+0x10,256);w32(menu+0x270,0x610);go(bare);CHECK(flip.why==14 && flip.holding_parent && wide_box()==0);
        // In French the list is narrower and out while the description is still at 256 (2454-2458): it closes all the same.
        w32(menu+4,desc);w32(desc+0x270,0x1066);w16(desc+0x1a8,4096);w32(menu+0x270,0x616);w16(menu+0x10,156);go(lower);
        CHECK(flip.interactive && flip.canvas==with_words);
        w32(desc+0x270,0x1067);size=wide_box();
        for(const auto& m:{std::array<int,2>{2560,211},{1792,227},{1024,243},{256,256}}){
            w16(desc+0x1a8,static_cast<uint16_t>(m[0]));w16(menu+0x10,static_cast<uint16_t>(m[1]));
            if(m[1]==256)w32(menu+0x270,0x610);
            go(bare);CHECK(flip.visible && !flip.interactive && flip.hits.pieces.empty() && flip.why==11 && wide_box()<size);size=wide_box();
        }
        CHECK(size==0);
        // Its last picture before the Item List has Select in its place: there it can no longer move (2458).
        const auto near_end=flip.canvas;
        w32(menu+4,0);go(bare);CHECK(flip.visible && !flip.interactive && flip.why==11 && wide_box()==0 && flip.canvas!=near_end);
        const auto at_end=flip.canvas;
        go(bare);CHECK(!flip.visible && flip.why==14 && flip.holding_parent && flip.canvas==at_end);
        // Back on the page the words are there again, in their whole box.
        w32(menu+4,desc);w32(desc+0x270,0x1066);w16(desc+0x1a8,4096);w32(menu+0x270,0x616);w16(menu+0x10,156);go(lower);
        CHECK(flip.interactive && flip.canvas==with_words);
        w16(desc+0x1a8,0);
    }
    // Nor does the page stay for ever when nothing comes: Manual Sort's then.
    w32(menu+0x68c,0x03030505);w32(menu+4,desc);w32(menu+0x270,0x616);w16(menu+0x10,156);w32(0x021299f0,menu);tick(lower);CHECK(v.visible);
    menu_away(3);
    int kept=0;while(kept<60){tick(bare);if(v.why!=15)break;++kept;}
    CHECK(kept>=9 && kept<=31 && v.why==16 && !v.interactive);
    // After Manual Sort SORT BY brings the menu's page back.
    w32(menu+4,list);w32(list+4,0);w32(list+0x270,0x216);w16(list+0x10,170);w32(0x021299f0,list);tick(bare);
    CHECK(v.visible && v.interactive && v.why==15);
    std::fill(ram.begin(),ram.end(),0);
}
// The battle's wide Unit Info panel. English: exactly the panel without words from the game. French and Spanish: the same
// panel, bars and tags, all text in the game's letters, one column of numbers, long names whole.
// A unit that asks to join after a battle is in no place of the roster. Its values were missing: neither its stats nor its
// equipment nor its abilities were on the page. The DS has no button for it, so the page has none either.
static void test_a_recruit_has_its_page() {
    namespace unit_menu = viewer_selected_unit;
    build_ram();
    constexpr uint32_t recruit = viewer_fitting_room::recruit_addr;
    std::copy_n(ram.begin() + (rec - ram_base), viewer_fitting_room::unit_record_size, ram.begin() + (recruit - ram_base));
    constexpr uint32_t manager = 0x02033000;
    constexpr uint32_t party = 0x0203c000;
    constexpr uint32_t roster = 0x0203c010;
    set_open_part_count(w32, 7);
    w32(viewer_parts::list + 3 * 4, party);
    w32(party, viewer_unit_pages::menu[3]);
    w32(viewer_parts::list + 4 * 4, roster);
    w32(roster, viewer_unit_pages::menu[4]);
    w32(0x021299ec, manager); // no window of the game is open
    w32(manager, 0);
    w32(0x021299f0, 0);

    viewer_law::Assets assets;
    font(assets);
    const IconMemory icons;
    const std::vector<uint32_t> upper(256 * 192, 0);
    const std::vector<uint32_t> lower(256 * 192, 0); // without the (X) tab
    const auto wide = frame();
    UnitTracker t = tracker();
    t.step = viewer_fitting_room::Step::choose_unit;
    t.fade = 256;
    unit_menu::View view;
    const auto show = [&] {
        view.update(upper.data(), lower.data(), wide.data(), frame_w, t, assets, icons, ram.data());
    };
    show();
    CHECK(!view.visible); // a unit of the roster waits for the tab

    t.unit = viewer_fitting_room::read_unit({ram.data()}, recruit);
    CHECK(t.unit.ok && t.unit.roster && t.unit.is_recruit);
    CHECK(!viewer_fitting_room::read_unit({ram.data()}, rec).is_recruit);
    show();
    CHECK(view.visible && view.hits.pieces.empty());

    std::vector<uint32_t> scene;
    viewer_jobs::roster_scene(scene, wide.data(), frame_w);
    const auto changed_in = [&](viewer_clan::Rect area) {
        int count = 0;
        for (int y = area.y; y < area.y + area.h; ++y) {
            for (int x = area.x; x < area.x + area.w; ++x) {
                const auto i = static_cast<size_t>(y * viewer_clan::width + x);
                count += view.canvas[i] != scene[i];
            }
        }
        return count;
    };
    CHECK(changed_in(unit_menu::roster_header) > 0);
    CHECK(changed_in(unit_menu::roster_stats) > 0);
    CHECK(changed_in(unit_menu::roster_gear) > 0);
    CHECK(changed_in(unit_menu::roster_skills) > 0);
    const auto pills = unit_menu::roster_pills;
    for (const auto button : {pills.select, pills.items, pills.back}) {
        CHECK(changed_in(button) == 0);
        CHECK(view.button_at(button.x + button.w / 2, button.y + button.h / 2) == 0);
    }
}
// "View Equipment" of such a unit: we have no page for it, so both DS screens stay up, and only then.
static void test_both_screens_show_the_equipment_of_a_recruit() {
    namespace pages = viewer_unit_pages;
    build_ram();
    constexpr uint32_t first_part = 0x0203d000;
    constexpr uint32_t part_size = 0x100;
    constexpr uint32_t record = 0x0203e000;
    constexpr uint32_t buttons = first_part + 5 * part_size;
    constexpr uint32_t help_line = 0x20;
    constexpr uint32_t unit_menu_line = 0x23;
    set_open_part_count(w32, 6);
    for (uint32_t i = 0; i < pages::menu.size(); ++i) {
        w32(viewer_parts::list + 4 * i, first_part + i * part_size);
        w32(first_part + i * part_size, pages::menu[i]);
    }
    w32(first_part + 3 * part_size + 0x7c, record);
    w32(record + 0xc4, first_part + 3 * part_size);
    w32(viewer_parts::list + 4 * 5, buttons);
    w32(buttons, pages::button_line);
    w32(buttons + 0x7c, help_line);
    w32(first_part + 2 * part_size + pages::first_line + 4 * pages::page_line, buttons);
    constexpr uint32_t stands = 7;
    constexpr uint32_t is_left_behind = 3;
    const auto is_inside = [] { return viewer_selected_unit::is_inside_recruit({ram.data()}); };
    w32(buttons + 0x78, stands);
    w32(viewer_fitting_room::unit_ptr_addr, rec);
    CHECK(!is_inside()); // a unit of the clan has a page of ours there
    w32(viewer_fitting_room::unit_ptr_addr, viewer_fitting_room::recruit_addr);
    CHECK(is_inside());
    w32(buttons + 0x7c, unit_menu_line);
    CHECK(!is_inside());
    w32(buttons + 0x7c, help_line);
    w32(buttons + 0x78, is_left_behind);
    CHECK(!is_inside()); // back in the Unit Menu
}
static void test_battle_panel(){
    using dev_game_language::Language;
    namespace room=viewer_fitting_room;
    build_ram();
    viewer_law::Assets assets;font(assets);
    auto t=tracker();t.step=room::Step::choose_unit;
    const int pw=192,w=room::wide_page_w(pw),h=room::wide_page_h;
    const auto draw=[&](const viewer_law::Assets* a){
        std::vector<uint32_t> c(static_cast<size_t>(w)*h,0);room::render_wide(t,c.data(),pw,nullptr,nullptr,nullptr,a);return c;
    };
    std::vector<uint32_t> plain(static_cast<size_t>(w)*h,0);room::render_wide(t,plain.data(),pw);
    CHECK(draw(nullptr)==plain);
    assets.words.language=Language::english;CHECK(draw(&assets)==plain);
    const auto adv=[&](const char* s){return room::wide_words::Pen{nullptr,0,0,assets}.width(s);};
    // The last column in `ink` within a block.
    const auto last=[&](const std::vector<uint32_t>& c,int x0,int x1,int y0,int y1,uint32_t ink){
        int e=-1;for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x)if(c[static_cast<size_t>(y)*w+x]==ink)e=std::max(e,x);return e;
    };
    for(const auto l:{Language::french,Language::spanish}){
        assets.words.language=l;
        int longest=0;
        for(const auto word:{viewer_words::attack,viewer_words::magick,viewer_words::resistance})longest=std::max(longest,adv(assets.words[word]));
        int column=-1;
        for(const int value:{8,88,888}){
            for(int& v:t.unit.internal)v=value*4;
            for(auto& e:t.equipment)e.stat={};
            const auto c=draw(&assets);
            for(int row=5;row<8;++row){ // defense, magick, resistance
                const int y=room::page_columns_y+row*room::page_row,e=last(c,0,pw,y,y+9,room::c_page_value);
                if(column<0)column=e;
                CHECK(e==column && e-adv("888")>7+longest && e<pw-4);
            }
            // The portrait, the bars and the right column's lines are the English panel's.
            for(int y=0;y<h;++y)for(int x=0;x<w;++x){
                const uint32_t p=plain[static_cast<size_t>(y)*w+x],q=c[static_cast<size_t>(y)*w+x];
                if(p==room::c_portrait_ring || p==room::c_hp_fill || p==room::wide_outline || p==room::wide_clear)CHECK(p==q);
            }
        }
        // A name of 31 letters ends whole inside the panel.
        std::snprintf(t.equipment[0].name,sizeof t.equipment[0].name,"%s","An Authored Long Shield Of Test");
        const int y=room::wide_equipment_y+room::page_header_h+5,x=pw+room::wide_gap+20;
        const auto c=draw(&assets);
        CHECK(last(c,x,w,y,y+9,c_text)==x+adv(t.equipment[0].name)-2 && x+adv(t.equipment[0].name)<w-6);
        t=tracker();t.step=room::Step::choose_unit;
    }
}

int main(){
    test_battle_panel();
    test_unit_menu_layers();
    test_a_recruit_has_its_page();
    test_both_screens_show_the_equipment_of_a_recruit();
    test_roster_wrap();
    test_long_names();
    test_monument();
    test_strip_languages();
    test_background_assets();
    test_decorations();
    test_ornament_stem();
    test_scene();
    test_sheets();
    test_draw();
    test_state();
    test_dissolve();
    test_plain_roster();
    std::printf("dev_jobs_accept_card: PASS\n");
    return 0;
}
