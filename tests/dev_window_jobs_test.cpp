// Change Jobs in the 16:9 window: the step, the change column, the drawn page and touch.
// Authored data only (a made-up RAM image and screens); no game data.
#include "dev_window_fitting.hpp"
#include "open_parts_fixture.hpp"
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
    set_open_part_count(w32,1);menu_widget(0,0x0213c79c,7,true,13,4,8);
    CHECK(read_unit_menu(r,3).page==UnitMenuPage::jobs && read_unit_menu(r,3).row==12);
    {
        const auto model=read_unit_menu(r,3);
        CHECK(model.first==8 && model.length==13);
        std::vector<uint32_t> lower(256*192),canvas(384*216);
        viewer_clan::Layout hits;
        viewer_jobs_cards::draw_list(canvas, {}, hits, model, {}, {}, true);
        auto hit=[&](int x,int y){return viewer_clan::touch(hits,384,216,x,y);};
        // Rows 8..12 map to the five visible native rows, including the first and last touch pixels.
        namespace cards = viewer_jobs_cards;
        const int left = cards::jobs_list.x + 3;
        const int right = left + cards::list_row_width - 1;
        for (int i = 0; i < 5; ++i) {
            const int y = cards::first_job_row + 7 + cards::job_step * i;
            CHECK(hit(left, y).x == 83 && hit(right, y).x == 83 + cards::list_row_width - 1);
            CHECK(hit(left + 56, y).x == 139 && hit(left + 56, y).y == 192 + 61 + 16 * i);
        }
        const int top = cards::jobs_list.y;
        CHECK(hit(cards::bar_column, top + 21).y == 192 + 56);
        CHECK(hit(cards::bar_column, top + 91).y == 192 + 127);
        CHECK(hit(left - 1, top + 22).x < 0 && hit(right + 1, top + 44).x < 0);
        hits.pieces.clear();
        viewer_jobs_cards::draw_list(canvas, {}, hits, model, {}, {}, false);
        CHECK(hit(left + 56, top + 27).x < 0);
        viewer_jobs_cards::State card;card.visible=card.can_help=card.can_back=true;
        card.update_list_job(4);card.list_pixels.assign(1,0xcfe700);
        card.update_list_job(4);CHECK(card.list_pixels.size()==1);
        card.update_list_job(8);CHECK(card.list_pixels.empty());
        CHECK(card.key_at(150, 201) == DEV_BUTTON_Y && card.key_at(224, 201) == DEV_BUTTON_B);
        CHECK(!card.key_at(80, 85) && !card.key_at(90, 104) && !card.key_at(150, 194));
        card.can_help=false;
        CHECK(!card.key_at(150, 201) && card.key_at(224, 201) == DEV_BUTTON_B);
        card.can_back=false;
        CHECK(!card.key_at(224, 201));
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
    w32(manager,modal);
    // The same question with its answers at other places in the list of open lines, as after another way into the menu.
    struct Places { uint16_t first, second; };
    for (const Places& places : {Places{16, 17}, Places{9, 10}, Places{10, 11}, Places{4, 12}}) {
        w16(modal + 0x320, places.first);
        w16(modal + 0x322, places.second);
        CHECK(read_unit_menu(r, 3).page == UnitMenuPage::job_confirmation);
        CHECK(viewer_jobs_cards::dialog(r).kind == viewer_jobs_cards::Overlay::confirm);
        CHECK(viewer_jobs_cards::dialog(r).ready);
        CHECK(viewer_jobs_cards::dialog(r).window == modal);
    }
    // A message with one answer is not this question. The pages do not know it: they must not be drawn over it.
    w16(modal + 0x322, 0xffff);
    w8(modal + 0x318, 1);
    CHECK(read_unit_menu(r, 3).page == UnitMenuPage::unknown);
    w16(modal + 0x1a8, 768);
    CHECK(viewer_jobs_cards::dialog(r).kind == viewer_jobs_cards::Overlay::other);
    CHECK(viewer_jobs_cards::dialog(r).window == 0); // not named, so the layer over all pages shows it
    // Once it is closed it is gone, whatever else is left of it.
    w16(modal + 0x1a8, 0);
    CHECK(viewer_jobs_cards::dialog(r).kind == viewer_jobs_cards::Overlay::none);
    w16(modal + 0x1a8, 4096);
    w32(modal + 0x270, 0);
    CHECK(viewer_jobs_cards::dialog(r).kind == viewer_jobs_cards::Overlay::none);
    set_open_part_count(w32,0);w32(0x021299f0,0);w32(0x021299ec,0);
}
// An Alchemist has five slots on Set Abilities, the third is the set "Items". Change Equipment has the same kind of list,
// for some units with five rows too: what tells them apart is the function that fills the list.
static void test_five_ability_slots(){
    using Page=viewer_jobs::UnitMenuPage;
    const Ram r{ram.data()};
    constexpr uint32_t slots=0x021367e4,choices=0x0213b864,line=0x020deb14,filled_by=sample_widget+0x1d8;
    constexpr uint32_t fills_ability_slots=0x02135e6c,fills_equipment_slots=0x02135348;
    const auto page=[&](bool following=false){return viewer_jobs::read_unit_menu(r,0,following);};
    set_open_part_count(w32,1);
    for(int row=0;row<5;++row){
        menu_widget(0,slots,7,true,5,row);
        w32(filled_by,fills_ability_slots);
        CHECK(page().page==Page::ability_slots && page().row==row && page().length==5);
        w32(filled_by,fills_equipment_slots);
        CHECK(page().page==Page::unknown);
    }
    w32(filled_by,fills_ability_slots);
    // The choices over them, and the slots that stand and wait for their cursor: they still say that they are five.
    menu_widget(0,slots,3,false,5,1);menu_widget(1,choices,7,true,3,2);set_open_part_count(w32,2);
    CHECK(page().page==Page::ability_choices && page().row==2);
    menu_widget(0,slots,7,false,5,4);menu_widget(1,choices,3,false,3,2);
    menu_widget(2,line,3,false,1,0);w32(sample_widget+2*0x200+0x20,0x001000c8);w32(sample_widget+2*0x200+0x7c,0x20);
    set_open_part_count(w32,3);
    CHECK(page(true).page==Page::ability_transition && page(true).waiting_slot==4 && page(true).length==5);
    // A long name makes the panel wider: the game puts it farther to the left. The page says so in both its forms.
    constexpr uint32_t panel_left=sample_widget+0x1c;
    CHECK(page(true).panel_columns_left==0);
    w16(panel_left,119);
    CHECK(page(true).waiting_slot==4 && page(true).panel_columns_left==9);
    w32(sample_widget+2*0x200+0x20,0);w32(sample_widget+2*0x200+0x7c,0);
    menu_widget(0,slots,7,true,5,0);w32(filled_by,fills_ability_slots);set_open_part_count(w32,1);
    for(const auto& [left,columns]:{std::pair{128u,0},{119u,9},{0u,0},{129u,0}}){
        w16(panel_left,left);
        CHECK(page().page==Page::ability_slots && page().panel_columns_left==columns);
    }
    w16(panel_left,0);
    w32(filled_by,0);set_open_part_count(w32,0);
}
// The menu's list of open widgets as recorded on the spare (Dec 22): the first seven are always the same, behind them
// stands what each page has opened so far, in the order of the visits, idle once its page is left.
static void test_abilities_after_other_pages(){
    using Page=viewer_jobs::UnitMenuPage;
    const Ram r{ram.data()};
    constexpr uint32_t slots=0x021367e4,choices=0x0213b864,line=0x020deb14,sorting=0x02133aa8,items=0x02139d68,info=0x021385e8;
    struct Open {uint32_t type;unsigned flags;bool focus;int count,row,scroll;};
    auto put=[&](std::initializer_list<Open> pages){
        unsigned n=0;
        for(uint32_t t:{0x020dd464u,0x020de3a4u,0x020def9cu,0x02132fc0u,0x020ddc10u,line,line})menu_widget(n++,t,3,false,1,0);
        w32(sample_widget+5*0x200+0x20,0x001000c8);w32(sample_widget+5*0x200+0x7c,0x20);
        for(const auto& p:pages)menu_widget(n++,p.type,p.flags,p.focus,p.count,p.row,p.scroll);
        set_open_part_count(w32,n);
    };
    auto page=[&](bool following=false){return viewer_jobs::read_unit_menu(r,0,following);};
    // Change Equipment, B, Set Abilities: the six slots stay. Slots page, list of sets, slots again.
    put({{slots,3,false,6,0,0},{line,7,false,1,0,0},{slots,7,true,4,1,0}});
    CHECK(page().page==Page::ability_slots && page().row==1 && page().length==4);
    put({{slots,3,false,6,0,0},{line,3,false,1,0,0},{slots,3,false,4,1,0},{choices,7,true,24,4,1},{line,7,false,1,0,0}});
    CHECK(page().page==Page::ability_choices && page().row==5 && page().length==24);
    put({{slots,3,false,6,0,0},{line,3,false,1,0,0},{slots,3,false,4,1,0},{choices,3,false,24,4,1},{line,3,false,1,0,0}});
    CHECK(page().page==Page::unknown && page(true).page==Page::ability_transition); // between the two
    // Sort Units and an item's abilities looked at before: longer, another order.
    put({{sorting,3,false,14,0,0},{slots,3,false,6,2,0},{line,7,false,1,0,0},{items,3,false,11,0,0},{line,3,false,1,0,0},
         {info,3,false,2,0,0},{slots,7,true,4,3,0},{choices,3,false,0,0,0}});
    CHECK(page().page==Page::ability_slots && page().row==3);
    // The other way round: on Change Equipment, with the four slots left behind, this page is not up.
    put({{slots,3,false,4,1,0},{line,7,false,1,0,0},{slots,7,true,6,2,0}});
    CHECK(page().page==Page::unknown && page(true).page==Page::unknown);
    put({{slots,3,false,4,1,0},{line,7,false,1,0,0},{slots,0x107,false,6,2,0}}); // sliding in
    CHECK(page(true).page==Page::unknown);
    // Two lists with the cursor: nothing is taken for granted.
    put({{slots,7,true,6,0,0},{line,7,false,1,0,0},{slots,7,true,4,1,0}});CHECK(page().page==Page::unknown);
    put({{slots,3,true,6,0,0},{line,7,false,1,0,0},{slots,7,true,4,1,0}});CHECK(page().page==Page::unknown);
    set_open_part_count(w32,0);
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
    viewer_shop::IconMemory icons;
    std::vector<uint32_t> upper(256*192),lower(256*192);
    auto tick=[&](){state.update(upper.data(),lower.data(),nullptr,0,tracker,assets,icons,ram.data());};
    tick();CHECK(!state.visible && state.holding_parent && !state.interactive); // The new page has yet to arrive.
    state.base.assign(384*216,0x123456);state.hits.map({0,0,4,4},0,0);
    tick();CHECK(state.visible && state.picture()==state.base && state.hits.pieces.empty() && state.key_at(300,198)==0);
    upper[50*256+250]=0x3071db;upper[149*256+250]=upper[130*256+136]=0x08b2b2;
    lower[125*256+3]=0x0c1424;lower[125*256+4]=0x1ce7e7;lower[125*256+6]=0x1c969e;lower[125*256+13]=0x006da6;
    lower[167*256+245]=0x146d86;lower[168*256+245]=0x0c1424;
    // Ability Info whose widget is not the one we know: the last picture for as long as the game's own ways in take,
    // then both DS screens, and no other card of the Unit Menu takes the page.
    for(int i=0;i<viewer_ability_cards::State::max_unread;++i){tick();CHECK(state.visible && !state.native_page && !state.interactive);}
    tick();CHECK(!state.visible && !state.holding_parent && state.base.empty() && state.native_page);
    tracker.menu_state={};tick();CHECK(!state.visible && !state.holding_parent && !state.native_page); // Back to the roster.
    using Info=viewer_ability_info::Page;
    // The two lists under the unit page, by their own widget (spare memory, 2026-12-22, frames 3114-3720).
    const Ram r{ram.data()};
    const auto list=[&](unsigned slot,unsigned kind,uint32_t flags,bool focus,int count,int row,int column=0,int first=0){
        const uint32_t widget=0x02038000+slot*0x800,at=widget+0x400;
        const int columns=kind==Info::info?2:1;
        w32(0x02130fc8+slot*4,widget);w32(widget,viewer_ability_info::list_widget);w32(widget+8,at);w32(widget+0x78,flags);
        w32(widget+0x208,kind);w32(at,0x020b31e8);w32(at+0xc4,focus?0x10:0);w16(at+0x98,columns==2?3:5);w16(at+0x9e,columns);
        w16(at+0x9c,(count+columns-1)/columns);w16(at+0xa0,count);w16(at+0xa4,row);w16(at+0xa6,first);w16(at+0xa8,column);
    };
    for(unsigned i=0;i<5;++i)menu_widget(i,0x020deb14,7,false,1,0);
    set_open_part_count(w32,6);
    {
        list(5,Info::info,7,true,7,2,0,1);
        const auto page=viewer_ability_info::read(r);
        CHECK(page.open && page.kind==Info::info && !page.choices() && page.focused && page.ok && page.count==7 && page.rows==4 && page.first==1 && page.row==2);
        list(5,Info::info,7,true,7,2,1,1);CHECK(!viewer_ability_info::read(r).ok); // the cursor on the eighth of seven
        list(5,Info::info,7,true,0,0);CHECK(viewer_ability_info::read(r).ok);       // nothing learned yet
        list(5,Info::passive,7,false,2,1);
        CHECK(viewer_ability_info::read(r).choices() && viewer_ability_info::read(r).ok && !viewer_ability_info::read(r).focused);
        w32(0x021326d4,4);CHECK(!viewer_ability_info::read(r).open);w32(0x021326d4,0);
        {   // Seven entries, scrolled in memory a picture before the screen: the right cell of the last row is still there
            // to see (Eye Drops, spare frame 3281), so it is drawn; a tap on it would reach nothing any more.
            namespace a=viewer_ability_cards;
            Info now;now.kind=Info::info;now.open=now.focused=now.ok=true;now.count=7;now.rows=4;now.columns=2;now.visible=3;now.first=1;now.row=1;now.column=1;
            std::vector<uint32_t> screen(256*192,0x006da6);
            const a::pages::Grid g;screen[static_cast<size_t>((g.y+2*g.row+6)*256+g.x+g.column+20)]=0xcfe7df;
            a::pages::Places at{};at.list={111,114,271,100};
            viewer_shop_cards::Canvas sheet(384*216,0);viewer_clan::Layout taps;
            a::pages::info(sheet,taps,screen.data(),now,at,{},true,nullptr);
            CHECK(std::count(sheet.begin(),sheet.end(),0xcfe7dfu)==1 && taps.pieces.size()==5+2); // five entries, two arrows
            for(const uint8_t tongue:{uint8_t{2},uint8_t{3}}){ // The foot of a word right above the marked cell stays whole.
                std::vector<uint8_t> memory(0x400000);memory[dev_game_language::language_addr-0x02000000u]=tongue;
                const auto where=*a::pages::info_places(memory.data());const auto& cell=where.cells;
                std::fill(screen.begin(),screen.end(),0x006da6);
                for(int y=0;y<cell.mark_h;++y)std::fill_n(screen.data()+(cell.y+2*cell.row+cell.mark_y+y)*256+cell.x+cell.column+cell.mark_x,cell.mark_w,0x0cb6ffu);
                std::fill_n(screen.data()+(cell.y+cell.row+cell.h-1)*256+cell.x+cell.column+30,40,0xcfe7dfu);
                sheet.assign(384*216,0);a::pages::info(sheet,taps,screen.data(),now,at,where,true,nullptr);
                CHECK(std::count(sheet.begin(),sheet.end(),0xcfe7dfu)==40);
            }
        }
        {   // The R or P after the heading of the choices keeps clear of a longer word (French, 62 columns).
            auto art=assets.page_art;CHECK(viewer_ability_cards::pages::tag_place(art)==66);
            std::fill(art.tiles.begin(),art.tiles.end(),uint8_t{0x11});CHECK(viewer_ability_cards::pages::tag_place(art)==38+31+4);
        }
        {   // Help and Back never touch the list, the box above them or each other, on Ability Info and on the R and P
            // choices (one place for both). The words' widths are the game's own, read off pictures of Dec 22.
            namespace a=viewer_ability_cards;
            viewer_law::Assets sized;auto& f=sized.font;f.image.assign(2,0);
            for(uint32_t k=32;k<127;++k){f.chars.push_back(k);f.width.push_back(k=='m'?10:1);}
            const viewer_clan::DrawData d{&sized};
            const auto say=[&](viewer_words::Word w,int columns){
                std::string word(static_cast<size_t>(columns/10),'m');word.append(static_cast<size_t>(columns%10),'n');
                std::fill_n(sized.words.text[w],viewer_words::Store::cap,char{0});
                std::copy(word.begin(),word.end(),sized.words.text[w]);sized.words.known[w]=true;};
            struct Row {int help,back,list;bool stacked;}; // list: its left edge, further right where a stat's word is wide
            for(const Row& row:{Row{18,25,111,false},Row{26,28,121,false},Row{53,28,111,true},Row{78,78,111,true}}){ // en, es, fr, the longest that fit
                say(viewer_words::help,row.help);say(viewer_words::back,row.back);say(viewer_words::resistance,row.list-111+60);
                const auto p=a::pages::places(d,viewer_jobs_cards::stat_words(d));
                // Keep the roster's eight rows in place even when translated words widen the column.
                CHECK(p.stats.x==3 && p.stats.y==25 && p.stats.w==107+row.list-111 && p.stats.h==113);
                CHECK(p.vitals.x==p.stats.x && p.vitals.w==p.stats.w && p.vitals.y==p.stats.y+p.stats.h+2);
                CHECK(p.vitals.h>=2+viewer_jobs_cards::decor::head_dy+viewer_shop::sprite_silhouette.h);
                CHECK(p.list.x==row.list && p.help.w==24+row.help && p.back.w==std::max(49,24+row.back));
                for(const auto& b:{p.help,p.back})
                    CHECK(b.x+b.w<=p.list.x-2 && b.y>=p.vitals.y+p.vitals.h+2 && b.y+b.h<=212);
                CHECK(row.stacked?p.help.y+p.help.h<p.back.y:(p.help.y==p.back.y && p.help.x+p.help.w<p.back.x));
                CHECK(a::pages::key_at(p.help.x+3,p.help.y+8,p)==DEV_BUTTON_Y && a::pages::key_at(p.back.x+3,p.back.y+8,p)==DEV_BUTTON_B);
            }
        }
        {   // The page has the controller's buttons but the card cannot read it: both DS screens after a sixth of a second.
            const auto was=tracker.menu_state;const auto low=lower;std::fill(lower.begin(),lower.end(),0);
            tracker.menu_state={Page::ability_transition};list(5,Info::info,7,true,7,2,1,1);
            state.reset();state.record=sample_widget;state.base.assign(384*216,0x123456);
            for(int i=0;i<viewer_ability_cards::State::max_blind;++i){tick();CHECK(state.visible && !state.native_page && !state.interactive && state.key_at(20,200)==0 && state.hits.pieces.empty());}
            tick();CHECK(!state.visible && state.native_page);
            state.reset();tracker.menu_state=was;lower=low;
        }
        list(5,Info::info,3,false,7,0);CHECK(!viewer_ability_info::read(r).open);    // given back, still in memory
        list(6,Info::passive,7,true,2,1);set_open_part_count(w32,7);CHECK(viewer_ability_info::read(r).choices()); // beside the next one
        // The page is found wherever it stands in the game's list, and not when it is out of the list.
        const uint32_t passives = 0x02038000 + 6 * 0x800;
        move_open_part(w32, passives, 6, 20);
        CHECK(viewer_ability_info::read(r).choices());
        w32(viewer_parts::list + 4 * 20, 0);
        CHECK(!viewer_ability_info::read(r).open);
        move_open_part(w32, passives, 20, 6);
        list(5,Info::info,7,true,7,0);CHECK(!viewer_ability_info::read(r).open);     // two that are up: unknown
        list(5,98,7,true,7,0);set_open_part_count(w32,6);CHECK(!viewer_ability_info::read(r).open);
    }
    {   // Their card: the last picture until the page has landed, then the card with the list's touch targets; both DS
        // screens at once when the unit's page cannot be read, and as a last resort after the longest way in.
        int tongue=0;
        const auto page=[&](unsigned kind){
            std::fill(upper.begin(),upper.end(),0x00598au);std::fill(lower.begin(),lower.end(),kind==Info::info?0x006da6u:0x1c969eu);
            upper[50*256+250]=0x3071db;upper[149*256+250]=upper[130*256+136]=0x08b2b2;
            // Edges as recorded on Dec 22: English, French and Spanish.
            static constexpr int info_x[]={3,0,2},info_end[]={167,170,170},list_x[]={38,36,31};
            const int x=kind==Info::info?info_x[tongue]:list_x[tongue],y=kind==Info::info?125:145,end=kind==Info::info?info_end[tongue]:172;
            lower[y*256+x]=0x0c1424;lower[y*256+x+1]=0x1ce7e7;lower[y*256+x+3]=0x1c969e;
            lower[end*256+245]=0x146d86;lower[(end+1)*256+245]=0x0c1424;
        };
        constexpr uint32_t language=dev_game_language::language_addr;
        const auto speak=[&](int t){static constexpr uint8_t byte[]={0,3,2};tongue=t;ram[language-0x02000000u]=byte[t];};
        for(int t=0;t<3;++t)for(const unsigned kind:{101u,99u,100u}){ // each language's page, and never another's
            speak(t);page(kind);list(5,kind,7,true,kind==Info::info?7:6,1);
            tracker.menu_state.page=Page::ability_transition;tracker.name[0]=tracker.job_name[0]='A';assets.font.image.assign(12,0);
            const auto fresh=[&]{state.reset();tracker.unit.record=sample_widget;state.record=sample_widget;state.base.assign(384*216,0x123456);};
            fresh();tick();CHECK(state.visible && state.interactive && state.layout_id()==(kind==Info::info?18u:19u));
            // Half arrived: one column to go, then the lower edge still one row up. The old picture stays.
            const auto there=lower;
            for(int y=0;y<192;++y)std::copy_backward(lower.begin()+y*256,lower.begin()+y*256+255,lower.begin()+y*256+256);
            fresh();tick();CHECK(state.visible && !state.interactive && state.base==viewer_shop_cards::Canvas(384*216,0x123456));
            std::copy(there.begin()+256,there.end(),lower.begin());
            fresh();tick();CHECK(state.visible && !state.interactive && state.base==viewer_shop_cards::Canvas(384*216,0x123456));
            lower=there;
            for(int other=0;other<3;++other)if(other!=t){
                speak(other);fresh();tick();CHECK(!state.interactive && state.base==viewer_shop_cards::Canvas(384*216,0x123456));
            }
            ram[language-0x02000000u]=7;fresh();tick();CHECK(!state.visible && state.native_page); // no text in this language
            tracker.name[0]=tracker.job_name[0]=0;assets.font.image.clear();state.reset();state.record=sample_widget;
        }
        speak(0);
        tracker.menu_state.page=Page::ability_transition;
        for(const unsigned kind:{101u,99u,100u}){
            const bool info=kind==Info::info;
            page(kind);list(5,kind,7,true,info?7:6,1);
            state.base.assign(384*216,0x123456);state.kind=viewer_ability_cards::State::Kind::sets;
            tick();CHECK(!state.visible && !state.holding_parent && state.native_page); // no name on the unit's page
            tracker.name[0]=tracker.job_name[0]='A';
            assets.font.image.assign(12,0);
            upper[130*256+136]=0;state.native_page=false;state.unread=0;state.base.assign(384*216,0x123456);
            tick();CHECK(state.visible && !state.interactive && state.base==viewer_shop_cards::Canvas(384*216,0x123456)); // still sliding
            CHECK(state.layout_id()==3);
            upper[130*256+136]=0x08b2b2;tick();
            CHECK(state.visible && state.interactive && !state.native_page && state.layout_id()==(info?18u:19u));
            CHECK(state.key_at(10,200)==DEV_BUTTON_Y && state.key_at(80,200)==DEV_BUTTON_B && !state.key_at(20,60) && !state.key_at(300,198));
            const auto tap=[&](int x,int y){return viewer_clan::touch(state.hits,384,216,x,y);};
            if(info){ // the second row's left ability, the scroll arrows
                CHECK(tap(130,170).x==21 && tap(130,170).y==192+112 && tap(369,140).y==192+79 && tap(369,204).y==192+152);
                CHECK(state.base[166*384+160]==0x0cb6ff && state.base[143*384+160]!=0x0cb6ff);
            }else{ // the row's right end is left of the scroll bar
                CHECK(tap(130,140).y==192+93 && tap(130,156).y==192+110 && tap(355,156).x>50 && tap(20,60).x<0);
                CHECK(state.base[156*384+250]==0x2cefb6 && state.base[140*384+250]!=0x2cefb6);
            }
            const auto before=state.base;list(5,kind,7,true,info?7:6,2);tick(); // only the marked row changes
            int first=216,last=-1;
            for(int i=0;i<384*216;++i)if(state.base[size_t(i)]!=before[size_t(i)]){first=std::min(first,i/384);last=std::max(last,i/384);}
            CHECK(info?first==164 && last==209:first==151 && last==179);
            if(!info){  // the fifth row in view, marked, with more to scroll: nothing of it on the box's lower edge
                const auto edge=[&]{return std::vector<uint32_t>(state.base.begin()+210*384,state.base.end());};
                const auto bare=edge();list(5,kind,7,true,6,4,0,1);tick();
                CHECK(state.visible && state.base[203*384+250]==0x2cefb6 && edge()==bare);
            }
            list(5,kind,3,false,info?7:6,2);tick();                             // on the way out it stays, untouchable
            CHECK(state.visible && !state.interactive && state.hits.pieces.empty() && !state.key_at(10,200));
            tracker.name[0]=tracker.job_name[0]=0;assets.font.image.clear();
        }
        tracker.menu_state={};tick();CHECK(!state.native_page && !state.visible);
        std::fill(upper.begin(),upper.end(),0u);std::fill(lower.begin(),lower.end(),0u);
        set_open_part_count(w32,0);state.reset();
    }
    // Help can remain open while Back closes the chooser. The Help text and
    // list owner must change together, and covered controls must remain inert.
    std::fill(upper.begin(),upper.end(),0x1882cb);upper[96*256+13]=0x08b2b2;
    std::fill(lower.begin(),lower.end(),0x1c969e);
    for(int y=6;y<58;++y)std::fill_n(lower.data()+y*256+5,245,0x247d86);
    lower[145*256+131]=0x0c1424;lower[145*256+132]=0x1ce7e7;
    lower[154*256+245]=0x146d86;lower[155*256+245]=0x0c1424;
    const uint32_t manager=0x02033000,modal=0x02034000;
    w32(0x021299ec,manager);w32(manager,modal);w32(modal+0x274,modal);
    w32(modal+0x270,0x1066);w32(modal+0x288,2);w32(modal+0x318,0);w32(modal+0x320,0xffffffffu);
    state.chooser=true;state.base.assign(384*216,42);assets.font.image.assign(12,0);
    tracker.menu_state={Page::ability_slots,1,-1,0,4};
    tick();CHECK(state.visible && state.help_open && !state.chooser && state.layout_id()==3 && state.hits.pieces.empty());
    CHECK(state.key_at(210,195)==0 && state.key_at(335,195)==DEV_BUTTON_Y);
    {   // The list opens under a DS box that was there before it: the slot's name comes from the upper screen, Back's face
        // from the last page that showed it whole. Before any did, only its key is drawn, never a piece of the box.
        const auto up=upper,low=lower;const auto was=tracker.menu_state;const int bx=viewer_ability_cards::back.x;
        const auto button=[&](const auto& c){return std::vector<uint32_t>(c.begin()+198*384+bx,c.begin()+198*384+bx+52);};
        upper[80*256+20]=0xcfe7df;for(int y=6;y<58;++y)std::fill_n(lower.data()+y*256+5,245,0x1c969eu);
        for(int y=4;y<16;++y)std::fill_n(lower.data()+y*256+235,14,0x1c969eu);
        tick();                                                                           // the slots, nothing over them
        lower[145*256+131]=lower[145*256+132]=lower[154*256+245]=lower[155*256+245]=0x1c969e;
        lower[145*256+38]=0x0c1424;lower[145*256+39]=0x1ce7e7;lower[172*256+245]=0x146d86;lower[173*256+245]=0x0c1424;
        for(int y=4;y<62;++y)std::fill_n(lower.data()+y*256+4,246,0x247d86u);
        tracker.menu_state={Page::ability_choices,0,-1,0,1};state.base.clear();
        tick();CHECK(state.visible && state.chooser && state.layout_id()==22 && state.base[31*384+24]==0xcfe7df);  // (20,80) -> (24,31)
        const auto key_only=button(state.base);CHECK(std::count(key_only.begin(),key_only.end(),0x247d86u)==0);
        lower=low;lower[4*256+235]=lower[15*256+235]=0;lower[7*256+235]=0xffffef;lower[13*256+248]=0x7d2c14;
        tracker.menu_state={Page::ability_slots,1,-1,0,4};tick();                          // seen whole on another page
        lower=low;lower[145*256+131]=lower[145*256+132]=lower[154*256+245]=lower[155*256+245]=0x1c969e;
        lower[145*256+38]=0x0c1424;lower[145*256+39]=0x1ce7e7;lower[172*256+245]=0x146d86;lower[173*256+245]=0x0c1424;
        for(int y=4;y<62;++y)std::fill_n(lower.data()+y*256+4,246,0x247d86u);
        tracker.menu_state={Page::ability_choices,0,-1,0,1};state.base.clear();
        tick();CHECK(state.chooser && std::count(state.base.begin()+190*384,state.base.end(),0x7d2c14u)==1);
        upper=up;lower=low;tracker.menu_state=was;state.base.assign(384*216,42);tick();
    }
    {   // A first-visit hint throws two black rows over the top of the first slot: no line in the card, no shift, and the
        // icon's top row is there (DS rows 71 and 87, the same icon twice).
        for(int y:{72,88})lower[y*256+136]=lower[y*256+200]=0x14140c;
        for(int y:{71,87})std::fill_n(lower.data()+y*256+152,3,0x14140cu);
        tick();const auto plain=state.base;
        CHECK(plain[30*384+27]==0x14140c && plain[31*384+11]==0x14140c && plain[31*384+75]==0x14140c && plain[46*384+27]==0x14140c);
        for(int y:{70,71})std::fill_n(lower.data()+y*256+5,247,0u);
        tick();for(int y=10;y<104;++y)CHECK(std::equal(plain.begin()+y*384+6,plain.begin()+y*384+144,state.base.begin()+y*384+6));
        for(int y:{70,71,72,87,88})std::fill_n(lower.data()+y*256+5,247,0x1c969eu);
    }
    {   // The game asks something over Set Abilities, or says something this page does not know. The layer over all pages
        // shows it (dev_message_layer.hpp), so the page stays as it was, whatever the DS has over its rows, and takes no
        // clicks. Without a picture to keep both DS screens come up, until the message is gone.
        const auto before = state.base;
        struct Message { uint32_t mode; uint8_t answers; };
        for (const Message& message : {Message{0x76, 2}, Message{0x06, 0}}) {
            w32(modal + 0x270, message.mode);
            w32(modal + 0x288, 7);
            w32(modal + 0x318, message.answers);
            w32(modal + 0x320, message.answers ? 0x000a0009u : 0xffffffffu);
            w32(modal + 0x10, 0x00100020);
            w32(modal + 0x14, 0x004800a0);
            w16(modal + 0x1a8, 4096);
            const auto rows = lower;
            std::fill_n(lower.begin() + 60 * 256, 40 * 256, 0x247d86u);
            tick();
            CHECK(state.visible && !state.native_page && !state.interactive && state.hits.pieces.empty());
            CHECK(state.picture() == before);
            CHECK(!state.messages.has(modal));
            state.base.clear();
            tick();
            CHECK(!state.visible && state.native_page && state.hits.pieces.empty());
            lower = rows;
            w32(modal + 0x270, 0);
            tick();
            CHECK(state.visible && !state.native_page);
            state.base = before;
        }
    }
    w32(0x021299ec,0);
    {   // Another unit by L or R: its slots stand while the camera still travels, so the card shows them at once and takes
        // no touch; with the cursor back the same picture takes them. Without a list that stands, the last picture stays.
        const auto low=lower;std::fill(lower.begin(),lower.end(),0x1c969eu);
        lower[145*256+131]=0x0c1424;lower[145*256+132]=0x1ce7e7;lower[154*256+245]=0x146d86;lower[155*256+245]=0x0c1424;
        state.base.assign(384*216,42);tracker.menu_state={Page::ability_transition,-1,-1,0,4,2};
        tick();CHECK(state.visible && !state.interactive && state.base!=viewer_shop_cards::Canvas(384*216,42));
        CHECK(state.key_at(335,195)==0);const auto waiting=state.base;
        tracker.menu_state={Page::ability_slots,2,-1,0,4};
        tick();CHECK(state.interactive && state.base==waiting && state.key_at(335,195)==DEV_BUTTON_Y);
        {   // An Alchemist's fifth slot: its row is marked, it takes the touch of the game's fifth row, and the card ends
            // below it. With four slots there is nothing in that place.
            constexpr int fifth_row=29+4*16,ds_fifth_row=192+70+4*16;
            const auto mark=[&]{return state.base[static_cast<size_t>((fifth_row+7)*384+60)]==0x2cefb6;};
            const auto place=[&]{return viewer_clan::touch(state.hits,384,216,60,fifth_row+7).y;};
            CHECK(!mark() && place()<0);
            tracker.menu_state={Page::ability_slots,4,-1,0,5};
            tick();CHECK(state.visible && state.interactive && mark() && place()==ds_fifth_row+7);
            const auto fifth=state.base;state.base.assign(384*216,42);
            tracker.menu_state={Page::ability_transition,-1,-1,0,5,4};
            tick();CHECK(state.visible && !state.interactive && state.base==fifth);
        }
        {   // A long name of an ability: the game's panel begins farther to the left with all that is in it. The card is the
            // same, and a touch goes to the moved row. Before the panel stands there, the card is not drawn from it.
            const auto usual_screen=lower;
            constexpr int icon_x=140,icon_y=74;
            constexpr int card_end=112*384; // below the card this test's scene shows the rim itself
            lower[icon_y*256+icon_x]=0x14140c;
            tracker.menu_state={Page::ability_slots,2,-1,0,4};
            tick();const auto usual=state.base;
            const auto touched=viewer_clan::touch(state.hits,384,216,60,36).x;
            for(const int columns:{1,6,9}){
                lower=usual_screen;
                tracker.menu_state.panel_columns_left=columns;state.base.assign(384*216,42);
                tick();CHECK(state.base==viewer_shop_cards::Canvas(384*216,42));
                lower[145*256+131]=lower[145*256+132]=0x1c969e;
                lower[145*256+131-columns]=0x0c1424;lower[145*256+132-columns]=0x1ce7e7;
                lower[icon_y*256+icon_x-columns]=0x14140c;
                state.base.assign(384*216,42);
                tick();CHECK(state.visible && state.interactive && std::equal(usual.begin(),usual.begin()+card_end,state.base.begin()));
                CHECK(viewer_clan::touch(state.hits,384,216,60,36).x==touched-columns);
            }
            lower=usual_screen;
        }
        state.base.assign(384*216,42);tracker.menu_state={Page::ability_transition};
        tick();CHECK(state.visible && !state.interactive && state.base==viewer_shop_cards::Canvas(384*216,42));
        lower=low;state.base.assign(384*216,42);tracker.menu_state={Page::ability_slots,1,-1,0,4};
    }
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
    CHECK(std::count(state.canvas.begin(),state.canvas.end(),0xcfe7dfu)>=28 && state.canvas[134*384+130]==0xcfe7df);
    CHECK(state.key_at(335,195)==0 && state.key_at(210,195)==0);
    {const auto tap=viewer_clan::touch(state.hits,384,216,130,134);CHECK(tap.x==12 && tap.y==192+30);}
    CHECK(viewer_clan::touch(state.hits,384,216,40,40).x<0); // The card outside the box stays inert.
    w32(lesson+0x288,1);tick(); // Still revealing its text: shown, but no input yet.
    CHECK(state.visible && state.tutorial_open && !state.interactive && state.hits.pieces.empty());
    w32(lesson+0x288,2);w32(0x021299f0,lesson);tick();CHECK(state.tutorial_open && !state.interactive);
    w32(0x021299f0,0);
    w32(lesson+0x270,0x1066);tick(); // Ordinary Y Help keeps its own Y/B behaviour.
    CHECK(state.help_open && !state.tutorial_open && state.key_at(335,195)==DEV_BUTTON_Y);
    {   // While a hint is open and a moment after it, the picture from before it stays (the game takes the crystal off the
        // unit then); a moved mark is shown at once, and afterwards the page is drawn again.
        const auto up=upper,low=lower;const auto was=tracker.menu_state;const viewer_shop_cards::Canvas before(384*216,42);
        std::fill(upper.begin(),upper.end(),0x1882cb);upper[96*256+13]=0x08b2b2;std::fill(lower.begin(),lower.end(),0x1c969e);
        for(int y=18;y<70;++y)std::fill_n(lower.data()+y*256+5,246,0x247d86u);
        lower[145*256+131]=0x0c1424;lower[145*256+132]=0x1ce7e7;lower[154*256+245]=0x146d86;lower[155*256+245]=0x0c1424;
        w32(lesson+0x270,6);w32(lesson+0x10,0x00100004);w32(lesson+0x14,0x003800f7);
        tracker.menu_state={Page::ability_slots,1,-1,0,4};
        tick();tick();CHECK(state.tutorial_open && state.shown_row==1);
        state.base=before;tick();CHECK(state.tutorial_open && state.base==before);
        {   // Between two pages of the hint its box is gone for one picture: the last one stays. Not when it closes.
            const auto shown=state.canvas,box=lower;
            std::fill_n(lower.data()+18*256,52*256,0x1c969eu);tick();
            CHECK(state.tutorial_open && state.help_open && state.canvas==shown && state.key_at(335,195)==0);
            lower=box;tick();CHECK(state.help_open && state.hint_gap==0);
            for(int y=18;y<70;++y){std::fill_n(lower.data()+y*256,256,0x1c969eu);std::fill_n(lower.data()+y*256+60,130,0x247d86u);}
            tick();std::fill_n(lower.data()+18*256,52*256,0x1c969eu);tick();CHECK(!state.help_open);
            lower=box;tick();
        }
        w32(0x021299ec,0);std::fill_n(lower.data()+18*256,52*256,0x1c969eu);
        for(int i=1;i<viewer_ability_cards::State::hint_pictures;++i){tick();CHECK(!state.tutorial_open && state.base==before && !state.hits.pieces.empty());}
        tick();CHECK(state.base!=before);
        w32(0x021299ec,manager);std::fill_n(lower.data()+18*256,52*256,0x247d86u);
        state.base=before;tracker.menu_state={Page::ability_slots,2,-1,0,4};tick();CHECK(state.tutorial_open && state.base!=before && state.shown_row==2);
        upper=up;lower=low;tracker.menu_state=was;
    }
    w32(lesson+0x270,6);w32(lesson+0x10,0x00500004);tick();CHECK(!state.tutorial_open); // Another window.
    w32(lesson+0x10,0x00100000);w32(lesson+0x14,0x003800ff);tick();CHECK(state.tutorial_open); // Parent menu width.
    w32(lesson+0x288,4);tick();CHECK(state.tutorial_open && !state.interactive); // Closing (A at 3400).
    w32(lesson+0x288,2);w32(lesson+0x14,0x003000f7);tick();CHECK(!state.tutorial_open); // Shorter: not this window.
    {   // Another language has fewer lines: then the message number decides (authored letters, 1 = space, 2 = A).
        const uint32_t lines=0x02036000,other=0x02036200,text=0x02036400,group=0x02037000,place=0x0212e4e8+32*3;
        const auto w8=[&](uint32_t a,uint32_t v){ram[a-0x02000000]=static_cast<uint8_t>(v);};
        w32(lesson+0x10,0x00100005);w32(lesson+0x14,0x002800f6);tick();CHECK(!state.tutorial_open); // No text at all.
        w32(0x021299d0,other);w32(other,0);w32(other+4,lines);w32(other+8,7);w32(other+0x11c,text+64);
        w32(lines,other);w32(lines+4,0);w32(lines+8,12);w32(lines+0x11c,text);w32(lesson+0x354,12);
        const uint32_t count=99,data=group+2+10*count;
        w32(place+4,52000);w32(place+0x10,group);w8(group,count);w8(group+1,0);
        for(uint32_t i=0;i<count;++i){w32(group+4+10*i-2,i==96?16:2);w32(group+8+10*i-2,2+10*count);}
        const uint8_t message[]={0xc1,0, 0xcb,6,2,3,4,5,6,0xc0,0,9,10,11,12,0xc1};    // icon, one line, new line, another
        for(uint32_t i=0;i<sizeof message;++i)w8(data+i,message[i]);
        for(uint32_t i=0;i<6;++i)w8(text+i,i<5?2+i:0);
        tick();CHECK(state.tutorial_open && state.help_open && state.interactive);
        for(uint32_t n:{97u,98u,95u,94u,96u}){                                          // The R and P slots' own lessons.
            for(uint32_t i=94;i<count;++i)w32(group+4+10*i-2,i==n?16:2);
            tick();CHECK(state.tutorial_open==(n!=94));
        }
        w8(text+4,7);tick();CHECK(!state.tutorial_open);                                 // Other words.
        for(uint32_t i=0;i<4;++i)w8(text+i,9+i);
        tick();CHECK(state.tutorial_open);                                              // Its second page.
        w32(place+4,51000);tick();CHECK(!state.tutorial_open);w32(place+4,52000);        // Another group.
        tick();CHECK(state.tutorial_open);w32(lesson+0x354,8);w32(lesson+0x288,4);tick();  // Closing: its words are gone,
        CHECK(state.tutorial_open && !state.interactive);tick();CHECK(state.tutorial_open);  // its box still gets smaller.
        w32(lesson+0x288,2);tick();CHECK(!state.tutorial_open);                              // The line is not this window's.
        for(uint32_t place_size:{0x002800f2u,0x003800e3u}){                                  // As recorded: 242x40 and 227x56.
            w32(lesson+0x14,place_size);w32(lesson+0x354,12);tick();CHECK(state.tutorial_open && state.interactive);
            w32(lesson+0x354,0xffff);w32(lesson+0x288,3);tick();CHECK(state.tutorial_open && !state.interactive); // A: no words
            w32(lesson+0x354,12);w32(lesson+0x288,0);tick();CHECK(state.tutorial_open);       // the next page
            w32(lesson+0x288,2);tick();CHECK(state.interactive);
            w32(lesson+0x354,0xffff);w32(lesson+0x288,3);tick();CHECK(state.tutorial_open);   // A again: it closes
            for(int i=0;i<6;++i){w32(lesson+0x288,4);tick();CHECK(state.tutorial_open && !state.interactive);}
            w32(lesson+0x288,2);w32(lesson+0x354,8);tick();CHECK(!state.tutorial_open);
            w32(lesson+0x288,3);tick();CHECK(!state.tutorial_open);w32(lesson+0x288,2);       // another window in phase 3
        }
        w32(lesson+0x14,0x002800f6);
        w32(lesson+0x288,4);tick();CHECK(!state.tutorial_open);w32(lesson+0x288,2);w32(lesson+0x354,12); // Another one closing.
        w32(lesson+0x10,0x00500005);tick();CHECK(!state.tutorial_open);                  // Not across the top.
        w32(0x021299d0,0);w32(place+0x10,0);w32(lesson+0x10,0x00100000);
    }
    // A tutorial before this visit's card exists shows the original pair, never the held roster.
    state.base.clear();w32(lesson+0x14,0x003800f7);tick();
    CHECK(!state.visible && !state.holding_parent);
    w32(0x021299ec,0);
    // The native help text stays in the lower right of the card. A long line
    // expands left so both its first letter and its last symbol survive.
    std::vector<uint32_t> help(384*216,0);
    // DS columns of the corrected 16:9 picture: the last symbol right of the centre sits at 243.
    lower[10*256+6]=0xcfe7df;lower[10*256+243]=0xffcf6d;
    viewer_ability_cards::draw_help(help,lower.data(),{4,5,246,50},true);
    auto first=std::find(help.begin(),help.end(),0xcfe7df);
    CHECK(first!=help.end() && (first-help.begin())/384>100 && first[237]==0xffcf6d);
    CHECK((first-help.begin())%384==125 && std::find(first+238,first+300,0xffcf6d)==first+300);
    // The box has one width in every picture: opening without words, with a short text and with the longest one.
    const auto left=[&](const std::vector<uint32_t>& c,int y){int x=0;while(x<384 && !c[size_t(y*384+x)])++x;return x;};
    CHECK(left(help,150)==120);
    lower[10*256+243]=0;std::fill(help.begin(),help.end(),0);
    viewer_ability_cards::draw_help(help,lower.data(),{35,13,185,38},true);CHECK(left(help,150)==120);
    viewer_ability_cards::pages::Places place;place.gear={119,27,133,86};
    for(const Rect area:{Rect{35,13,185,38},Rect{4,6,248,52}}){
        std::fill(help.begin(),help.end(),0);viewer_ability_cards::pages::help(help,lower.data(),area,place);CHECK(left(help,90)==119);
    }
}
// The icons are 16 rows high in rows of 14. With the box over a row, the icon above it stays whole and nothing of the
// covered row's own icon is left. Here every icon is a full square in the one colour of its palette.
static void check_covered_icons(const std::vector<uint32_t>& lower, viewer_ability_cards::pages::Places places) {
    namespace pages = viewer_ability_cards::pages;
    namespace shop = viewer_shop;
    constexpr int width = 384;
    viewer_law::Assets assets;
    assets.page_art.tiles.assign(static_cast<size_t>(shop::page_art_tiles * shop::page_art_tile_bytes), 0x11);
    for (size_t i = 0; i < assets.page_art.rgb.size(); ++i) {
        assets.page_art.rgb[i] = 0x100000 + static_cast<uint32_t>(i / 16);
    }
    const viewer_clan::DrawData data{&assets};
    const viewer_jobs_cards::accept::Sheet unit;
    const std::vector<uint32_t> upper(256 * 192, 0);
    const shop::IconMemory icons;
    const pages::UnitLists lists{data, unit, upper.data(), icons, places.gear, {253, 27, 129, 86}};
    places.skills = lists.skills;
    const int icon_x = pages::up::slot_at(places.skills, 0, 4, 1, pages::pitch).icon_x;

    struct Case { int box_height, top; const shop::PageSprite& above; };
    for (const Case& now : {Case{38, 68, shop::sprite_tag_a}, Case{24, 82, shop::sprite_tag_r}}) {
        std::vector<uint32_t> card(width * 216, 0);
        pages::up::gear(card, data, unit, upper.data(), icons, places.gear, 1, true, nullptr, pages::pitch);
        pages::up::skills(card, data, unit, places.skills, 1, true, pages::pitch);
        pages::help(card, lower.data(), {4, 6, 248, now.box_height}, places, pages::list_y, true, &lists);
        const uint32_t colour = assets.page_art.rgb[static_cast<size_t>(now.above.pal * 16 + 1)];
        CHECK(card[static_cast<size_t>(now.top * width + 300)] == 0x123449);
        CHECK(card[static_cast<size_t>((now.top - 2) * width + icon_x + 5)] == colour);
        CHECK(card[static_cast<size_t>((now.top - 1) * width + icon_x + 5)] == colour);
    }
}
// All five names and the bar stay above Help, even at the native text limits.
static void test_jobs_help_cuts_nothing() {
    namespace cards = viewer_jobs_cards;
    constexpr int width = 384;
    constexpr uint32_t ground = 0x445566;
    viewer_jobs::UnitMenuState page;
    page.page = viewer_jobs::UnitMenuPage::jobs;
    page.row = 0;
    page.length = 13;
    viewer_clan::Layout hits;
    std::vector<uint32_t> list(width * 216, ground);
    cards::draw_list(list, {}, hits, page, {}, {}, false);

    std::vector<uint32_t> message(256 * 192, 0x247d86);
    message[6 * 256 + 4] = 0xcfe7df;
    message[57 * 256 + 251] = 0xffcf6d;
    const auto before = list;
    cards::draw_dialog(list, hits, message.data(), {4, 6, 248, 52}, {cards::Overlay::help, true});
    CHECK(hits.pieces.empty());
    // Every row and both arrows remain visible. The first and last ink in Help
    // are inside the card and leave the button row free.
    for (int y = 0; y < 216; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto at = static_cast<size_t>(y * width + x);
            if (x < 126 || y < cards::help_top) {
                CHECK(list[at] == before[at]);
            }
        }
    }
    CHECK(list[138 * width + 130] == 0xcfe7df);
    CHECK(list[189 * width + 377] == 0xffcf6d);
    CHECK(cards::help_button.y > 189 && cards::back_button.y > 189);
}

// The Help box covers a row of the lists under it completely or not at all, in every size it has while it opens.
static void test_help_box_cuts_no_row() {
    namespace abilities = viewer_ability_cards;
    using viewer_layout::Rect;
    constexpr int width = 384;
    constexpr int column = 300; // inside the box and away from its round corners
    const std::vector<uint32_t> lower(256 * 192, 0x247d86);
    const auto box_top = [&](const std::vector<uint32_t>& card) {
        int y = 0;
        while (!card[static_cast<size_t>(y * width + column)]) {
            ++y;
        }
        return y;
    };

    // Ability Info: the second row of EQUIPMENT and ABILITIES begins at 54, the first at 40.
    abilities::pages::Places places;
    places.gear = {119, 27, 133, 86};
    for (int height = 8; height <= 52; ++height) {
        std::vector<uint32_t> card(width * 216, 0);
        abilities::pages::help(card, lower.data(), {4, 6, 248, height}, places);
        const int top = box_top(card);
        CHECK(top <= 112 - (height + 4));
        CHECK((top - 40) % 14 == 0);
    }

    check_covered_icons(lower, places);

    // Set Abilities and the choice pages: names begin at 88, 112, 136 and 160, the marks 14 rows below each.
    for (int height = 8; height <= 56; ++height) {
        std::vector<uint32_t> card(width * 216, 0);
        abilities::draw_help(card, lower.data(), {4, 5, 246, height}, true);
        const int top = box_top(card);
        const int in_ability = (top - 88) % 24;
        CHECK(top <= 185 - (height + 4));
        CHECK(in_ability == 0 || in_ability == 14);
    }
}
// The buttons of Set Abilities follow their words. The places of the last letters are those recorded in English,
// Spanish and French (the Spanish R word is not longer than the English one).
static void test_ability_buttons(){
    namespace a=viewer_ability_cards;
    using viewer_layout::Rect;
    constexpr uint32_t gold=0xe7a634;
    std::vector<uint32_t> lower(256*192,gold);
    const auto same=[](Rect p,Rect q){return p.x==q.x && p.y==q.y && p.w==q.w && p.h==q.h;};
    const auto word=[&](int first,int last,int y){for(int x=first;x<=last;x+=3)lower[(y+6)*256+x]=0xcfe7df;lower[(y+6)*256+last]=0xcfe7df;};
    struct Case {int clear,help,info;Rect clear_at,help_at,choices_at,info_at,back_at;};
    const Case cases[]={{233,200,67,a::clear,a::slots_help,a::choices_help,a::info,a::back},
                        {249,208,67,{164,190,116,16},{288,190,83,16},{252,190,69,16},{154,190,94,16},{325,190,46,16}},
                        {211,235,72,{175,190,78,16},{261,190,110,16},{245,190,84,16},{154,190,87,16},{333,190,38,16}}};
    for(const auto& k:cases){
        std::fill(lower.begin(),lower.end(),gold);
        word(181,k.clear,161);word(181,k.help,177);word(17,k.info,177);
        const auto slots=a::buttons(lower.data(),false),choices=a::buttons(lower.data(),true);
        CHECK(same(slots.clear,k.clear_at) && same(slots.help,k.help_at));
        CHECK(same(choices.help,k.choices_at) && same(choices.info,k.info_at) && same(choices.back,k.back_at));
        // Every word fits in its button, and a tap on the middle of each is that button.
        CHECK(slots.clear_from.w<=slots.clear.w-8 && slots.help_from.w<=slots.help.w-8);
        CHECK(choices.help_from.w<=choices.help.w-8 && choices.info_from.w<=choices.info.w-8);
        CHECK(choices.info.x+choices.info.w<choices.help.x && choices.help.x+choices.help.w<choices.back.x);
        const auto tap=[&](Rect r,bool chooser){return a::key_at(r.x+r.w/2,r.y+8,chooser,chooser?choices:slots);};
        CHECK(tap(slots.clear,false)==DEV_BUTTON_X && tap(slots.help,false)==DEV_BUTTON_Y);
        CHECK(tap(choices.info,true)==DEV_BUTTON_R && tap(choices.help,true)==DEV_BUTTON_Y && tap(choices.back,true)==DEV_BUTTON_B);
    }
    // A button still sliding has its round key further right; without a key there is nothing to wait for.
    for(int x:{167,172,190}){
        std::fill(lower.begin(),lower.end(),gold);
        CHECK(!a::sliding(lower.data(),a::clear_word));
        lower[166*256+x]=lower[166*256+x+11]=lower[161*256+x+5]=0;
        lower[166*256+x+2]=lower[166*256+x+9]=lower[162*256+x+6]=0x7d7d75; // greyed out
        CHECK(a::sliding(lower.data(),a::clear_word)==(x!=167) && !a::sliding(lower.data(),a::help_word));
    }
    {   // "R Ability Info" on its way in, as recorded: only its end, its word without the key, then at its place.
        const auto low=lower;uint32_t* row=lower.data()+182*256;
        const auto put=[&](int left){std::fill_n(row,80,0x1c969eu);for(int x=0;x<71;++x)if(x+left>=0)row[x+left]=x==2 || x==16?0:x>2 && x<16?0xffffef:0xe7a634;};
        std::fill_n(row,80,0x1c969eu);CHECK(!a::info_sliding(lower.data()));
        for(int left:{-45,-18,-4,-1}){put(left);CHECK(a::info_sliding(lower.data()));}
        put(0);CHECK(!a::info_sliding(lower.data()));
        for(int x=0;x<80;++x)if(row[x]==0xe7a634)row[x]=0x715118;else if(row[x]==0xffffef)row[x]=0x7d7d75;
        CHECK(!a::info_sliding(lower.data()));row[2]=0x7d7d75;CHECK(a::info_sliding(lower.data()));
        lower=low;
    }
    CHECK(!a::back_whole(lower.data()));
    lower[4*256+235]=lower[15*256+235]=0;lower[7*256+235]=0xffffef;lower[13*256+248]=0x7d2c14;
    CHECK(a::back_whole(lower.data()));
    std::fill(lower.begin(),lower.end(),gold); // No word to read: the English places.
    CHECK(same(a::buttons(lower.data(),true).info,a::info) && same(a::buttons(lower.data(),false).clear,a::clear));
}
// The list of Set Abilities stands at other columns in French and Spanish (places recorded Dec 22).
static void test_list_columns(){
    namespace a=viewer_ability_cards;
    using dev_game_language::Language;
    const Language all[]={Language::english,Language::french,Language::spanish};
    constexpr uint32_t ground=0x1c969e;
    std::vector<uint32_t> lower(256*192);
    const auto put=[&](int x,int y,uint32_t v){lower[static_cast<size_t>(y*256+x)]=v;};
    const auto is=[](viewer_layout::Rect r,int x,int w){return r.x==x && r.w==w;};
    const int ability[]={38,36,31};
    for(int i=0;i<3;++i){
        std::fill(lower.begin(),lower.end(),ground);
        put(ability[i],145,0x0c1424);put(ability[i]+1,145,0x1ce7e7);put(245,172,0x146d86);put(245,173,0x0c1424);
        for(int k=0;k<3;++k)CHECK(a::landed(lower.data(),true,a::list_columns(all[k]))==(k==i));
        CHECK(!a::landed(lower.data(),false,a::list_columns(all[i]))); // the slot list is another panel
    }
    // Spanish: a bar begins at 175, the mastered star stands left of the bars and is not part of the name.
    const auto es=a::list_columns(Language::spanish);
    std::fill(lower.begin(),lower.end(),ground);
    put(53,95,0xcfe7df);put(104,95,0xcfe7df);put(175,95,0x1c4559);put(238,95,0x1c4559);
    auto row=a::list_row(lower.data(),89,es);
    CHECK(is(row.name,53,52) && is(row.progress,175,64));
    std::fill(lower.begin(),lower.end(),ground);
    put(53,95,0xcfe7df);put(79,95,0xcfe7df);put(156,95,0x241414);put(163,95,0xef9e14);put(170,95,0x241414);
    row=a::list_row(lower.data(),89,es);
    CHECK(is(row.name,53,27) && is(row.progress,156,15));
    // English: the mark is right of 176, and a long name may end anywhere before it.
    std::fill(lower.begin(),lower.end(),ground);
    put(54,95,0xcfe7df);put(172,95,0xcfe7df);put(178,95,0xef9e14);put(240,95,0x241414);
    row=a::list_row(lower.data(),89,a::list_columns(Language::english));
    CHECK(is(row.name,54,119) && is(row.progress,178,63));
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
    for(int k=0;k<4;++k)w16(viewer_jobs::job_change_address+2u*k,static_cast<uint16_t>(v[k]));
}
// Pixels of a colour in the stat rows' change column (left half of the page, right of the values).

// Authored RAM and artificial widgets; no private inputs.
static void test_selected_unit_commands(){
    std::fill(ram.begin(),ram.end(),0);
    constexpr uint32_t manager=0x02007000,command=0x02008000,desc=0x02009000;
    constexpr uint32_t party=0x02006000,roster=0x02006010,rows=0x0200a000;
    set_open_part_count(w32,7);w32(0x02130fc8+12,party);w32(party,0x02132fc0);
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
    {   // The description box maps onto the native text box interior.
        const auto& box=viewer_selected_unit::words_box;
        CHECK(touch(box.x+68,box.y+17).x==75 && touch(box.x+68,box.y+17).y==192+40); // Native tutorial tap.
        CHECK(touch(box.x+box.w-4,box.y+40).x>=0); // Empty space inside the description still belongs to it.
        CHECK(touch(box.x-1,box.y+17).x<0 && touch(box.x+20,box.y+box.h).x<0);
    }
    CHECK(touch(22,47).x<0 && touch(203,201).x<0 && touch(346,201).x<0);
    // Its box opens, takes its letters and closes: ours all the time, or the layer of messages would draw it a second time.
    for (const uint32_t phase : {0u, 1u, 2u, 4u}) {
        w32(desc + 0x288, phase);
        CHECK(read().words_window == desc);
    }
    {   // In French it is lower and narrower. Its words are found there, and every place of our box still answers.
        w32(desc + 0x10, 0x00100010);
        w32(desc + 0x14, 0x002800df);
        w32(desc + 0x288, 2);
        const auto french = read();
        CHECK(french.passive_help && french.words_window == desc && french.help_box.w == 223 && french.help_box.h == 40);
        std::vector<uint32_t> screen(256 * 192, 0x247d86);
        for (const int first_row : {23, 39}) {
            for (int x = 40; x < 50; ++x) {
                screen[static_cast<size_t>((first_row + 4) * 256 + x)] = 0xcfe7df;
            }
        }
        CHECK(viewer_selected_unit::message_words(screen.data(), french.help_box).size() == 2);
        viewer_clan::Layout low;
        viewer_selected_unit::map_help(low, french);
        const auto& box = viewer_selected_unit::words_box;
        for (const int y : {box.y, box.y + box.h / 2, box.y + box.h - 2}) {
            for (const int x : {box.x, box.x + box.w - 1}) {
                const auto place = viewer_clan::touch(low, 384, 216, x, y);
                CHECK(place.x > 16 && place.x < 16 + 223 && place.y > 192 + 16 && place.y < 192 + 16 + 40);
            }
        }
        w16(desc + 0x12, 60); // another message of the game further down
        CHECK(read().words_window == 0 && !read().passive_help);
        w32(desc + 0x10, 0x00100000);
        w32(desc + 0x14, 0x003800ff);
    }
    // "You've mastered new abilities!" stands over the unit list after a battle, in the same place and mode, with no command
    // list behind it. The page does not draw it, so it must not name it: the layer of messages shows it.
    struct { uint32_t place, size; } constexpr mastered[]{
        {0x00100038, 0x00180090}, // English
        {0x00100046, 0x00180073}, // French
        {0x0010002e, 0x001800a4}, // Spanish
    };
    for (const auto& message : mastered) {
        w32(desc + 0x10, message.place);
        w32(desc + 0x14, message.size);
        for (const uint32_t phase : {0u, 1u, 2u, 4u}) {
            w32(desc + 0x288, phase);
            w16(command + 0x10, 256); // the list is out of the screen
            CHECK(!read().visible && read().words_window == 0 && read().help_box.w == 0);
        }
    }
    w16(command + 0x10, 156);
    w32(desc + 0x10, 0x00100000);
    w32(desc + 0x14, 0x003800ff);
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
    // A unit that asks to join has four commands of its own (Hire Unit first) and no button below them: 16 rows lower.
    w8(command + 0x68e, 0);
    w32(command + 0x69c, 0x0002000a);
    w32(command + 0x6a0, 0x000b0004);
    CHECK(!read().visible); // these commands never stand at 88
    w16(command + 0x12, 104);
    CHECK(read().visible && read().interactive && read().commands == 4 && read().y == 104);
    w32(command + 0x69c, 0x00050003);
    w32(command + 0x6a0, 0x00070006);
    CHECK(!read().visible);
    w16(command + 0x12, 88);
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
    set_open_part_count(w32,7);w32(0x02130fc8+12,party);w32(party,0x02132fc0);
    w32(0x02130fc8+16,roster);w32(roster,0x020ddc10);
    CHECK(su::roster_idle({ram.data()}));
    {   // Item List opens over a shown roster card: its (X) tab slides out first, and the card stays over the live roster
        // (story file 1, 2305-2311) until the roster no longer owns input; a card that was not up does not appear.
        su::View v;viewer_fitting_room::Tracker t;t.active=t.unit_menu=t.unit.ok=t.unit.roster=true;t.step=Step::choose_unit;t.fade=256;
        viewer_law::Assets a;a.font.chars.push_back(' ');a.font.image.assign(12,0);a.page_art.tiles.resize(page_art_tiles*page_art_tile_bytes);
        std::vector<uint32_t> none(342*192);IconMemory icons;
        auto tick=[&]{v.update(none.data(),none.data(),none.data(),342,t,a,icons,ram.data());};
        tick();CHECK(!v.visible && !v.holding_parent);
        v.visible=true;
        for(int i=0;i<3;++i){tick();CHECK(!v.visible && !v.interactive && v.holding_parent && v.why==14);}
        w32(0x021299f0,0x02007000);tick();CHECK(!v.visible && !v.holding_parent);w32(0x021299f0,0);
        tick();CHECK(!v.holding_parent);
        // While the page fades, the floor around the frame is undone like the frame, and only for this card.
        const std::vector<uint32_t> floor(384*216,0x404020);viewer_jobs::floor_beyond={floor.data(),342};
        t.fade=128;tick();CHECK(v.faded_floor.size()==floor.size() && v.faded_floor[0]==0x808040 && viewer_jobs::floor_beyond.pixel==floor.data());
        viewer_jobs::floor_beyond={};
    }
    w32(0x021299f0,0x02007000);CHECK(!su::roster_idle({ram.data()})); // a dialog owns input
    {   // a focused command window parked wholly off-screen (x 256) blocks nothing
        constexpr uint32_t manager=0x02007100,parked=0x02007200;
        w32(0x021299ec,manager);w32(manager,parked);w32(parked,0);w32(parked+4,0);w16(parked+0x10,256);w16(parked+0x12,88);
        w32(0x021299f0,parked);CHECK(su::roster_idle({ram.data()}));
        w16(parked+0x10,152);CHECK(!su::roster_idle({ram.data()}));
        w32(0x021299ec,0);
    }
    w32(0x021299f0,0);w32(0x021326d4,2);CHECK(!su::roster_idle({ram.data()})); // a child page
    CHECK(!su::roster_scene_up({ram.data()}));
    {   // The Item List pill keeps the game's (X) picture through a fade: the dimmed tab (level 243, story file 1 frame
        // 2804) no longer has the exact colours the picture is found by, and the pill switched to the drawn letter.
        std::vector<uint32_t> low(256*192,0x8a9669);
        for(int x=150;x<256;++x){low[177*256+x]=0x652c0c;low[178*256+x]=0xffcf55;low[190*256+x]=0;low[189*256+x]=0xae5d14;
            for(int y=179;y<189;++y)low[y*256+x]=0xe7a634;}
        for(int y=179;y<186;++y)for(int x=153;x<160;++x)low[y*256+x]=(x+y)%3?0xffffef:0;
        viewer_law::Assets a;a.font.chars.push_back(' ');a.font.image.assign(12,0);const viewer_clan::DrawData d{&a};
        su::KeyPicture kept;su::Canvas lit(384*216,0x123456),dim=lit,first=lit;
        su::items_legend(lit,d,low.data(),su::roster_pills.items,&kept);
        for(auto& p:low){uint32_t v=0;for(int s=0;s<24;s+=8)v|=(((p>>s)&255u)*243/256)<<s;p=v;}
        std::vector<uint32_t> undone;su::unfade(low.data(),low.size(),243,undone);
        su::items_legend(dim,d,undone.data(),su::roster_pills.items,&kept);
        su::items_legend(first,d,undone.data(),su::roster_pills.items);
        CHECK(kept.ok && dim==lit && first!=lit);
    }
    w32(0x021326d4,0);w32(roster,0x020ddc14);CHECK(!su::roster_idle({ram.data()})); // another scene
    CHECK(!su::roster_scene_up({ram.data()}) && !su::roster_scene_up({nullptr}));
    w32(roster,0x020ddc10);w32(0x021299f0,0x02007000);CHECK(su::roster_scene_up({ram.data()})); // whoever owns input
    // v0.4.3 B + rework: the roster card is the Back target, so none of its panels or pills (but the stats, which the
    // owner put over its left end with the MVP monument, v0.4.7) may cover the formation, its plinths or the selection crystal (measured on the roster screen, rc3740: canvas x 81-289, y 46-178, row by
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
    for(const auto r:{su::roster_header,su::roster_gear,su::roster_skills,su::race_mark,
                      su::roster_pills.select,su::roster_pills.items,su::roster_pills.back})CHECK(clear(r));
    CHECK(su::roster_stats.y>su::roster_header.y+su::roster_header.h+1 && su::roster_stats.y+su::roster_stats.h+1<164); // the HP card
    CHECK(su::roster_stats.x+su::roster_stats.w<116);   // of 24 units only the one at the far left is behind it
    // Selection adds a command list and six complete Help lines in the central gap.
    CHECK(su::command_box.x==148 && su::command_box.y>=su::roster_header.y+su::roster_header.h+2);
    CHECK(su::command_top+5*su::command_h<=su::command_box.y+su::command_box.h-2);
    CHECK(su::command_box.y+su::command_box.h<=su::words_box.y);
    CHECK(su::words_box.x==su::command_box.x && su::words_box.y+su::words_box.h+2<=180);
    CHECK(su::words_box.x+su::words_box.w+1<=su::roster_skills.x+viewer_jobs_cards::decor::dot_dx);
    CHECK(su::key_at(230,205,su::roster_pills)==DEV_BUTTON_B && !su::key_at(100,60,su::roster_pills));
    // Both pages share the same buttons. A and B clear even the tallest modal question.
    using dev_game_language::Language;
    for(const auto l:{Language::english,Language::french,Language::spanish}){
        const auto roster_at=su::roster_pills_of(l),layer_at=su::layer_pills(l);
        for(const auto r:{roster_at.select,roster_at.items,roster_at.back,layer_at.select,layer_at.back})CHECK(clear(r));
        CHECK(layer_at.select.y>=188 && layer_at.select.x+layer_at.select.w<layer_at.back.x);
        CHECK(layer_at.back.x==roster_at.back.x && layer_at.back.y==roster_at.back.y);
        CHECK(su::key_at(layer_at.select.x+5,layer_at.select.y+6,layer_at)==DEV_BUTTON_A);
        CHECK(su::key_at(roster_at.items.x+5,roster_at.items.y+6,layer_at)==0);
        const auto apart=[](viewer_layout::Rect a,viewer_layout::Rect b){return a.x+a.w<b.x || b.x+b.w<a.x || a.y+a.h<b.y || b.y+b.h<a.y;};
        CHECK(apart(roster_at.select,roster_at.items) && apart(roster_at.items,roster_at.back) && apart(roster_at.select,roster_at.back));
        CHECK(su::key_at(roster_at.select.x+9,roster_at.select.y+5,roster_at)==DEV_BUTTON_A);
        CHECK(su::key_at(roster_at.items.x+9,roster_at.items.y+5,roster_at)==DEV_BUTTON_X);
        CHECK(su::key_at(roster_at.back.x+9,roster_at.back.y+5,roster_at)==DEV_BUTTON_B);
        const auto back=viewer_jobs_cards::back_place(l);
        CHECK(back.x + back.w == viewer_jobs_cards::back_button.x + viewer_jobs_cards::back_button.w);
        CHECK(back.x > viewer_jobs_cards::help_button.x + viewer_jobs_cards::help_button.w);
        CHECK(back.x + back.w < viewer_jobs_cards::accept::grown(viewer_jobs_cards::accept::skills_box).x);
    }
    // The formation's taps reach the same point of the game's screen (DS -> canvas +43,+24 at the 16:9 frame's width),
    // never from a panel.
    constexpr int stride=342;
    viewer_clan::Layout hits;
    su::map_roster(hits,stride,su::roster_stats);
    CHECK(viewer_clan::touch(hits,384,216,110,115).x<0);
    CHECK(viewer_clan::touch(hits,384,216,111,115).x==68 && viewer_clan::touch(hits,384,216,111,136).x==68);
    CHECK(viewer_clan::touch(hits,384,216,79,139).x<0 && viewer_clan::touch(hits,384,216,79,140).x==36);
    // The Abilities crest rises above the panel, and the expanded rim starts at 267.
    CHECK(viewer_clan::touch(hits,384,216,269,133).x<0 && viewer_clan::touch(hits,384,216,267,150).x<0);
    CHECK(viewer_clan::touch(hits,384,216,269,126).x==226 && viewer_clan::touch(hits,384,216,279,133).x==236);
    CHECK(viewer_clan::touch(hits,384,216,266,143).x==223 && viewer_clan::touch(hits,384,216,262,133).x==219);
    viewer_clan::Layout plain;
    su::map_roster(plain, stride, su::roster_stats, 0, true, su::roster_gear, false);
    CHECK(viewer_clan::touch(plain,384,216,269,133).x==226 && viewer_clan::touch(plain,384,216,267,150).x<0);
    // A shifted roster moves the tap coordinates, but the crest, rim and
    // all five wrapped equipment names stay put. Only row 133 remains exposed.
    {
        viewer_clan::Layout shifted;
        constexpr int shift = 28;
        constexpr int extra_rows = viewer_fitting_room::equipment_slots * viewer_jobs_cards::unit_page::GearWrap::step;
        auto gear = su::roster_gear;
        gear.h += extra_rows;
        su::map_roster(shifted, stride, su::roster_stats, shift, true, gear);
        const auto at = [&](int x, int y) { return viewer_clan::touch(shifted, 384, 216, x, y); };
        CHECK(at(269, 133).x < 0 && at(279, 133).x == 208);
        CHECK(at(266, 143).x == 195 && at(267, 143).x < 0);
        CHECK(at(291, 132).x == 220 && at(292, 132).x < 0);
        CHECK(at(292, 133).x == 221 && at(292, 133).y == 192 + 109);
        CHECK(at(292, 134).x < 0 && at(326, 133).x == 255 && at(327, 133).x < 0);
    }
    CHECK(viewer_clan::touch(hits,384,216,260,66).x<0);
    CHECK(viewer_clan::touch(hits,384,216,260,67).x==217);
    for(int row=0;row<4;++row)for(int slot=0;slot<6;++slot){
        const int x=194+(row?1:0)-32*row+16*slot,y=64+16*row+8*slot;
        const auto hit=viewer_clan::touch(hits,384,216,x,y);
        if(row==3 && slot==0)CHECK(hit.x<0);else CHECK(hit.x==x-43 && hit.y==192+y-24);
    }
    const auto unit=viewer_clan::touch(hits,384,216,43+150,24+80);
    CHECK(unit.x==150 && unit.y==192+80);
    const auto low=viewer_clan::touch(hits,384,216,43+140,24+145);
    CHECK(low.x==140 && low.y==192+145);
    for(const auto r:{su::roster_header,su::roster_stats,su::roster_gear,su::roster_skills,su::race_mark,
                      su::roster_pills.select,su::roster_pills.items,su::roster_pills.back})
        for(int y=r.y;y<r.y+r.h;y+=3)for(int x=r.x;x<r.x+r.w;x+=3)CHECK(viewer_clan::touch(hits,384,216,x,y).x<0);
    CHECK(viewer_clan::touch(hits,384,216,30,150).x<0); // the portrait
    CHECK(viewer_clan::touch(hits,384,216,100,190).x<0); // the HP card
}
// Every row of the last descender survives wrapping and caching while the native box is away.
static void test_six_lines_stay_inside_their_box() {
    namespace unit = viewer_selected_unit;
    constexpr int letter_rows = 12;
    const std::vector<unit::Word> words(unit::words_lines, unit::Word{{10, 20, unit::words_width - 1, letter_rows}, 3});
    std::vector<unit::WordPosition> places;
    CHECK(unit::place_words(words, places) && places.size() == words.size());
    const auto& inside = unit::words_inside;
    const auto& last = places.back();
    CHECK(places.front().y == inside.y && places.front().source.h == letter_rows);
    CHECK(last.source.h == letter_rows);
    CHECK(last.y + last.source.h == inside.y + inside.h);

    // The three native lines can fill six full lines. Never drop a word or shorten a glyph.
    const std::vector<unit::Word> dense(12,unit::Word{{10,20,52,letter_rows},5});
    viewer_layout::Rect area;
    CHECK(unit::fit_description(dense,places,area) && places.size()==dense.size() && area.x==148);
    for(size_t i=0;i<places.size();++i){
        CHECK(places[i].y==inside.y+letter_rows*static_cast<int>(i/2));
        CHECK(places[i].source.h==letter_rows && places[i].x+52<=inside.x+inside.w);
    }
    // Every source glyph still fits at the old width for a longer translation.
    const std::vector<unit::Word> longer(12,unit::Word{{10,20,60,letter_rows},5});
    CHECK(unit::fit_description(longer,places,area) && area.x==132 && places.size()==longer.size());
    CHECK(places.front().x>=134 && places.back().x+60<=260 && places.back().source.h==letter_rows);
    // The words of the French Dragoon and Warrior, as wide as on the DS. The whole page used to stay away.
    const std::vector<int> dragoon{41, 3,  29, 11, 8,  25, 5,  20, 28, 18, 20, 20, 12, 16,
                                   20, 29, 47, 14, 14, 33, 10, 14, 32, 31, 8,  30, 15, 36};
    const std::vector<int> warrior{35, 3,  48, 13, 15, 11, 48, 39, 20, 37, 32, 10,
                                   48, 14, 53, 5,  14, 21, 32, 48, 11, 44, 40};
    for (const auto& widths : {dragoon, warrior}) {
        std::vector<unit::Word> text;
        for (const int width : widths) {
            text.push_back({{10, 20, width, letter_rows}, 3});
        }
        CHECK(unit::fit_description(text, places, area) && places.size() == text.size());
        CHECK(area.x == unit::widest_words.x && places.back().y + letter_rows <= inside.y + inside.h);
        for (size_t i = 1; i < places.size(); ++i) {
            const auto& before = places[i - 1];
            CHECK(places[i].y > before.y || places[i].x >= before.x + before.source.w + unit::narrow_gap);
        }
    }
    const std::vector<unit::Word> overflow(13,longer[0]);
    CHECK(!unit::fit_description(overflow,places,area) && places.empty());
    constexpr uint32_t letter = 0xcfe7df;
    unit::Canvas canvas(384 * 216);
    const auto row_of = [&](int y) { return canvas.begin() + y * 384 + inside.x; };
    const int last_row = inside.y + inside.h - 1;
    std::fill_n(row_of(inside.y), inside.w, letter);
    std::fill_n(row_of(last_row), inside.w, letter);
    unit::Description description;
    description.keep(canvas);
    const auto drawn = canvas;
    canvas.assign(canvas.size(), 0);
    description.put(canvas);
    CHECK(canvas == drawn);

    // The cached wide text includes its extra columns. A narrow cache excludes the crystal.
    constexpr size_t extra=130*384+136;
    canvas[extra]=letter;
    description.keep(canvas,unit::wide_words);
    canvas[extra]=0;
    description.put(canvas);
    CHECK(canvas[extra]==letter);
    description.keep(canvas,unit::words_box);
    canvas[extra]=0;
    description.put(canvas);
    CHECK(!canvas[extra]);
}

int main(){
    test_selected_unit_roster();
    test_selected_unit_commands();
    test_six_lines_stay_inside_their_box();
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
          src[107*w+175]=0x3456; // A low letter touches the progress: still one line.
          result=viewer_ability_list::compose(src.data(),scratch);
          CHECK(result!=src.data() && result[107*w+47]==0x3456 && result[96*w+248]==0x5678);
          CHECK(result[108*w+47]==0x1234); // The dark line of the letters, hidden by the progress on the DS.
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
    auto info=screen(0x00405a);put(info,60,0,0x0082a2);put(info,200,4,0x00598a);put(info,128,20,0x002830);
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
    for(unsigned i=0;i<viewer_shop::Tracker::scan_frames+2 && !t.set_names;++i)t.update(info.data(),scene.data(),ram.data());
    CHECK(t.tracking && t.step==Step::choose_unit && !t.evasion_known);
    {
        auto sv=[&](Stat s){return static_cast<uint16_t>(viewer_fitting_room::stat_value(t.unit,s,t.equipment));};
        const uint16_t vals[10]={50,235,sv(attack),sv(defense),sv(magick),sv(resistance),sv(move),sv(jump),static_cast<uint16_t>(4+5),sv(speed)};
        for(int k=0;k<10;++k)w16(0x02240000u+2u*k,vals[k]);
        for(unsigned i=0;i<viewer_fitting_room::Tracker::evasion_retry_frames;++i)t.update(info.data(),scene.data(),ram.data());
        CHECK(t.evasion_known && t.active && t.value(evasion)==9);
    }

    // Change Jobs: step 3. The game's page values are gone there; the panel stays up from the first
    // frame with the same numbers (same unit, job and equipment), on the highlighted job's own job row.
    for(int k=0;k<10;++k)w16(0x02240000u+2u*k,0);
    w32(viewer_fitting_room::fitting_room_step_addr,viewer_jobs::change_jobs_step);
    column(0,0,0,0);                                   // the unit's own job highlighted: no column
    const uint64_t before=t.version;
    t.update(info.data(),scene.data(),ram.data());
    CHECK(t.tracking && t.active && t.step==Step::change_job && t.version!=before);
    CHECK(t.evasion_known && t.value(evasion)==9 && t.value(move)==4 && t.value(jump)==2);
    // Another job highlighted (a thief-like column: Jump +1, Evasion +5): the changes are there, the values stay.
    column(0,1,5,0);
    t.update(info.data(),scene.data(),ram.data());
    CHECK(t.active && t.job_change.ok && t.job_change.of(jump)==1 && t.job_change.of(evasion)==5 && t.value(jump)==2);
    // A mage-like column (Move -1); the Yes / Cancel question keeps step 3 and its column.
    column(-1,0,0,0);
    t.update(info.data(),scene.data(),ram.data());
    CHECK(t.job_change.of(move)==-1 && t.job_change.of(jump)==0);
    // Back to the unit menu (step 0): no column, even if the game left values behind.
    column(0,1,5,0);
    w32(viewer_fitting_room::fitting_room_step_addr,0);
    t.update(info.data(),scene.data(),ram.data());
    CHECK(t.step==Step::choose_unit && !t.job_change.ok);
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
        // Yes: job 4, the shield taken off; the game's page is still the old one (with its column).
        w8(rec+0x06,4);w16(rec+0x46,0);
        for(int i=0;i<150;++i){
            j.update(old_page.data(),scene.data(),ram.data());
            CHECK(j.active && j.unit.job==3 && j.value(defense)==30 && j.value(evasion)==9);
        }
        CHECK(j.job_change.of(jump)==1);
        // A cold load mid-change has the new record but no earlier unit. The game keeps its old page
        // until the redraw. The redraw alone must suffice, even while the change column stays in memory.
        viewer_fitting_room::Tracker cold;
        for (int digit = 0; digit < 10; ++digit) {
            cold.digits.known[digit] = true;
            for (int row = 0; row < PD::glyph_h; ++row) {
                cold.digits.glyph[digit][row] = shape(digit, row);
            }
        }
        // During the animation the roster has already discarded the shield. Restore only the
        // witnessed page, using the first real reading of the loaded unit to rebuild its texts.
        using UnitTracker = viewer_fitting_room::Tracker;
        j.digits = cold.digits;
        const auto prior = j.save_prior_job(old_page.data(), ram.data());
        CHECK(prior[0] != 0);
        CHECK(j.save_prior_job(new_page.data(), ram.data()) == UnitTracker::PriorJob{});
        auto loaded = cold;
        loaded.update(old_page.data(), scene.data(), ram.data());
        CHECK(!loaded.active && loaded.unit.job == 4 && !loaded.equipment[1].ok);
        const auto original_version = loaded.version;
        auto wrong_page = old_page;
        draw(wrong_page, 2, 8);
        CHECK(!loaded.restore_prior_job(prior, wrong_page.data(), ram.data()));
        CHECK(!loaded.restore_prior_job(prior, new_page.data(), ram.data()));
        CHECK(!loaded.restore_prior_job({}, old_page.data(), ram.data()));
        for (size_t index = 0; index < prior.size(); ++index) {
            auto invalid = prior;
            invalid[index] ^= 1;
            CHECK(!loaded.restore_prior_job(invalid, old_page.data(), ram.data()));
        }
        CHECK(!loaded.active && loaded.version == original_version && loaded.unit.job == 4);
        CHECK(!loaded.restored_job_change);
        auto gleam = old_page;
        gleam[0] ^= 1;
        CHECK(loaded.restore_prior_job(prior, gleam.data(), ram.data()));
        CHECK(loaded.restored_job_change);
        const auto saved_again = loaded.save_prior_job(gleam.data(), ram.data());
        CHECK(saved_again == prior);
        auto second = cold;
        second.update(old_page.data(), scene.data(), ram.data());
        CHECK(second.restore_prior_job(saved_again, old_page.data(), ram.data()));
        CHECK(second.restored_job_change && second.unit.job == 3);
        second.leave();
        CHECK(!second.restored_job_change);
        CHECK(loaded.active && loaded.unit.job == 3 && loaded.unit.equipment[1] == 11);
        CHECK(std::string(loaded.job_name) == "Knight" && std::string(loaded.equipment[1].name) == "Buckler");
        CHECK(std::string(loaded.ability_line[0].data()) == "Swordplay");
        CHECK(std::string(loaded.ability_line[2].data()) == "Riposte");
        CHECK(loaded.value(attack) == 45 && loaded.value(defense) == 30 && loaded.value(evasion) == 9);
        CHECK(!loaded.restore_prior_job(prior, old_page.data(), ram.data()));
        loaded.update(old_page.data(), scene.data(), ram.data());
        CHECK(!loaded.restored_job_change);
        CHECK(loaded.active && loaded.unit.job == 3 && loaded.job_change.of(jump) == 1);
        loaded.update(new_page.data(), scene.data(), ram.data());
        CHECK(loaded.active && loaded.unit.job == 4 && !loaded.equipment[1].ok);
        CHECK(loaded.value(attack) == 53 && loaded.value(defense) == 20 && loaded.value(evasion) == 5);
        CHECK(loaded.save_prior_job(new_page.data(), ram.data()) == UnitTracker::PriorJob{});

        for (unsigned picture = 0; picture <= cold.page_stable_frames; ++picture) {
            cold.update(old_page.data(), scene.data(), ram.data());
            CHECK(cold.tracking && cold.unit.job == 4 && !cold.evasion_known && !cold.active);
        }
        const auto record_key = cold.key;
        auto incomplete = new_page;
        constexpr int attack_row = 4;
        std::fill_n(incomplete.begin() + PD::row_y[attack_row] * 256, PD::glyph_h * 256, 0x00405a);
        cold.update(incomplete.data(), scene.data(), ram.data());
        CHECK(cold.key == record_key && !cold.active);
        const auto waiting_version = cold.version;
        cold.update(new_page.data(), scene.data(), ram.data());
        CHECK(cold.key == record_key && cold.active && cold.version > waiting_version);
        CHECK(cold.unit.job == 4 && !cold.equipment[1].ok && cold.value(defense) == 20);
        CHECK(cold.value(attack) == 53 && cold.page_attack && cold.value(evasion) == 5);
        CHECK(cold.job_change.of(jump) == 1);

        auto resumed=j;
        set_open_part_count(w32,1);menu_widget(0,0x0213c79c,7,true,13,1);
        resumed.update(old_page.data(),scene.data(),ram.data());
        CHECK(resumed.unit.job==3); // The old values are still explicitly visible.
        resumed.update(info.data(),scene.data(),ram.data());
        CHECK(resumed.menu_state.page==viewer_jobs::UnitMenuPage::jobs && resumed.unit.job==4);
        set_open_part_count(w32,0);
        // The list returns: the game redraws its page for the new unit (no column): so does the panel,
        // on that frame, with every row known (Evasion and Attack read from the game's new page).
        column(0,0,0,0);
        j.update(new_page.data(),scene.data(),ram.data());
        CHECK(j.active && j.unit.job==4 && j.value(move)==3 && j.value(jump)==3 && j.value(defense)==20 && j.value(evasion)==5);
        CHECK(j.page_attack && j.value(attack)==53 && viewer_fitting_room::stat_value(j.unit,attack,j.equipment)==45); // the game's number wins
        CHECK(!j.equipment[1].ok);

        // A state loaded with the page open: its values are there in the first picture, but only if they are this unit's.
        auto loaded_page = j;
        loaded_page.leave();
        const uint32_t job_step = viewer_shop::Ram{ram.data()}.u32(viewer_fitting_room::fitting_room_step_addr);
        w32(viewer_fitting_room::fitting_room_step_addr, 0); // the Unit Menu, as in a battle
        loaded_page.update(new_page.data(), scene.data(), ram.data());
        CHECK(loaded_page.tracking && !loaded_page.active);
        loaded_page.take_loaded_page(old_page.data(), ram.data());
        CHECK(!loaded_page.active);
        loaded_page.take_loaded_page(new_page.data(), ram.data());
        CHECK(loaded_page.active && loaded_page.value(evasion) == 5 && loaded_page.value(attack) == 53);
        w32(viewer_fitting_room::fitting_room_step_addr, job_step);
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
        for(unsigned i=0;i<viewer_shop::Tracker::scan_frames+10;++i)f.update(digit_page.data(),scene.data(),ram.data());
        if(f.digits.read(digit_page.data(),2)==5){        // the authored digits of these values were learnable
            CHECK(f.active && !f.evasion_known && f.value(evasion)==5);
            // The slot step: an info page without digits, a hovered equipped item.
            w32(viewer_fitting_room::fitting_room_step_addr,2);w32(selected_item_addr,10);
            for(unsigned i=0;i<viewer_fitting_room::Tracker::pending_frames*3;++i){
                f.update(info.data(),scene.data(),ram.data());
                CHECK(f.active && f.step==Step::choose_slot && f.value(evasion)==5);
            }
            // Trying an item: the same unit, still known.
            w32(viewer_fitting_room::fitting_room_step_addr,1);w32(selected_item_addr,11);
            for(int i=0;i<5;++i)f.update(info.data(),scene.data(),ram.data());
            CHECK(f.active && f.step==Step::try_item && f.value(evasion)==5);
            // Another job (a different unit state): not carried over.
            w8(rec+0x06,4);w32(viewer_fitting_room::fitting_room_step_addr,2);
            f.update(info.data(),scene.data(),ram.data());
            CHECK(f.value(evasion)<0);
            w8(rec+0x06,3);
        }else CHECK(false); // the test's authored digits must be readable
        w32(viewer_fitting_room::fitting_room_flag_addr,0);w32(viewer_fitting_room::fitting_room_step_addr,0);
    }

    // Another unit on Unit Info: the game's pointer moves one picture before its page does. Name, HP, numbers and items
    // change together, with the page, also with a press every 8 pictures.
    {
        using PD=viewer_fitting_room::PageDigits;
        namespace accept=viewer_jobs_cards::accept;
        auto shape=[](int d,int y){return static_cast<uint8_t>(((d*37+y*11+5)%113)|1);};
        w8(rec+0x06,3);w16(rec+0x46,11);column(0,0,0,0);
        for(int k=0;k<10;++k)w16(0x02240000u+2u*static_cast<unsigned>(k),0);
        constexpr uint32_t other=rec+viewer_fitting_room::unit_record_size;
        for(uint32_t o=0;o<viewer_fitting_room::unit_record_size;++o)w8(other+o,ram[rec+o-ram_base]);
        w8(other+0x06,4);w16(other+0x44,0);w16(other+0x46,0);           // another job, two items fewer
        w32(viewer_fitting_room::fitting_room_flag_addr,0);w32(viewer_fitting_room::fitting_room_step_addr,0);
        viewer_fitting_room::Tracker f;
        // The page of a unit: its "name" (any ink of its own) and its eight values.
        auto page_of=[&](int mark){
            auto s=info;
            for(int x=4;x<4+8*mark;++x)put(s,x+20,3,0xcbe3db);
            auto sv=[&](Stat st){return viewer_fitting_room::stat_value(f.unit,st,f.equipment);};
            const int v[8]={sv(move),sv(jump),mark,sv(speed),sv(attack),sv(defense),sv(magick),sv(resistance)};
            for(int row=0;row<8;++row){int n=v[row],c=0;do{const int d=n%10;
                for(int y=0;y<PD::glyph_h;++y)for(int x=0;x<PD::cell_w;++x)
                    if(shape(d,y)>>x&1)put(s,PD::cell_right-PD::cell_w*(c+1)+1+x,PD::row_y[row]+y,PD::ink);
                n/=10;++c;}while(n);}
            return s;
        };
        const auto step=[&](const std::vector<uint32_t>& page,int n=1){for(int i=0;i<n;++i)f.update(page.data(),scene.data(),ram.data());};
        w32(viewer_fitting_room::unit_ptr_addr,other);step(info);
        const auto second=page_of(5);step(second,viewer_shop::Tracker::scan_frames+10);
        const auto second_sheet=accept::from_tracker(f,second.data());
        w32(viewer_fitting_room::unit_ptr_addr,rec);viewer_fitting_room::Tracker g=f;f=viewer_fitting_room::Tracker{};step(info);
        const auto first=page_of(4);f=g;step(first,viewer_shop::Tracker::scan_frames+10);
        const auto first_sheet=accept::from_tracker(f,first.data());
        CHECK(f.active && f.unit.record==rec && first_sheet.stat!=second_sheet.stat && first_sheet.item!=second_sheet.item);
        for(int press=0;press<12;++press){
            const bool to_second=press%2==0,jobs=press>=6; // then the same on Change Jobs, where the page is four pictures late
            if(press==6){
                w32(viewer_fitting_room::fitting_room_step_addr,viewer_jobs::change_jobs_step);step(first,2);
                CHECK(f.active && f.step==viewer_fitting_room::Step::change_job && f.unit.record==rec);
            }
            const auto& old_page=to_second?first:second;const auto& new_page=to_second?second:first;
            const auto& old=to_second?first_sheet:second_sheet;const auto& now=to_second?second_sheet:first_sheet;
            w32(viewer_fitting_room::unit_ptr_addr,to_second?other:rec);
            for(int i=0;i<(jobs?4:1);++i){                                 // the pointer alone: still the old unit, whole
                step(old_page);const auto still=accept::from_tracker(f,old_page.data());
                CHECK(f.active && still.stat==old.stat && still.item==old.item && still.job==old.job);
            }
            auto s=old;
            for(int i=0;i<7;++i){
                step(new_page);s=accept::from_tracker(f,new_page.data());
                CHECK(f.active && s.stat==now.stat && s.item==now.item && s.job==now.job);
            }
        }
        // A page that never changes does not hold the old unit for good.
        w32(viewer_fitting_room::unit_ptr_addr,other);
        int held=0;while(held<100){step(first);if(f.unit.record==other)break;++held;}
        CHECK(held>=1 && held<=static_cast<int>(viewer_fitting_room::Tracker::unit_wait_frames));
        w32(viewer_fitting_room::unit_ptr_addr,rec);w32(viewer_fitting_room::fitting_room_step_addr,0);
        for(uint32_t o=0;o<viewer_fitting_room::unit_record_size;++o)w8(other+o,0);
    }

    // Set Abilities (moor-g capture 20392..20460): the unit page, a blank page between, then the game's
    // CATEGORY page. The unit stays the same one there.
    {
        auto abil=info;put(abil,223,55,0x101008);put(abil,247,56,0x101008);put(abil,24,75,0x182038);
        put(abil,52,75,0x08b2b2);put(abil,75,77,0x08b2b2);put(abil,29,98,0x182038);
        w8(rec+0x06,3);w16(rec+0x46,11);column(0,0,0,0);
        w32(viewer_fitting_room::fitting_room_flag_addr,0);w32(viewer_fitting_room::fitting_room_step_addr,0);
        const uint16_t vals[10]={50,235,45,30,10,15,4,2,9,55};
        for(int k=0;k<10;++k)w16(0x02240000u+2u*k,vals[k]);
        viewer_fitting_room::Tracker a;
        for(unsigned i=0;i<viewer_fitting_room::Tracker::evasion_retry_frames+viewer_shop::Tracker::scan_frames+4;++i)a.update(info.data(),scene.data(),ram.data());
        CHECK(a.active && !a.set_abilities);
        test_job_widget();
        test_abilities_after_other_pages();
        test_ability_handover();
        test_help_box_cuts_no_row();test_jobs_help_cuts_nothing();
    test_ability_buttons();
        test_list_columns();
        using viewer_jobs::UnitMenuPage;
        test_five_ability_slots();
        set_open_part_count(w32,1);
        menu_widget(0,0x021367e4,0x11f,false,4,1);
        a.update(info.data(),scene.data(),ram.data());CHECK(!a.set_abilities); // Allocated before native entry.
        for(int row=0;row<4;++row){
            menu_widget(0,0x021367e4,7,true,4,row);
            a.update(info.data(),scene.data(),ram.data()); // No category-arrow pixels on most of these pages.
            CHECK(a.active && a.set_abilities && a.menu_state.page==UnitMenuPage::ability_slots && a.menu_state.row==row);
        }
        menu_widget(0,0x021367e4,3,false,4,1);menu_widget(1,0x0213b864,7,true,3,2);set_open_part_count(w32,2);
        a.update(info.data(),scene.data(),ram.data());
        CHECK(a.set_abilities && a.menu_state.page==UnitMenuPage::ability_choices && a.menu_state.row==2);
        // During Back, neither list has focus. The original upper screen
        // still shows the ability and must keep animating until the parent changes.
        menu_widget(1,0x0213b864,3,false,3,2);
        for(unsigned i=2;i<6;++i)menu_widget(i,0x020deb14,3,false,1,0);
        const uint32_t footer=sample_widget+5*0x200;
        w32(footer+0x20,0x001000c8);w32(footer+0x7c,0x20);set_open_part_count(w32,6);
        a.update(info.data(),scene.data(),ram.data());
        CHECK(a.set_abilities && a.menu_state.page==UnitMenuPage::ability_transition && a.menu_state.row==-1);
        CHECK(viewer_jobs::read_unit_menu(Ram{ram.data()},0).page==UnitMenuPage::unknown);
        CHECK(a.menu_state.waiting_slot==-1); // the slots are given back
        {   // The slots and the line of buttons are found wherever they stand in the game's list.
            const uint32_t slots = sample_widget;
            move_open_part(w32, slots, 0, 20);
            move_open_part(w32, footer, 5, 25);
            const auto moved = viewer_jobs::read_unit_menu(Ram{ram.data()}, 0, true);
            CHECK(moved.page == UnitMenuPage::ability_transition && moved.waiting_slot == -1);
            move_open_part(w32, slots, 20, 0);
            move_open_part(w32, footer, 25, 5);
        }
        menu_widget(0,0x021367e4,7,false,4,2);a.update(info.data(),scene.data(),ram.data()); // up, their cursor to come
        CHECK(a.set_abilities && a.menu_state.page==UnitMenuPage::ability_transition && a.menu_state.waiting_slot==2);
        menu_widget(1,0x0213b864,7,false,3,2);a.update(info.data(),scene.data(),ram.data()); // the choices are the page
        CHECK(a.menu_state.page==UnitMenuPage::ability_transition && a.menu_state.waiting_slot==-1);
        menu_widget(0,0x021367e4,3,false,4,1);menu_widget(1,0x0213b864,3,false,3,2);
        w32(footer+0x7c,0x23);a.update(info.data(),scene.data(),ram.data());CHECK(!a.set_abilities);
        set_open_part_count(w32,1);a.update(info.data(),scene.data(),ram.data());CHECK(!a.set_abilities); // Child closed, parent remains allocated.
        menu_widget(0,0x021367e4,7,true,4,3);w32(viewer_fitting_room::fitting_room_flag_addr,1);
        a.update(info.data(),scene.data(),ram.data());CHECK(!a.set_abilities); // Merchant negative.
        set_open_part_count(w32,0);w32(viewer_fitting_room::fitting_room_flag_addr,0);
        for(int k=0;k<10;++k)w16(0x02240000u+2u*k,0);               // the game drops its page values meanwhile
        for(int i=0;i<200;++i){
            a.update(abil.data(),scene.data(),ram.data());
            CHECK(a.active && a.set_abilities);
        }
        a.update(info.data(),scene.data(),ram.data());               // back on the unit page
        CHECK(a.active && !a.set_abilities && a.value(evasion)==9);
        // Another unit while the ability page shows: not this panel's unit, the info layout takes it.
        a.update(abil.data(),scene.data(),ram.data());CHECK(a.set_abilities);
        w32(viewer_fitting_room::unit_ptr_addr,viewer_fitting_room::roster_addr);
        a.update(abil.data(),scene.data(),ram.data());CHECK(!a.tracking && !a.active && !a.set_abilities);
        w32(viewer_fitting_room::unit_ptr_addr,rec);
        // L or R on Set Abilities, by the game's own menu: the card stays and takes the next unit, whether its slot is
        // filled (category arrows on the page) or empty (none). While the page still names the last unit, that one stays.
        constexpr uint32_t other=rec+viewer_fitting_room::unit_record_size;
        for(uint32_t o=0;o<viewer_fitting_room::unit_record_size;++o)w8(other+o,ram[rec+o-ram_base]);
        w8(other+0x06,4);
        for(const auto* slot:{&abil,&info}){
            viewer_fitting_room::Tracker b;
            for(unsigned i=0;i<viewer_fitting_room::Tracker::evasion_retry_frames+viewer_shop::Tracker::scan_frames+4;++i){
                for(int k=0;k<10;++k)w16(0x02240000u+2u*k,vals[k]);
                b.update(info.data(),scene.data(),ram.data());
            }
            CHECK(b.active && b.unit.record==rec);
            for(int k=0;k<10;++k)w16(0x02240000u+2u*k,0);
            set_open_part_count(w32,1);menu_widget(0,0x021367e4,7,true,4,1);
            auto first=*slot,second=*slot;put(first,30,4,0x123456);put(second,30,4,0x654321);
            b.update(first.data(),scene.data(),ram.data());CHECK(b.active && b.set_abilities);
            w32(viewer_fitting_room::unit_ptr_addr,other);
            b.update(first.data(),scene.data(),ram.data());
            CHECK(b.active && b.set_abilities && b.unit.record==rec);
            const auto version=b.version;
            for(int i=0;i<30;++i){
                b.update(second.data(),scene.data(),ram.data());
                CHECK(b.active && b.set_abilities && b.tracking && b.unit.record==other);
            }
            CHECK(b.version!=version && b.menu_state.page==UnitMenuPage::ability_slots);
            w32(viewer_fitting_room::unit_ptr_addr,rec);
            b.update(second.data(),scene.data(),ram.data());b.update(first.data(),scene.data(),ram.data());
            CHECK(b.active && b.set_abilities && b.unit.record==rec);
            // The page is up before any unit was read (it was entered while no card stood): taken over as well.
            viewer_fitting_room::Tracker late;late.update(first.data(),scene.data(),ram.data());
            CHECK(late.active && late.set_abilities && late.unit.record==rec);
            set_open_part_count(w32,0);
        }
        // With no drawn page yet, the ability page leaves it to the info layout (as before).
        viewer_fitting_room::Tracker n;n.update(abil.data(),scene.data(),ram.data());CHECK(!n.tracking);
    }

    std::puts("dev_window_jobs: PASS");
    return 0;
}
