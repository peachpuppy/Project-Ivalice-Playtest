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
int main(){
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
    CHECK(t.now(0)==4 && t.now(1)==55 && t.now(2)==25+20 && t.now(3)==20+10 && t.now(4)==10 && t.now(5)==15); // the game's order: Evasion, Speed, Attack, Defense, Magick, Resistance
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
    {
        // A narrow panel (128 x 213, small windows): the page fits with the stats in two columns;
        // each stat word stays whole in its half beside a two-digit value.
        struct {int pw,ph;} L{128,213};
        CHECK(!viewer_fitting_room::two_column_page(L.pw,L.ph));
        const viewer_fitting_room::InfoFit f=viewer_fitting_room::info_fit(L.ph-18-1,false,2,3,1);
        CHECK(f.two_columns && f.lh==10 && f.empty_rows);
        const int left=5,right=L.pw-5;
        const viewer_fitting_room::InfoColumns c=viewer_fitting_room::info_columns(left,right);
        for(int i=0;i<viewer_fitting_room::shown_stats;++i){
            const int x0=i%2?c.right_word:left+2,x1=i%2?right:c.left_value;
            CHECK(x0+text_w(viewer_fitting_room::stat_name[i])<=x1-text_w("99")-1);
        }
        CHECK(c.right_word-c.left_value>=3 && c.divider>c.left_value && c.divider<c.right_word); // a gap with its rule (narrow panels only)
        CHECK(!viewer_fitting_room::info_fit(400,false,2,3,1).two_columns); // a tall panel keeps one column
        CHECK(viewer_fitting_room::info_height(f,2,3,1)<=L.ph-18-1);
        // Drawn: the unit number, the EXP. run and HP bar, an A, an R and the empty P tag.
        std::vector<uint32_t> pnl(static_cast<size_t>(L.pw)*L.ph,0);
        viewer_fitting_room::render(t,pnl.data(),L.pw,L.ph);
        int number=0,exp_from=0,hp=0,tag_a=0,tag_r=0,tag_p=0;
        for(uint32_t v:pnl){number+=v==viewer_fitting_room::c_unit_number;exp_from+=v==viewer_fitting_room::c_exp_from;hp+=v==viewer_fitting_room::c_hp_fill;
            tag_a+=v==ability_tag[a_ability].fill;tag_r+=v==ability_tag[r_ability].fill;tag_p+=v==ability_tag[p_ability].fill;}
        CHECK(number>0 && exp_from>0 && hp>0 && tag_a>0 && tag_r>0 && tag_p>0);
        // No A/B bar in the unit and slot views (the game's (B) tab and the A tab on the play screen).
        int button=0;for(uint32_t v:pnl)button+=v==c_button;
        CHECK(button==0);
        // Every slot used (5 items, 4 abilities) still fits the narrow panel (item names, the weapon's
        // icon first); 4 items with all 4 abilities keep their icons.
        const int bottom=L.ph-2;
        const viewer_fitting_room::InfoFit full=viewer_fitting_room::info_fit(bottom,true,5,4,0);
        CHECK(!full.icons && full.icon_rows==2 && viewer_fitting_room::info_height(full,5,4,0)<=bottom); // two full-size icon rows
        const viewer_fitting_room::InfoFit four=viewer_fitting_room::info_fit(bottom,true,4,4,0);
        CHECK(four.icons && viewer_fitting_room::info_height(four,4,4,0)<=bottom);
    }
    // v0.4 Unit Info page (owner: fixed spots, the game's art; 1280x720 panel 192 x 320): every slot in
    // its place, all five item icons, three-digit stats whole, the eight stats in the game's order.
    {
        const Layout L=layout(1280,720);
        CHECK(viewer_fitting_room::two_column_page(L.pw,L.ph) && viewer_fitting_room::page_min_h<=L.ph);
        CHECK(viewer_fitting_room::two_column_page(layout(1920,1080).pw,layout(1920,1080).ph));
        std::vector<uint8_t> sheet(static_cast<size_t>(icon_count*icon_bytes),0x11),pal(icon_palettes*32u,0);
        ItemIcons icons;CHECK(icons.set(sheet.data(),sheet.size(),pal.data(),pal.size()));
        IconMemory mem;
        w16(rec+0x48,13);w16(rec+0x4A,12);w16(rec+0x4C,13);            // five items
        w16(rec+0x3C,996);w16(rec+0x3E,960);                           // Attack and Defense in three digits
        const uint32_t job=viewer_fitting_room::job_table_addr+3*viewer_fitting_room::job_row_size;
        w8(job+viewer_fitting_room::job_move,4);w8(job+viewer_fitting_room::job_jump,3);
        w32(viewer_fitting_room::fitting_room_step_addr,0);t.update(info.data(),scene.data(),ram.data());
        CHECK(t.unit.move==4 && t.unit.jump==3 && t.now(2)>=200);
        CHECK(viewer_fitting_room::stat_value(t.unit,move,t.equipment)==4+2); // two hats, Move +1 each
        std::vector<uint32_t> out(static_cast<size_t>(L.pw)*L.ph,0x123456u);viewer_fitting_room::IconDraws d;
        viewer_fitting_room::draw_panel(t,out.data(),L.pw,L.ph,&icons,&mem,&d);
        CHECK(d.n==5); // every item with its icon
        int stray=0;for(uint32_t v:out)stray+=v==0x123456u;
        CHECK(stray==0 && out[static_cast<size_t>(L.ph-1)*L.pw+L.pw/2]!=0); // the frame runs the full height (no black block)
        int button=0,tags=0;for(uint32_t v:out){button+=v==c_button;tags+=v==ability_tag[p_ability].fill;}
        CHECK(button==0 && tags>0); // no A/B bar; the empty P keeps its tag
        // Fewer items: the empty slots show the game's empty-slot disc, every row in the same place.
        w16(rec+0x48,0);w16(rec+0x4A,0);w16(rec+0x4C,0);t.update(info.data(),scene.data(),ram.data());
        std::vector<uint32_t> fewer(out.size(),0);viewer_fitting_room::IconDraws d2;
        viewer_fitting_room::draw_panel(t,fewer.data(),L.pw,L.ph,&icons,&mem,&d2);
        int discs=0;for(uint32_t v:fewer)discs+=v==c_bar;
        CHECK(d2.n==2 && discs>3*150);
        // The game's own pieces (authored art: every tile filled, palette colour 1 = a marker) are queued
        // as sprites and painted: tags, headers, empty-slot discs, the silhouette.
        {
            std::vector<uint8_t> tiles(static_cast<size_t>(page_art_tiles*page_art_tile_bytes),0x11),pals(page_art_palettes*32u,0);
            for(int p=0;p<page_art_palettes;++p){pals[static_cast<size_t>(p*32+2)]=0x1f;}  // colour 1 = red in every palette
            PageArt art;CHECK(art.set(tiles.data(),tiles.size(),pals.data(),pals.size()));
            std::vector<uint32_t> with(out.size(),0);viewer_fitting_room::IconDraws d3;
            viewer_fitting_room::draw_panel(t,with.data(),L.pw,L.ph,&icons,&mem,&d3,&art);
            CHECK(d3.sprite_n>=4+2+2+3+1); // 4 tags, 2+2 header halves, 3 empty discs, the silhouette
            std::vector<uint32_t> painted(out.size(),0);
            viewer_fitting_room::render(t,painted.data(),L.pw,L.ph,&icons,&mem,&art);
            int red=0;for(uint32_t v:painted)red+=v==0xff0000u;
            CHECK(red>500);
            // The medallion's head follows the unit's race (the job's race byte), as on the game's page:
            // Hume 200, Bangaa 216 ... Gria 296, every monster race 312; unknown keeps the Hume head.
            const int races[]={0,1,2,4,7,10,40},heads[]={200,200,216,248,296,312,312};
            for(int k=0;k<7;++k){
                w8(job+viewer_fitting_room::job_race,static_cast<uint8_t>(races[k])); // re-read the unit (the panel reads it on a step change)
                w32(viewer_fitting_room::fitting_room_step_addr,2);t.update(info.data(),scene.data(),ram.data());
                w32(viewer_fitting_room::fitting_room_step_addr,0);t.update(info.data(),scene.data(),ram.data());
                CHECK(t.unit.race==races[k]);
                std::vector<uint32_t> px(out.size(),0);viewer_fitting_room::IconDraws dr;
                viewer_fitting_room::draw_panel(t,px.data(),L.pw,L.ph,&icons,&mem,&dr,&art);
                int found=-1;for(int i=0;i<dr.sprite_n;++i)if(dr.sprites[static_cast<size_t>(i)].s.w==32 && dr.sprites[static_cast<size_t>(i)].s.h==32)found=dr.sprites[static_cast<size_t>(i)].s.tile;
                CHECK(found==heads[k]);
            }
            w8(job+viewer_fitting_room::job_race,0);t.update(info.data(),scene.data(),ram.data());
        }
        // The equipment's effect lines, in the game's words from the asset file (authored text).
        {
            const uint32_t cap=item_table_addr+13u*item_size;w8(cap+0x12,5); // the Cap: effect line 5
            std::vector<std::string> fx(equipment_effect_count,std::string());
            std::string line;for(char c:std::string("Equip Reflect"))line.push_back(static_cast<char>(code(c)));
            fx[4]=line;
            w16(rec+0x48,13);t.effect_texts=&fx;
            w32(viewer_fitting_room::fitting_room_step_addr,2);t.update(info.data(),scene.data(),ram.data());
            w32(viewer_fitting_room::fitting_room_step_addr,0);t.update(info.data(),scene.data(),ram.data());
            CHECK(t.effect_lines==1 && std::strcmp(t.effect_line[0].data(),"Equip Reflect")==0);
            t.effect_texts=nullptr;w8(cap+0x12,0);w16(rec+0x48,0);
        }
        // Trying an item on: the same page, the change column in the game's colours, the bar kept.
        {
            w32(viewer_fitting_room::fitting_room_step_addr,2);w32(selected_item_addr,10);t.update(info.data(),scene.data(),ram.data());
            w32(viewer_fitting_room::fitting_room_step_addr,1);w32(selected_item_addr,12);t.update(info.data(),scene.data(),ram.data());
            CHECK(t.step==Step::try_item && t.with_tried(attack)>t.now(2));
            std::vector<uint32_t> tryon(out.size(),0);
            viewer_fitting_room::render(t,tryon.data(),L.pw,L.ph);
            int up=0,bar=0;for(uint32_t v:tryon){up+=v==viewer_fitting_room::c_page_up;bar+=v==c_button;}
            CHECK(up>0 && bar>0);
            w32(viewer_fitting_room::fitting_room_step_addr,0);t.update(info.data(),scene.data(),ram.data());
        }
        w16(rec+0x3C,100);w16(rec+0x3E,82);t.update(info.data(),scene.data(),ram.data());
    }
    // Short of room for every icon, the weapon gets one first, wherever its slot (owner: weapon icons matter).
    {
        std::vector<uint8_t> sheet(static_cast<size_t>(icon_count*icon_bytes),0x11),pal(icon_palettes*32u,0);
        ItemIcons icons;CHECK(icons.set(sheet.data(),sheet.size(),pal.data(),pal.size()));
        IconMemory mem;
        w16(rec+0x44,11);w16(rec+0x46,10);t.update(info.data(),scene.data(),ram.data()); // shield first, weapon second
        CHECK(!is_weapon(t.equipment[0]) && is_weapon(t.equipment[1]));
        bool seen_one=false;
        for(int ph=120;ph<300;++ph){
            std::vector<uint32_t> out(static_cast<size_t>(128)*ph,0);viewer_fitting_room::IconDraws d;
            viewer_fitting_room::draw_panel(t,out.data(),128,ph,&icons,&mem,&d);
            if(d.n==1){seen_one=true;CHECK(d.d[0][2]==10);}
        }
        CHECK(seen_one);
        w16(rec+0x44,10);w16(rec+0x46,11);t.update(info.data(),scene.data(),ram.data());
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
    // Trying an item from the shop list: now vs with it.
    w32(viewer_fitting_room::fitting_room_step_addr,1);w32(selected_item_addr,12);
    t.update(info.data(),scene.data(),ram.data());
    CHECK(t.step==Step::try_item && t.was_id==10 && std::strcmp(t.shown.name,"Saber")==0);
    CHECK(t.with_tried(attack)==51 && t.with_tried(evasion)==5 && t.with_tried(defense)==30);
    CHECK(t.shown.ability_count==2 && std::strcmp(t.shown.job_name[1].data(),"Fencer")==0);
    // An empty slot: the tried item adds to what is worn.
    w32(viewer_fitting_room::fitting_room_step_addr,2);w32(selected_item_addr,0);
    t.update(info.data(),scene.data(),ram.data());
    CHECK(t.was_id==0);
    w32(viewer_fitting_room::fitting_room_step_addr,1);w32(selected_item_addr,13);
    t.update(info.data(),scene.data(),ram.data());
    CHECK(t.with_tried(defense)==33 && t.with_tried(attack)==45 && t.with_tried(move)==4+1);

    // The DS words fit whole beside three-digit "now" values at the smallest 16:9 window (1280x720):
    // the label ends before now_r (pw-46) minus the value and its gap.
    for(const char* s:viewer_fitting_room::stat_name)CHECK(7+text_w(s)<=layout(1280,720).pw-46-text_w("999")-2);
    CHECK(std::strcmp(viewer_fitting_room::stat_name[0],"Evasion")==0 && std::strcmp(viewer_fitting_room::stat_name[5],"Resistance")==0);
    // Drawing: frame, rows and the foot, deterministic; no writes outside the panel.
    {
        const int pw=118,ph=220;
        std::vector<uint32_t> a(static_cast<size_t>(pw)*(ph+2),0xabcdefu),b(a);
        viewer_fitting_room::render(t,a.data()+pw,pw,ph);
        viewer_fitting_room::render(t,b.data()+pw,pw,ph);
        CHECK(a==b);
        for(int x=0;x<pw;++x)CHECK(a[static_cast<size_t>(x)]==0xabcdefu && a[static_cast<size_t>((ph+1)*pw+x)]==0xabcdefu);
        int green=0,red=0;
        for(uint32_t v:a){green+=v==0x86e7aeu;red+=v==0xd73c1cu;}
        CHECK(green>0 && red==0); // Defense up (hat), nothing down
        // Small panel: still drawn, nothing outside.
        std::vector<uint32_t> s(static_cast<size_t>(96)*150,0);
        viewer_fitting_room::render(t,s.data(),96,150);
        CHECK(s[0]==0 && s[96*75+48]!=0);
    }

    // The Unit Info menu (fitting flag 0): the same tracker and panel, in the
    // game's Unit Info colours, with "Equip" for A; flag 1 again is the shop's
    // fitting room, drawn exactly as before.
    {
        const int pw=118,ph=220;
        std::vector<uint32_t> shop_panel(static_cast<size_t>(pw)*ph,0),menu_panel(shop_panel),again(shop_panel);
        CHECK(!t.unit_menu && t.step==Step::try_item);
        viewer_fitting_room::render(t,shop_panel.data(),pw,ph);
        w32(viewer_fitting_room::fitting_room_flag_addr,0);
        const uint64_t before=t.version;
        t.update(info.data(),scene.data(),ram.data());
        CHECK(t.tracking && t.unit_menu && t.version!=before && t.step==Step::try_item && t.with_tried(defense)==33);
        viewer_fitting_room::render(t,menu_panel.data(),pw,ph);
        int shop_colours=0,menu_fill=0,menu_bar=0,green=0;
        for(uint32_t v:menu_panel){shop_colours+=v==c_fill||v==c_rim||v==c_bar||v==c_outer||v==c_line;
            menu_fill+=v==0x004979u;menu_bar+=v==0x1859bau;green+=v==0x86e7aeu;}
        CHECK(shop_colours==0 && menu_fill>0 && menu_bar>0 && green>0);
        int fill=0;for(uint32_t v:shop_panel)fill+=v==c_fill;
        CHECK(fill>0);
        // v0.4: the game's item icons (authored sheet: every item a 6x6 square of colour 1),
        // beside the tried item in the learned palette, kept as they are by the Unit Info colours.
        {
            std::vector<uint8_t> sheet(static_cast<size_t>(icon_count*icon_bytes),0),pal(icon_palettes*32u,0);
            for(int id=1;id<icon_count;++id)for(int y=5;y<11;++y)for(int x=5;x<11;x+=2)
                sheet[static_cast<size_t>(id*icon_bytes+y*8+x/2)]=0x11;
            pal[2]=0xe0;pal[3]=0x03;          // palette 0, colour 1: green
            pal[32+2]=0x1f;pal[32+3]=0x00;    // palette 1, colour 1: red
            ItemIcons icons;CHECK(icons.set(sheet.data(),sheet.size(),pal.data(),pal.size()));
            IconMemory mem;mem.pal[13]=1;
            const int tall=300;
            std::vector<uint32_t> with(static_cast<size_t>(pw)*tall,0),without(with);
            viewer_fitting_room::render(t,with.data(),pw,tall,&icons,&mem);
            viewer_fitting_room::render(t,without.data(),pw,tall);
            int red=0,grn=0,plain=0;
            for(uint32_t v:with){red+=v==0xff0000u;grn+=v==0x00ff00u;}
            for(uint32_t v:without)plain+=v==0xff0000u || v==0x00ff00u;
            CHECK(t.unit_menu && red==36 && grn==0 && plain==0);
            // Too small a panel: no icons (the text rows keep their tight spacing).
            std::vector<uint32_t> small(static_cast<size_t>(96)*110,0);
            viewer_fitting_room::render(t,small.data(),96,110,&icons,&mem);
            for(uint32_t v:small)CHECK(v!=0xff0000u);
        }
        // Set Abilities (966-74 capture, campaign replay frame 20520): the game's
        // ability page replaces the drawn panel; back on the unit page it returns.
        auto abil=info;put(abil,223,55,0x101008);put(abil,247,56,0x101008);put(abil,24,75,0x182038);
        put(abil,52,75,0x08b2b2);put(abil,75,77,0x08b2b2);put(abil,29,98,0x182038);
        CHECK(viewer_fitting_room::abilities_top(abil.data()) && !viewer_fitting_room::abilities_top(info.data()));
        // v0.4 (no snapping): with the drawn page up for this unit, the layout stays and the game's own
        // ability page is shown in the panel's place; with no drawn page, the viewer's info layout shows it.
        const bool was_active=t.active;
        t.update(abil.data(),scene.data(),ram.data());
        CHECK(was_active?(t.tracking && t.active && t.set_abilities && viewer_fitting_room::shows_game_page(t)):!t.tracking);
        t.update(info.data(),scene.data(),ram.data());
        CHECK(t.tracking && t.unit_menu);
        // The foot's A label and the comparison bar differ ("Equip"/"Buy", "CHANGE TO"/"TRYING ON").
        bool foot_differs=false;
        for(int y=ph-18;y<ph-4;++y)for(int x=19;x<pw/2;++x){
            const size_t i=static_cast<size_t>(y)*pw+x;
            foot_differs|=(shop_panel[i]==c_outer)!=(menu_panel[i]==0x182038u);
        }
        CHECK(foot_differs);
        // Any other flag value keeps the fitting room's panel.
        w32(viewer_fitting_room::fitting_room_flag_addr,5);
        t.update(info.data(),scene.data(),ram.data());
        CHECK(!t.unit_menu);
        w32(viewer_fitting_room::fitting_room_flag_addr,1);
        t.update(info.data(),scene.data(),ram.data());
        viewer_fitting_room::render(t,again.data(),pw,ph);
        CHECK(!t.unit_menu && again==shop_panel);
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
    {
        std::vector<uint32_t> p(static_cast<size_t>(118)*220,0x123456u);
        viewer_fitting_room::render(t,p.data(),118,220);
        for(uint32_t v:p)CHECK(v==0);
    }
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
        CHECK(e.with_tried(evasion)-viewer_fitting_room::stat_value(e.unit,evasion,e.equipment)==e.with_tried(evasion)-(items+5)); // the base carries into try-on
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
        w32(battle_unit_list_addr+8,foe);b.update(info.data(),scene.data(),ram.data());
        CHECK(b.tracking && !b.active && !b.unit.roster && b.unit.level==7 && b.unit.unit_number==0); // nothing read yet: the game's page
        CHECK(!b.stat_known(attack) && !b.stat_known(evasion) && b.stat_known(defense) && b.stat_known(speed));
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
        CHECK(p.tracking && p.unit.roster && p.stat_known(attack) && p.active && p.value(evasion)==sv(magick));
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
    {   // v0.4 battle Unit Info as one wide panel: the page's own blocks, placed in the owner's layout.
        using namespace viewer_fitting_room;
        viewer_fitting_room::Tracker w;w.active=true;w.unit_menu=true;
        const int pw=191,ph=320,ww=wide_page_w(pw),wh=wide_page_h;
        std::vector<uint32_t> page(static_cast<size_t>(pw)*ph,0),wide(static_cast<size_t>(ww)*wh,0);
        viewer_fitting_room::render(w,page.data(),pw,ph,nullptr,nullptr,nullptr,false);viewer_fitting_room::render_wide(w,wide.data(),pw,ph);
        const uint32_t pbg=page[static_cast<size_t>(ph-3)*pw+pw/2];
        auto P=[&](int x,int y){return page[static_cast<size_t>(y)*pw+x];};
        // A block pixel matches: the page's fill became the teal fill or its soft edge, an empty slot the teal disc, the rest exact.
        auto same=[&](uint32_t wide_pixel,uint32_t page_pixel){
            if(page_pixel==page_slot_blue)return wide_pixel==wide_slot || wide_pixel==page_pixel;
            if(page_pixel!=pbg)return wide_pixel==page_pixel;
            if(wide_pixel==wide_fill)return true;
            for(int d=0;d<dev_ui_fade::steps;++d)if(wide_pixel==dev_ui_fade::mix(wide_bevel,wide_fill,dev_ui_fade::weights[d]))return true;
            return false;
        };
        auto W=[&](int x,int y){return wide[static_cast<size_t>(y)*ww+x];};
        const int half=pw/2,right=pw+wide_gap;
        bool header=true,stats=true,equip=true,abil=true;
        const int b=wide_border;
        for(int y=4;y<page_columns_y;++y)for(int x=4;x<pw-b;++x)header&=same(W(x,y),P(x,y));
        for(int y=0;y<page_columns_h && page_columns_y+y<wh-4;++y)for(int x=4;x<half-1;++x)stats&=same(W(x,page_columns_y+y),P(x,page_columns_y+y));
        for(int y=3;y<page_columns_h+2;++y)for(int x=0;x<pw-b-half-2;++x)equip&=same(W(right+x,1+y),P(half+2+x,page_columns_y-2+y));
        for(int y=0;y<page_min_h-page_abilities_y && page_columns_h+5+y<wh-4;++y)for(int x=0;x<pw-2*b && right+x<ww-4;++x)
            abil&=same(W(right+x,page_columns_h+5+y),P(b+x,page_abilities_y+y));
        CHECK(header && stats && equip && abil && ww==2*pw+wide_gap && wh==page_columns_y+page_columns_h+4);
        // The UNIT MENU card's frame: rounded corners not drawn, outline, bevel; no page fill left.
        // Framed on the free sides only (top, right): the left and bottom touch the field's edges.
        CHECK(W(ww-1,0)==wide_clear && W(ww-5,0)==wide_clear && W(ww-6,0)==wide_outline && W(ww-1,5)==wide_outline); // the card's 5-px diagonal
        CHECK(W(0,0)==wide_outline && W(0,1)==wide_bevel && W(ww-1,wh-1)==wide_outline);              // frame runs to the edges
        CHECK(W(0,wh/2)!=wide_outline && W(0,wh/2)!=wide_bevel && W(ww/2,wh-1)!=wide_outline);         // no left or bottom frame
        CHECK(W(ww/2,0)==wide_outline && W(ww/2,1)==wide_bevel);
        CHECK(W(ww-3,wh/2)==dev_ui_fade::mix(wide_bevel,wide_fill,dev_ui_fade::weights[0]) && W(ww-9,wh/2)==wide_fill); // the soft edge (6 px), then the fill
        int page_fill=0;for(uint32_t v:wide)page_fill+=v==pbg;
        CHECK(page_fill==0);
        // A name longer than the page's narrow column stands in full: no dot, the letters go on to its end. A short one,
        // and all of the panel outside that row, stays as it is.
        {
            const auto shot=[&](const char* name){
                w.equipment[0]={};w.equipment[0].ok=true;w.equipment[0].id=1;std::snprintf(w.equipment[0].name,sizeof w.equipment[0].name,"%s",name);
                std::vector<uint32_t> p(static_cast<size_t>(ww)*wh,0);viewer_fitting_room::render_wide(w,p.data(),pw,ph);return p;
            };
            const auto small=shot("Rod"),large=shot("Hyakushiki of the Woods");
            const int x0=right+20,y0=wide_equipment_y+page_header_h+5,end=x0+text_w("Hyakushiki of the Woods");
            int last=0;bool outside=true;
            for(int y=0;y<wh;++y)for(int x=0;x<ww;++x){
                const size_t at=static_cast<size_t>(y)*ww+x;
                const bool row=y>=y0 && y<=y0+glyph_rows && x>=x0 && x<=end+1;
                if(large[at]==c_text && row)last=std::max(last,x);
                outside&=row || large[at]==small[at];
            }
            CHECK(outside && last==end-2 && end-x0>pw-5-(half+22));
            w.equipment[0]={};
        }
        // "Resistance" is whole beside three digits, and the numbers have one column whatever they are.
        {
            const auto shot=[&](int value){
                for(int& v:w.unit.internal)v=value*4;
                std::vector<uint32_t> p(static_cast<size_t>(ww)*wh,0);viewer_fitting_room::render_wide(w,p.data(),pw,ph);return p;
            };
            const auto two=shot(88),three=shot(888);
            const int y=page_columns_y+7*page_row,word=7+text_w("Resistance");
            const auto edge=[&](const std::vector<uint32_t>& p){int e=0;for(int j=0;j<7;++j)for(int x=0;x<half;++x)if(p[static_cast<size_t>(y+j)*ww+x]==c_page_value)e=std::max(e,x);return e;};
            bool whole=true;
            for(int j=0;j<7;++j)for(int x=7;x<word;++x)whole&=(three[static_cast<size_t>(y+j)*ww+x]==c_text)==(two[static_cast<size_t>(y+j)*ww+x]==c_text);
            CHECK(whole && edge(two)==edge(three) && edge(three)<half-1);
            w.unit.internal={};
        }
        // Placement: flush with the 16:9 field's bottom-left, at the roster page's scale (808 px for 320 page px).
        const viewer_layout::Rect field{0,1,1616,907};
        const viewer_layout::Rect r=battle_page_rect(field,pw,808,ph);
        CHECK(r.x==0 && r.y+r.h==field.y+field.h && r.w==ww*808/ph && r.h==wh*808/ph);
        CHECK(r.x+r.w<field.x+field.w*209/342 && r.y>field.y+field.h*58/192);   // left of the UNIT MENU, below the description box
        CHECK(battle_page_rect(viewer_layout::Rect{},pw,808,ph).w==0);
    }
    {   // The wide panel's slide follows the game's page: in once the page is at full brightness, out as
        // soon as it fades (never redrawn from a dimmed page, so it leaves with its last full picture).
        viewer_fitting_room::BattlePageSlide s;
        for(int f:{0,64,128,192}){s.step(true,f,10);CHECK(s.slide==0 && !s.redraw);}   // the game's page fading in
        for(int k=1;k<=12;++k){s.step(true,256,10);CHECK(s.redraw && s.slide==static_cast<unsigned>(std::min(k,10)));}
        s.step(true,230,10);CHECK(!s.redraw && s.slide==9);                            // the game starts to fade out: out at once
        for(int f:{180,120,60,0})s.step(true,f,10);CHECK(s.slide==5 && !s.redraw);
        for(int k=0;k<5;++k)s.step(false,0,10);CHECK(s.slide==0 && !s.good);          // gone; the next opening starts afresh
        s.step(true,256,10);CHECK(s.slide==1 && s.redraw);
    }
    std::puts("dev_window_fitting: record, stat rule, steps, Unit Info menu, enter/leave, drawing, wide battle panel PASS");
    return 0;
}
