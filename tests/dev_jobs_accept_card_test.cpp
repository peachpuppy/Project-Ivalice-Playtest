// v0.4.3: the Change Jobs accept card (runtime/dev_jobs_accept_card.hpp, via dev_jobs_cards.hpp).
// Authored data only: a made-up RAM image, a made-up font and a made-up 16:9 frame; no game data.
#include "dev_jobs_cards.hpp"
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
static void w32(uint32_t a,uint32_t v){w16(a,v&0xffff);w16(a+2,v>>16);}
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

static void test_scene(){
    const auto f=frame();
    viewer_shop_cards::Canvas c;
    accept::scene(c,f.data(),frame_w);
    CHECK(c.size()==static_cast<size_t>(viewer_jobs_cards::width)*viewer_jobs_cards::height);
    // The frame sits at the canvas's left edge, its last row on the canvas's last (owner, Dec 12: no cutoffs, no fake
    // backgrounds): frame (x, y) on canvas (x, y + 24), whole; where it does not reach, plain black, never a floor.
    const int dx=accept::scene_dx(frame_w);
    CHECK(dx==0 && accept::scene_dy==24 && dx==viewer_jobs::roster_x && accept::scene_dy==viewer_jobs::roster_y);
    for(int y=0;y<216;++y)for(int x=0;x<384;++x){
        const int sx=x-dx,sy=y-accept::scene_dy;
        const uint32_t want=sx>=0 && sx<frame_w && sy>=0?f[static_cast<size_t>(sy)*frame_w+sx]:viewer_jobs::outside_frame;
        CHECK(c[static_cast<size_t>(y)*384+x]==want);
    }
    // Floor is found by its pattern place and row colour: a long flat run (plinths, a nameplate) is never floor.
    const auto model=viewer_jobs::floor_of(f.data(),frame_w);
    for(int y=0;y<192;++y)for(int x=0;x<frame_w;++x)
        CHECK(model.is(f.data(),frame_w,x,y)==(f[static_cast<size_t>(y)*frame_w+x]==floor_at(x,y)));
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
            CHECK(slipped.is(g.data(),frame_w,x,y)==(g[static_cast<size_t>(y)*frame_w+x]==real(x,y)));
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
        page[4*256+60]=0x0082a2;page[4*256+200]=0x00598a;page[20*256+128]=0x002830; // the Unit Info page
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
                   in_column=inside(x,y,accept::vitals_box) || inside(x,y,accept::gear_box) || inside(x,y,accept::skills_box);
        CHECK(in_band || in_column);
        CHECK(x>=3 && x<=383 && y>=3 && y<=214);
        band+=in_band;column+=in_column;
        CHECK(!(x<accept::roster_right && y>=49));
    }
    CHECK(band>2000 && column>2000);
    for(int y=27+24;y<130+24;++y)for(int x=152;x<186;++x)CHECK(!changed(x,y)); // the whole beam
    // Each filled slot and ability row carries its name (ink right of the icon / tag).
    auto ink_in=[&](int x0,int y0,int x1,int y1){
        for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x)if(c[static_cast<size_t>(y)*384+x]==0xcfe7df)return true;
        return false;
    };
    for(int g=0;g<5;++g)CHECK(ink_in(accept::name_x,accept::slot_y(g),accept::name_end,accept::slot_y(g)+14));
    for(int i=0;i<4;++i)CHECK(ink_in(accept::name_x,accept::skill_y(i),accept::name_end,accept::skill_y(i)+14));
    // Rows: slots and tags 16 apart inside their boxes (a 16-row icon or tag never covers the next one).
    CHECK(accept::slot_y(0)>=accept::gear_box.y+10 && accept::slot_y(4)+16<=accept::gear_box.y+accept::gear_box.h-2);
    CHECK(accept::skill_y(0)>=accept::skills_box.y+10 && accept::skill_y(3)+16<=accept::skills_box.y+accept::skills_box.h-2);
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
    auto slot_ink=[&](int g){return ink_in(accept::name_x,accept::slot_y(g),accept::name_end,accept::slot_y(g)+14);};
    t.equipment[0]=Item{};t.equipment[3]=Item{};
    CHECK(accept::draw(c,d,accept::from_tracker(t,nullptr),nullptr,f.data(),frame_w,icons));
    CHECK(!slot_ink(0) && slot_ink(1) && slot_ink(2) && !slot_ink(3) && slot_ink(4));
    // A name wider than its place (and no game page to take the compact lettering from) is never cut.
    t.equipment[1]=read_item(Ram{ram.data()},16);
    decode(Ram{ram.data()},charset_at,items_at,16,t.equipment[1].name,name_cap);
    sheet=accept::from_tracker(t,nullptr);
    CHECK(!accept::fits_all(d,sheet,nullptr) && !accept::draw(c,d,sheet,nullptr,f.data(),frame_w,icons));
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
    CHECK(s.visible && s.accept_phase==0 && s.shown==1 && s.hits.pieces.empty());
    s.changing_job=true;
    tick();
    CHECK(s.visible && s.accept_phase==1 && s.hits.pieces.empty() && s.key_at(320,200)==0 && s.key_at(250,200)==0);
    const auto first=s.canvas;
    // The record changes mid-beam; the Tracker (the game's page) has not: the picture stays the same.
    w8(rec+0x06,4);w16(rec+0x44,0);w16(rec+0x46,0);w16(rec+0x4A,0);
    tick();
    CHECK(s.visible && s.accept_phase==1 && s.canvas==first);
    // A sheet that cannot fit stands the card down for the rest of this change (no flicker back).
    const auto kept=t.equipment[1];
    t.equipment[1]=read_item(Ram{ram.data()},16);
    decode(Ram{ram.data()},charset_at,items_at,16,t.equipment[1].name,name_cap);
    tick();CHECK(!s.visible && s.accept_phase==2);
    t.equipment[1]=kept;
    tick();CHECK(!s.visible && s.accept_phase==2);
    // The JOBS list slides back in: the change is over.
    for(int x=65;x<256;x+=2){lower[38*256+x]=0x0c1424;lower[39*256+x]=0x55c7d7;lower[40*256+x]=0x2486a6;}
    tick();
    CHECK(!s.changing_job && s.accept_phase==0);
    s.reset();CHECK(!s.accept_declined && s.accept_phase==0 && !s.edge_left());
    // The game's left-edge pieces move to the 16:9 edge from the question's last closing frame (answered Yes),
    // so the first accept frame already has them there; not while it is still closing, not after Cancel.
    std::fill(lower.begin(),lower.end(),0);
    constexpr uint32_t manager=0x02033000,node=0x02034000;
    w32(0x021299ec,manager);w32(manager,node);w32(node,0);w32(node+4,0);w32(0x021299f0,node);
    w32(node+0x274,node);w32(node+0x270,0x76);w32(node+0x288,4);w8(node+0x318,2);w16(node+0x320,16);w16(node+0x322,17);
    auto closing=[&](int scale,int choice){
        w16(node+0x1a8,static_cast<uint16_t>(scale));
        s.prior_choice=choice;tick();
        return s.edge_left();
    };
    tick();
    CHECK(viewer_jobs_cards::dialog(Ram{ram.data()}).kind==viewer_jobs_cards::Overlay::confirm);
    CHECK(!closing(1792,0));                 // still closing for more than two frames
    w16(node+0x1a8,256);CHECK(viewer_jobs_cards::dialog(Ram{ram.data()}).closing_last);
    CHECK(closing(1024,0));                  // two frames before the box is gone (the move reaches picture N+2)
    CHECK(closing(256,0));                   // last closing frame after Yes
    CHECK(!closing(256,1));                  // Cancel
    w32(node+0x288,7);CHECK(!closing(256,0));// open, not closing
    // B (cancel) with the cursor on Yes (spare build 67 jobsnoyes): the box closes the same way, but nothing changes;
    // the game's held buttons show B while it closes. No edge move, and no accept card once the box is gone.
    w32(node+0x288,4);w16(0x02125fe4,2);
    CHECK(!closing(1024,0) && !closing(256,0) && s.cancelled);
    w16(0x02125fe4,0);CHECK(!closing(256,0));                  // B released: still the cancelled question
    w32(0x021299ec,0);w32(0x021299f0,0);tick();
    CHECK(!s.changing_job && !s.edge_left() && s.accept_phase==0);
    // The next question (open, nothing held) clears it; A on Yes moves the pieces again.
    w32(0x021299ec,manager);w32(0x021299f0,node);w32(node+0x288,7);w16(node+0x31c,0);
    s.prior_choice=0;tick();CHECK(!s.cancelled);
    w32(node+0x288,4);w16(0x02125fe4,1);CHECK(closing(1024,0));
    w16(0x02125fe4,0);
    w32(0x021299ec,0);w32(0x021299f0,0);
    s.prior_choice=-1;s.changing_job=true;tick();CHECK(s.edge_left());
    s.reset();CHECK(!s.edge_left());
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
        CHECK(!(x<accept::roster_right && y>=49));             // never over the roster or the beam
    }
    CHECK(figure_px>100 && disc_px>100 && ornament_px>100);
    // Every stat label and digit is drawn over the figure, never under it.
    for(int y=20;y<=44;++y)for(int x=accept::figure_x;x<=accept::band_right;++x){
        const uint32_t p=a[static_cast<size_t>(y)*384+x];
        if(p==0xcfe7df || p==0x61fbfb)CHECK(b[static_cast<size_t>(y)*384+x]==p);
    }
}

static void test_roster_wrap(){
    namespace up=viewer_jobs_cards::unit_page;
    viewer_law::Assets assets;font(assets);
    const viewer_clan::DrawData d{&assets};
    constexpr viewer_layout::Rect gear{292,7,91,94},skills{270,134,113,78};
    accept::Sheet s{};
    s.item.fill(1);
    s.item_name.fill("Arbitrary Clothing"); // 71 pixels in the synthetic font
    up::GearWrap wrap;
    CHECK(!up::names_fit(d,s,nullptr,gear,1,skills,1));
    CHECK(up::names_fit(d,s,nullptr,gear,1,skills,1,&wrap));
    CHECK(wrap.extra==30 && wrap.split[0]==9 && wrap.split[4]==9);
    viewer_shop_cards::Canvas c(384*216,0);
    up::gear(c,d,s,nullptr,IconMemory{},gear,1,true,&wrap);
    CHECK(c[19*384+312]==0xcfe7df && c[118*384+312]==0xcfe7df);
    for(int y=134;y<216;++y)for(int x=292;x<384;++x)CHECK(!c[y*384+x]);
    CHECK(up::gear_break(d,"Arbitrary-Clothing",67)==10);
    CHECK(!up::gear_break(d,"ABCDEFGHIJKLMNOPQR",67));
    s.item_name.fill("Short");
    CHECK(up::names_fit(d,s,nullptr,gear,1,skills,1,&wrap) && !wrap.extra);
    s.item_name[1]="Arbitrary Clothing";s.page=true;
    std::vector<uint32_t> page(256*192,0);
    page[31*256+154+66]=0xcbe3db;
    CHECK(up::names_fit(d,s,page.data(),gear,1,skills,1,&wrap) && !wrap.extra);
    page[31*256+154+70]=0xcbe3db;
    CHECK(up::names_fit(d,s,page.data(),gear,1,skills,1,&wrap) && wrap.extra==6);
}

int main(){
    test_roster_wrap();
    test_background_assets();
    test_decorations();
    test_scene();
    test_sheets();
    test_draw();
    test_state();
    test_dissolve();
    test_plain_roster();
    std::printf("dev_jobs_accept_card: PASS\n");
    return 0;
}
