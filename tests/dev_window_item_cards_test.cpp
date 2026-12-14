#include "dev_item_cards.hpp"
#include "dev_party_equipment_cards.hpp"
#include <cstdio>
#include <cstdlib>
static void check(bool result,int line){
    if(!result){std::fprintf(stderr,"Item List check failed at line %d\n",line);std::exit(1);}
}
#define CHECK(result) check((result),__LINE__)
using namespace viewer_item_cards;
static void test_party_equipment_owner(){
    namespace gear=viewer_party_equipment;
    std::vector<uint8_t> ram(viewer_shop::ram_size);
    auto word=[&](uint32_t address,uint32_t value){
        std::memcpy(ram.data()+address-viewer_shop::ram_base,&value,4);
    };
    auto widget=[](unsigned i){return 0x02030000u+0x400*i;};
    constexpr uint32_t types[]{0x020dd464,0x020de3a4,0x020def9c,0x02132fc0,0x020ddc10,0x020deb14,0x020deb14,
        0x021367e4,0x020deb14,0x02139d68,0x020deb14,0x0213ae54,0x0213ae54};
    constexpr uint32_t slot=0x02038000,item=0x02039000,manager=0x0203a000,message=0x0203b000;
    constexpr uint32_t count=0x021310a8,step=0x021326d4;
    for(unsigned i=0;i<13;++i){word(0x02130fc8+4*i,widget(i));word(widget(i),types[i]);}
    word(0x021299ec,manager);word(manager,message);word(message+0x270,0x600);
    word(message+0x10,256);word(message+0x14,0x00640064);
    word(widget(5)+0x7c,0x20);word(widget(8)+0x7c,0x22);word(widget(10)+0x7c,0x49);
    word(widget(7)+8,slot);word(slot,0x020b31e8);word(slot+0x9c,6);word(slot+0xa4,1);
    word(widget(9)+8,item);word(item,0x020b31e8);word(item+0x9c,11);word(item+0xa4,0x00040002);
    auto read=[&]{return gear::read({ram.data()});};
    CHECK(gear::read({nullptr}).page==gear::Page::none);
    word(count,9);word(step,2);word(widget(7)+0x78,7);word(slot+0xc4,0x10);
    auto result=read();
    CHECK(result.page==gear::Page::slots && result.interactive && result.row==1 && result.slot==1);
    word(0x021299f0,message);word(message+0x270,0x610);word(message+0x10,0x00480100);
    CHECK(read().page==gear::Page::slots && read().interactive); // Parked parent after cycling units.
    word(message+0x10,0x0048009c);CHECK(read().page==gear::Page::none);
    word(message+0x10,0x00480100);word(message+0x288,2);CHECK(read().page==gear::Page::none);
    word(message+0x288,0);word(0x021299f0,0);word(message+0x270,0x600);
    word(slot+0x9c,4);CHECK(read().page==gear::Page::none); // Set Abilities.
    word(slot+0x9c,6);word(slot+0xc4,0);  // L/R to another unit: picker unfocused, no window (2921-2924)
    CHECK(read().page==gear::Page::slots && read().closing && !read().interactive && !read().rebuild);
    word(widget(7)+0x78,3);CHECK(read().closing && !read().interactive);
    word(widget(7)+0x78,0x107);CHECK(read().page==gear::Page::slots && read().closing && !read().rebuild); // greying
    word(widget(7)+0x78,3);
    word(count,13);word(step,1);word(widget(9)+0x78,0x11f);
    CHECK(read().opening && !read().interactive);
    word(widget(9)+0x78,0x107);word(item+0xc4,0x10);CHECK(read().opening && !read().interactive);
    word(widget(9)+0x78,7);result=read();
    CHECK(result.page==gear::Page::inventory && result.interactive && result.slot==1);
    CHECK(result.first==4 && result.row==6 && result.length==11);
    word(item+0xc4,0);CHECK(read().opening && !read().interactive); // Shoulder changes the original jobs page.
    word(item+0xc4,0x10);
    word(slot+0xc4,0x10);CHECK(read().page==gear::Page::none); // Dual focus.
    word(slot+0xc4,0);word(item+0x9c,6);CHECK(read().page==gear::Page::none);
    word(item+0x9c,11);word(widget(9)+8,0x023ffffc);CHECK(read().page==gear::Page::none);
    word(widget(9)+8,item);word(0x021299f0,message);CHECK(read().page==gear::Page::none);
    word(0x021299f0,0);word(message+0x270,0x1066);CHECK(read().page==gear::Page::none);
    word(message+0x270,0x600);word(message+4,message);CHECK(read().page==gear::Page::none);
    word(message+4,0);word(count,11);CHECK(read().page==gear::Page::none); // Standalone Item List.
    word(count,13);word(widget(3),0x020ddc10);CHECK(read().page==gear::Page::none); // Another menu.
    word(widget(3),types[3]);word(step,0);word(widget(9)+0x78,0x107);word(item+0xc4,0);
    CHECK(read().page==gear::Page::inventory && read().closing && !read().interactive);
    word(widget(9)+0x78,3);word(widget(7)+0x78,0x107);
    CHECK(read().page==gear::Page::slots && read().closing && !read().interactive);
    // Back from the inventory: both lists idle while the game rebuilds its screens (weapon route 2826-2850).
    word(widget(7)+0x78,3);result=read();
    CHECK(result.page==gear::Page::slots && result.rebuild && !result.interactive && !result.opening);
    word(step,2);word(widget(7)+0x78,0x107);word(slot+0xc4,0x10);   // the picker slides back in (2855-2857)
    CHECK(read().page==gear::Page::slots && !read().interactive && !read().rebuild);
    word(step,0);word(widget(7)+0x78,3);word(slot+0xc4,0);
    word(0x021299f0,message);word(message+0x270,0x610);word(message+0x10,0x00480100);
    result=read();  // Back to the Unit Menu: cached controls, its parked command window focused (3045-3060)
    CHECK(result.page==gear::Page::slots && result.leaving && !result.rebuild && !result.interactive);
    word(widget(5)+0x7c,0x23);word(widget(7)+0x78,7);word(slot+0xc4,0x10);word(step,2);
    CHECK(read().page==gear::Page::none); // Unit Menu footer already owns the screen.
}
// The Optimize question (spare RAM, build 23, frames 2972-3092) is the one
// window allowed over the settled slots page; Help and other windows are not.
static void test_equipment_question(){
    namespace gear=viewer_party_equipment;
    std::vector<uint8_t> ram(viewer_shop::ram_size);
    auto word=[&](uint32_t address,uint32_t value){
        std::memcpy(ram.data()+address-viewer_shop::ram_base,&value,4);
    };
    auto widget=[](unsigned i){return 0x02030000u+0x400*i;};
    constexpr uint32_t types[]{0x020dd464,0x020de3a4,0x020def9c,0x02132fc0,0x020ddc10,0x020deb14,0x020deb14,
        0x021367e4,0x020deb14};
    constexpr uint32_t slot=0x02038000,manager=0x0203a000,message=0x0203b000,ask=0x0203c000;
    for(unsigned i=0;i<9;++i){word(0x02130fc8+4*i,widget(i));word(widget(i),types[i]);}
    word(0x021310a8,9);word(0x021326d4,2);
    word(0x021299ec,manager);word(manager,message);word(message+0x270,0x600);
    word(message+0x10,256);word(message+0x14,0x00640064);word(message+4,ask);
    word(ask,message);word(ask+0x274,ask);word(ask+0x270,0x176);word(ask+0x288,7);
    word(ask+0x10,0x0010000f);word(ask+0x14,0x004800e2);word(0x021299f0,ask);
    word(widget(5)+0x7c,0x20);word(widget(8)+0x7c,0x22);word(widget(7)+0x78,7);
    word(widget(7)+8,slot);word(slot,0x020b31e8);word(slot+0x9c,6);word(slot+0xa4,5);
    auto read=[&]{return gear::read({ram.data()});};
    auto r=read();
    CHECK(r.page==gear::Page::question && !r.interactive && r.question==gear::Question::open);
    CHECK(r.box_x==15 && r.box_y==16 && r.box_w==226 && r.box_h==72 && r.row==5);
    word(ask+0x288,4);CHECK(read().question==gear::Question::open);      // answered, box still up
    word(ask+0x288,2);CHECK(read().page==gear::Page::none);
    word(ask+0x288,0);word(ask+0x270,0x166);word(0x021299f0,0);
    CHECK(read().question==gear::Question::opening);
    word(ask+0x288,2);CHECK(read().question==gear::Question::opening); // phases 0-2 while opening
    word(ask+0x288,0);
    word(ask+0x270,0x170);word(ask+0x288,4);word(0x021299f0,ask);
    CHECK(read().question==gear::Question::closing);
    word(ask+0x270,0x176);
    word(slot+0xc4,0x10);CHECK(read().page==gear::Page::none);            // list focused: not this question
    word(slot+0xc4,0);word(ask+0x274,0);CHECK(read().page==gear::Page::none);
    word(ask+0x274,ask);word(ask+0x270,0x1066);word(ask+0x288,2);word(0x021299f0,0);
    CHECK(read().page==gear::Page::none);                                 // not the page's own Help window
    word(ask+0x270,0x176);word(ask+0x288,7);word(0x021299f0,ask);word(0x021326d4,1);
    CHECK(read().page==gear::Page::none);
    word(0x021326d4,2);word(ask+0x10,0x001000a0);CHECK(read().page==gear::Page::none); // off the screen

    // Drawing: background at the ring and corners stays the (halved) card.
    std::vector<uint32_t> lower(256*192,0x4d4934);
    gear::State s;s.page=gear::Page::question;s.box_x=15;s.box_y=16;s.box_w=226;s.box_h=72;
    for(int y=18;y<86;++y)for(int x=17;x<238;++x)lower[y*256+x]=0x247d86;
    for(int x=17;x<238;++x)lower[17*256+x]=lower[86*256+x]=0;
    for(int y=18;y<86;++y)lower[y*256+16]=lower[y*256+238]=lower[y*256+239]=0;
    for(int x=18;x<240;++x)lower[87*256+x]=0;
    std::vector<uint32_t> c(viewer_clan::width*viewer_clan::height,0x808080);
    gear::dim(c);CHECK(c[0]==0x404040);
    viewer_clan::Layout hits;
    CHECK(gear::question_box(c,hits,lower.data(),s));
    CHECK(c[50*viewer_clan::width+100]==0x247d86 && c[50*viewer_clan::width+16]==0);
    CHECK(c[17*viewer_clan::width+16]==0x404040);      // rounded corner shows the card
    CHECK(c[16*viewer_clan::width+100]==0x404040);     // the window's outer ring is not copied
    CHECK(c[50*viewer_clan::width+240]==0x404040);
    const auto tap=viewer_clan::touch(hits,viewer_clan::width,viewer_clan::height,60,70);
    CHECK(tap.x==60 && tap.y==192+70);
    lower[40*256+16]=0x247d86;                         // outline not complete yet (opening)
    CHECK(!gear::question_box(c,hits,lower.data(),s) && hits.pieces.empty());
}
// The slots page's own Help window (main-PC RAM, build 25, frames 2542-2647): opening 0x1066 phase 0 with
// the list unfocused, open 0x1066 phase 2 with the list keeping input, closing 0x1067 unfocused.
static void test_equipment_help(){
    namespace gear=viewer_party_equipment;
    std::vector<uint8_t> ram(viewer_shop::ram_size);
    auto word=[&](uint32_t address,uint32_t value){
        std::memcpy(ram.data()+address-viewer_shop::ram_base,&value,4);
    };
    auto widget=[](unsigned i){return 0x02030000u+0x400*i;};
    constexpr uint32_t types[]{0x020dd464,0x020de3a4,0x020def9c,0x02132fc0,0x020ddc10,0x020deb14,0x020deb14,
        0x021367e4,0x020deb14};
    constexpr uint32_t slot=0x02038000,manager=0x0203a000,message=0x0203b000,help=0x0203c000;
    for(unsigned i=0;i<9;++i){word(0x02130fc8+4*i,widget(i));word(widget(i),types[i]);}
    word(0x021310a8,9);word(0x021326d4,2);
    word(0x021299ec,manager);word(manager,message);word(message+0x270,0x600);
    word(message+0x10,256);word(message+0x14,0x00640064);word(message+4,help);
    word(help,message);word(help+0x274,help);word(help+0x270,0x1066);word(help+0x288,2);
    word(help+0x10,0x00040002);word(help+0x14,0x004800fc);word(help+0x320,0xffffffff);
    word(widget(5)+0x7c,0x20);word(widget(8)+0x7c,0x22);word(widget(7)+0x78,7);
    word(widget(7)+8,slot);word(slot,0x020b31e8);word(slot+0x9c,6);word(slot+0xa4,2);word(slot+0xc4,0x10);
    auto read=[&]{return gear::read({ram.data()});};
    auto r=read();
    CHECK(r.page==gear::Page::slots && r.interactive && r.help==gear::Help::open && r.row==2);
    word(slot+0xa4,0);CHECK(read().row==0 && read().help==gear::Help::open);   // Help follows the slot
    word(help+0x288,0);word(slot+0xc4,0);r=read();                           // opening (2542-2549)
    CHECK(r.page==gear::Page::slots && !r.interactive && r.closing && r.help==gear::Help::opening);
    word(help+0x288,2);word(help+0x270,0x1067);r=read();                     // closing (2642-2646)
    CHECK(r.page==gear::Page::slots && !r.interactive && r.help==gear::Help::closing);
    word(help+0x270,0x1066);word(slot+0xc4,0x10);
    word(0x021299f0,help);CHECK(read().page==gear::Page::none);              // owns input: not Help
    word(0x021299f0,0);word(help+0x320,0x00110010);CHECK(read().page==gear::Page::none); // has answers
    word(help+0x320,0xffffffff);word(help+0x10,0x0010000f);CHECK(read().page==gear::Page::none); // elsewhere
    word(help+0x10,0x00040002);word(0x021326d4,1);CHECK(read().page==gear::Page::none);
    word(0x021326d4,2);word(widget(7)+0x78,3);CHECK(read().page==gear::Page::none);
    word(widget(7)+0x78,7);CHECK(read().help==gear::Help::open);

    // Rows hidden under the game's box come from the clean frame; only the cursor marker moves.
    std::vector<uint32_t> clean(256*192,0x3c6dd7),live(256*192,0x247d86),out;
    const auto dot=gear::slot_marker(2),square=gear::slot_marker(0);
    clean[dot.y*256+dot.x+3]=0xff8600;clean[square.y*256+square.x+3]=0x002445;
    clean[1*256+1]=0x123456;live[100*256+1]=0x654321;
    gear::help_patch(out,live.data(),clean,2,1);
    CHECK(out[1*256+1]==0x123456 && out[100*256+1]==0x654321 && out[gear::help_cover*256]==0x247d86);
    const auto m1=gear::slot_marker(1),m0=gear::slot_marker(0);
    CHECK(out[m1.y*256+m1.x+3]==0xff8600 && out[m0.y*256+m0.x+3]==0x002445);  // cursor on row 1 now
    gear::help_patch(out,live.data(),clean,2,4);
    CHECK(out[m1.y*256+m1.x+3]==0x002445 && out[m0.y*256+m0.x+3]==0x002445);  // cursor below the box

    // The box: the game's backing at 2,4 252x72, one line of lettering at DS x 10, rows 11-22.
    std::vector<uint32_t> lower(256*192,0x4d4934);
    for(int y=5;y<76;++y)for(int x=3;x<254;++x)lower[y*256+x]=0x247d86;
    for(int y=11;y<23;++y)for(int x=10;x<86;x+=2)lower[y*256+x]=0xcfe7df;
    viewer_law::Assets assets;const viewer_clan::DrawData d{&assets};
    std::vector<uint32_t> c(viewer_clan::width*viewer_clan::height,0x808080);
    viewer_clan::Layout hits;
    hits.map({135,53,105,16},133,21);hits.map({135,101,105,16},133,69);       // slot rows 0 and 3
    CHECK(gear::help_box(c,hits,d,lower.data()));
    CHECK(c[150*viewer_clan::width+100]==0x808080);                          // above the strip: the card
    CHECK(c[190*viewer_clan::width+200]==0x247d86);                          // the box fill
    bool letters=false;
    for(int y=161;y<211;++y)for(int x=5;x<80;++x)letters|=c[y*viewer_clan::width+x]==0xcfe7df;
    CHECK(letters);
    CHECK(c[160*viewer_clan::width+300]==0x808080);                          // the strip's right part stays
    bool row0=false,row3=false;
    for(const auto& p:hits.pieces){row0|=p.source.y==53;row3|=p.source.y==101;}
    CHECK(!row0 && row3);                                                     // row 0 lies under the DS box
    const auto tap=viewer_clan::touch(hits,viewer_clan::width,viewer_clan::height,100,190);
    CHECK(tap.x>=165 && tap.x<201 && tap.y>=192+177 && tap.y<192+190);       // the box closes Help (Y)
    for(int y=11;y<23;++y)lower[y*256+250]=0xcfe7df;                           // a line too wide to copy
    CHECK(!gear::help_box(c,hits,d,lower.data()));
    for(int y=11;y<23;++y)lower[y*256+250]=0x247d86;
    for(int i=1;i<4;++i)for(int y=11+16*i;y<23+16*i;++y)for(int x=10;x<200;x+=2)lower[y*256+x]=0xcfe7df;
    std::fill(c.begin(),c.end(),0x808080);
    CHECK(gear::help_box(c,hits,d,lower.data()));                            // four lines: taller box
    CHECK(c[155*viewer_clan::width+100]!=0x808080 && c[140*viewer_clan::width+100]==0x808080);
}
static void test_equipment_category_edges(){
    Canvas lower(256*192,0x9a9367), wide(width*viewer_clan::height,0);
    viewer_clan::Layout hits;
    lower[256+161]=0xf7a614; // Crown above the old bar.
    lower[2*256+160]=0x5d2400; // Its original dark outline.
    lower[20*256+164]=0; // A black sprite pixel protrudes through the old bottom rule.
    for(bool expanded:{false,true}){
        const int x=expanded?64:-11,y=expanded?4:2;
        hits.pieces.clear();
        viewer_party_equipment::inventory_header(wide,hits,lower.data(),expanded);
        CHECK(wide[(y+1)*width+x+161]==0xf7a614 && wide[(y+2)*width+x+160]==0x5d2400);
        CHECK(wide[(y+1)*width+x+158]!=0x9a9367 && wide[(y+20)*width+x+164]==0);
        const auto touch=viewer_clan::touch(hits,width,viewer_clan::height,x+161,y+1);
        CHECK(touch.x==161 && touch.y==193);
    }
}
static void test_item_dialogs(const Canvas& background){
    std::vector<uint8_t> ram(viewer_shop::ram_size);
    auto word=[&](uint32_t address,uint32_t value){
        std::memcpy(ram.data()+address-viewer_shop::ram_base,&value,4);
    };
    const uint32_t manager=0x02038000,node=0x02039000;
    const uint32_t types[]{0x020dd464,0x020de3a4,0x020def9c,0x02139d68,0x020deb14,0x0213ae54,0x0213ae54};
    word(0x021310a8,7);
    for(unsigned i=0;i<7;++i){
        word(0x02130fc8+i*4,0x02030000+i*4);word(0x02030000+i*4,types[i]);
    }
    word(0x021299ec,manager);word(manager,node);word(node+0x274,node);
    word(node+0x270,0x166);word(node+0x318,2);word(node+0x320,0x00040003);
    word(node+0x10,0x0010000b);word(node+0x14,0x004800e9);
    State state;
    state.visible=true;state.page=Page::list;state.canvas=background;
    state.list.assign(pixels,0x3865ba);state.valid_list=true;
    state.hits.map({1,1,8,8},1,1);
    Canvas upper(pixels,0x102030),lower(pixels,0);
    viewer_shop::Tracker shop;
    auto draw=[&]{state.update(upper.data(),lower.data(),shop,nullptr,nullptr,false,ram.data());};
    CHECK(item_dialog(ram.data()).page==Page::sort && !item_dialog(ram.data()).settled);
    draw();CHECK(state.canvas==background && state.hits.pieces.empty());
    for(int y=18;y<86;++y)std::fill_n(lower.data()+y*256+13,228,0x247d86);
    std::fill_n(lower.data()+25*256+30,20,0xcfe7df);
    word(node+0x288,7);word(node+0x270,0x176);word(node+0x31c,1);
    CHECK(!item_dialog(ram.data()).settled); // Other or absent global modal.
    word(0x021299f0,node);word(node+0x31c,2);CHECK(!item_dialog(ram.data()).settled);
    word(node+0x31c,1);CHECK(item_dialog(ram.data()).settled);
    draw();CHECK(state.page==Page::sort && !state.hits.pieces.empty());
    // After returning from Equipment, the same prompt allocates slots 12/13.
    word(node+0x318,0x10102);word(node+0x320,0x000d000c);word(node+0x31c,0x10001);
    lower[74*256+20]=0xffcf55;lower[74*256+33]=0xff4d0c;
    lower[58*256+20]=0x002445;lower[58*256+33]=0x1c243c;
    draw();CHECK(item_dialog(ram.data()).cursor==1 && state.page==Page::sort);
    const auto cancel_selected=state.canvas;
    const auto yes=viewer_clan::touch(state.hits,width,viewer_clan::height,93,128);
    const auto cancel=viewer_clan::touch(state.hits,width,viewer_clan::height,235,128);
    CHECK(yes.y>=192+52 && yes.y<192+68 && cancel.y>=192+68 && cancel.y<192+84);
    CHECK(viewer_clan::touch(state.hits,width,viewer_clan::height,30,60).y<192);
    word(node+0x31c,0x10000);draw();
    CHECK(item_dialog(ram.data()).cursor==0 && state.canvas!=cancel_selected);
    const auto confirmed=state.canvas;
    word(node+0x288,4);word(node+0x270,0x170);
    draw();CHECK(state.canvas==confirmed && state.hits.pieces.empty());
    word(manager,0);CHECK(item_dialog(ram.data()).inspected && item_dialog(ram.data()).page==Page::none);
    word(manager,node);word(node+4,node);CHECK(!item_dialog(ram.data()).inspected);
    word(node+4,0x023fffff);CHECK(item_dialog(ram.data()).page==Page::none);
    word(node+4,0);word(node,node+4);CHECK(item_dialog(ram.data()).page==Page::none);
    word(node,0);word(node+0x320,0xffff000c);CHECK(item_dialog(ram.data()).page==Page::none);
    word(node+0x320,0x000c000c);CHECK(item_dialog(ram.data()).page==Page::none);
    word(node+0x320,0x000d000c);word(node+0x14,0x003800fc);
    CHECK(item_dialog(ram.data()).page==Page::none); // Another two-choice box.
    word(node+0x320,0x00110010);word(node+0x270,0x76);
    CHECK(item_dialog(ram.data()).page==Page::none); // Jobs confirmation.
    word(0x021299f0,0);word(node+0x318,0);word(node+0x320,0xffffffff);
    word(node+0x270,0x106);word(node+0x350,1);word(node+0x354,0xffff0000);
    word(node+0x10,0x00100031);word(node+0x14,0x0018009e);
    for(auto phase:{0u,1u,2u,3u,4u}){
        word(node+0x288,phase);
        const auto hint=item_dialog(ram.data());
        CHECK(hint.page==Page::hint && hint.settled==(phase==2));
    }
    word(node+0x288,2);draw();CHECK(state.page==Page::hint && !state.hits.pieces.empty());
    word(0x021299f0,0x0203a000);word(node+0x354,0xffff0009);
    CHECK(item_dialog(ram.data()).settled); // Previous Unit Menu retained; the Y button acquired slot 9.
    draw();CHECK(state.page==Page::hint && !state.hits.pieces.empty());
    const auto shown_hint=state.canvas;
    word(node+0x354,0xffffffff);word(node+0x288,4);
    CHECK(item_dialog(ram.data()).page==Page::hint && !item_dialog(ram.data()).settled);
    draw();CHECK(state.canvas==shown_hint && state.hits.pieces.empty());
    word(node+0x288,2);CHECK(!item_dialog(ram.data()).settled); // Button hasn't been allocated.
    word(node+0x354,0xffff0009);word(node+0x14,0x003800fc);word(node+0x288,1);
    CHECK(item_dialog(ram.data()).page==Page::none); // Different message entering with the same mode.
    word(node+0x14,0x0018009e);word(node+0x10,0x00040002);
    CHECK(item_dialog(ram.data()).page==Page::none);
    word(node+0x10,0x00100031);word(0x021299f0,0);
    word(node+0x270,0x100);word(node+0x288,4);draw();CHECK(state.hits.pieces.empty());
    word(node+0x270,0x1066);word(node+0x288,2);
    word(node+0x350,3);word(node+0x354,0x00020001);
    CHECK(item_dialog(ram.data()).page==Page::none); // Blizzard Help in the Item List itself.
    state.page=Page::abilities;state.ability=lower;draw();CHECK(state.page==Page::help);
    word(node+0x270,0x106);CHECK(item_dialog(ram.data()).page==Page::none);
    CHECK(item_dialog(nullptr).page==Page::none);
}
// Slots page (v0.4.3 B + rework): on the one roster placement the units stand at the lower left (measured on the
// Equipment screen, slots 2500: canvas x 0-209 from y 118, row by row below), with the game's portrait (x < 76 from
// y 116) and HP card (x < 132 from y 164). No panel or control of the slots page covers any of them.
static void test_equipment_slot_places(){
    namespace gear=viewer_party_equipment;
    struct Band {int top,bottom,left,right;};
    constexpr Band formation[]={{118,119,110,118},{120,131,107,134},{132,143,100,164},{144,155,75,186},{156,167,68,203},
                                {168,179,36,204},{180,191,0,209},{192,203,0,208},{204,215,0,177}};
    auto clear=[&](viewer_layout::Rect r){
        const int x0=r.x,x1=r.x+r.w,y0=r.y,y1=r.y+r.h+1;  // with the box shadow
        for(const auto& f:formation)if(y0<=f.bottom && y1>=f.top && x0<=f.right && x1>=f.left)return false;
        return !(x0<76 && y1>=116) && !(x0<132 && y1>=164) && x0>=0 && y0>=0 && x1<384 && y1<216;
    };
    for(const auto r:{gear::slot_list,gear::slot_abilities,gear::remove_pill,gear::help_pill,gear::close_help_pill,
                      viewer_layout::Rect{250,3,131,148}})CHECK(clear(r));
    // The Optimize row (the last) ends inside the list box; three ability rows fit their column.
    CHECK(gear::slot_row_y+80+14<=gear::slot_list.y+gear::slot_list.h-2);
    CHECK(gear::slot_abilities.y+12+3*31<=gear::slot_abilities.y+gear::slot_abilities.h-2);
    // The list, the ABILITIES column and the status panel do not overlap.
    CHECK(gear::slot_abilities.x+gear::slot_abilities.w<gear::slot_list.x && gear::slot_list.x+gear::slot_list.w<250);
}
static void test_eligible_footer(){
    using viewer_party_equipment::eligibility::footer;
    constexpr int stride=342;
    constexpr uint32_t solid=0x1e3546,light=0x99aa77,dark=0x708855;
    std::vector<uint32_t> wide(stride*192,dark);
    std::vector<uint32_t> card(384*216,solid);
    const auto blank=card;
    footer(card,nullptr,stride);
    footer(card,wide.data(),stride);
    CHECK(card==blank);
    const int widths[]={0,4,8,12,16,20,24,28,30,28,24,20,16,12,8,4};
    for(int y=0;y<192;++y)for(int x=0;x<stride;++x)
        if(x%32<widths[y%16])wide[y*stride+x]=light;
    footer(card,wide.data(),256);
    CHECK(card==blank);
    wide[180*stride+145]=0xff00ff; // character in the original scene
    footer(card,wide.data(),stride);
    for(int y=0;y<216;++y)for(int x=0;x<384;++x){
        const auto expected=y<199?solid:(x%32<widths[(y-24)%16]?light:dark);
        CHECK(card[y*384+x]==expected);
    }
}
int main(){
    test_eligible_footer();
    test_equipment_slot_places();
    test_equipment_question();
    test_equipment_help();
    test_party_equipment_owner();
    test_equipment_category_edges();
    Canvas upper(pixels,0x102030),lower(pixels,0x304050);
    auto set=[](Canvas& c,int x,int y,uint32_t value){c[y*256+x]=value;};
    set(upper,60,4,0x0082a2);set(upper,200,4,0x00598a);set(upper,20,68,0x00ebdb);set(upper,44,70,0x3028aa);
    set(lower,70,39,0x3865ba);set(lower,200,39,0x3865ba);set(lower,64,110,0x203886);
    set(lower,250,12,0xe7a634);set(lower,8,12,0);set(lower,246,12,0);
    set(lower,50,48,0xcfe7df);
    viewer_shop::Tracker shop;State state;
    state.update(upper.data(),lower.data(),shop,nullptr);
    CHECK(state.visible && state.page==Page::list && !state.hits.pieces.empty());
    const auto rendered=state.canvas;
    test_item_dialogs(rendered);
    Canvas dim(pixels,0x82919a);
    state.update(dim.data(),dim.data(),shop,nullptr);
    CHECK(state.visible && state.canvas==rendered && state.hits.pieces.empty());
    for(unsigned i=0;i<=State::bridge;++i)state.update(dim.data(),dim.data(),shop,nullptr);
    CHECK(!state.visible && state.list.empty());
    state.update(upper.data(),lower.data(),shop,nullptr);
    state.update(dim.data(),dim.data(),shop,nullptr,nullptr,true);
    CHECK(!state.visible);
    set(upper,226,46,0x2c65be);set(upper,241,132,0x089e9e);
    set(lower,117,164,0x517155);set(lower,151,169,0x597d61);set(lower,216,160,0x517155);
    state.update(upper.data(),lower.data(),shop,nullptr);
    CHECK(!state.visible);
    set(upper,226,46,0);std::fill(lower.begin(),lower.end(),0u);
    set(lower,128,24,0x34beff);set(lower,240,24,0x34beff);
    set(lower,150,36,0x3c6dd7);set(lower,200,36,0x3c6dd7);
    state.update(upper.data(),lower.data(),shop,nullptr);
    CHECK(!state.visible); // Shop uses this same page.
    std::vector<uint8_t> ram(viewer_shop::ram_size);
    auto write=[&](unsigned addr,unsigned value){
        std::memcpy(ram.data()+addr-viewer_shop::ram_base,&value,4);
    };
    const unsigned root[]={0x020dd464,0x020de3a4,0x020def9c,0x02132fc0,0x020ddc10,0x020deb14,0x020deb14,
                           0x02139d68,0x020deb14,0x0213ae54,0x0213ae54};
    for(unsigned i=0;i<11;++i){
        write(0x02130fc8+4*i,0x02030000+4*i);write(0x02030000+4*i,root[i]);
    }
    write(0x021310a8,11);
    CHECK(menu_owner(ram.data())==Owner::item_list);
    // Same inventory widgets nested below Change Equipment. Never hold the
    // roster over that menu, including after Back with those children alive.
    {
        auto gear=ram;
        auto put=[&](unsigned a,unsigned v){std::memcpy(gear.data()+a-viewer_shop::ram_base,&v,4);};
        constexpr unsigned slot=0x02030200,footer=0x02030300,list=0x02030400;
        for(int i=7;i<11;++i)put(0x02130fc8+4*(i+2),0x02030000+4*i);
        put(0x02130fc8+28,slot);put(0x02130fc8+32,footer);
        put(slot,0x021367e4);put(slot+8,list);put(footer,0x020deb14);
        put(list,0x020b31e8);put(list+0x9c,6);put(0x021310a8,13);
        CHECK(menu_owner(gear.data())==Owner::equipment);
        state.update(dim.data(),dim.data(),shop,nullptr,nullptr,false,gear.data());
        CHECK(!state.visible && !state.hold_previous_parent);
        const auto parent_footer=0x02030000+5*4,items=0x02030000+7*4;
        put(parent_footer+0x7c,0x20);put(items+0x78,0x107);
        CHECK(menu_owner(gear.data())==Owner::equipment); // Back slide from gear
        put(parent_footer+0x7c,0x23);put(items+0x78,3);
        CHECK(menu_owner(gear.data())==Owner::roster); // allocated, hidden
        put(items+0x78,0x107);
        CHECK(menu_owner(gear.data())==Owner::item_list); // opening via X
        put(items+0x78,7);
        CHECK(menu_owner(gear.data())==Owner::item_list); // open, including Sort
        put(items+0x78,3);
        CHECK(menu_owner(gear.data())==Owner::roster); // Back to party
    }
    state.update(dim.data(),dim.data(),shop,nullptr,nullptr,true,ram.data());
    CHECK(!state.visible && state.hold_previous_parent && state.hits.pieces.empty());
    Canvas slide=dim;
    for(int x:{30,90,229})set(slide,x,153,0x0c0c24);
    set(slide,30,154,0x71baeb);set(slide,229,154,0x6db6eb);
    set(slide,30,157,0x0c1c86);set(slide,90,157,0x0c1c86);
    CHECK(list_slide(slide.data())==131);
    state.update(dim.data(),slide.data(),shop,nullptr,nullptr,true,ram.data());
    CHECK(!state.visible && state.hold_previous_parent);
    set(slide,50,176,0xcfe7df);set(slide,210,176,0xcff7f7);
    state.update(dim.data(),slide.data(),shop,nullptr,nullptr,true,ram.data());
    CHECK(!state.visible && state.hold_previous_parent);
    slide=dim;
    for(int x:{30,90,229})set(slide,x,132,0x0c0c24);
    set(slide,30,133,0x71baeb);set(slide,229,133,0x6db6eb);
    set(slide,30,136,0x0c1c86);set(slide,90,136,0x0c1c86);
    set(slide,50,155,0xcfe7df);set(slide,210,155,0xcff7f7);
    // Partial second row has real numeric ink, but a gold footer covers its icon.
    set(slide,209,174,0xcff7f7);set(slide,50,180,0xcfe7df);set(slide,31,178,0xffcf55);
    state.update(dim.data(),slide.data(),shop,nullptr,nullptr,true,ram.data());
    CHECK(state.visible && !state.hold_previous_parent && state.list[45*256+50]==0xcfe7df && state.hits.pieces.empty());
    CHECK(state.list[70*256+50]==0 && state.list[68*256+31]==0);
    CHECK(!opening_row(slide.data(),167));
    // A name-colored footer fragment cannot invent an item in an otherwise empty row.
    Canvas empty_row(pixels,0x184159);set(empty_row,52,96,0xcfe7df);
    CHECK(!opening_row(empty_row.data(),93));set(empty_row,209,96,0xcff7f7);
    CHECK(opening_row(empty_row.data(),93));
    for(unsigned i=0;i<State::bridge+4;++i)state.update(dim.data(),dim.data(),shop,nullptr,nullptr,false,ram.data());
    CHECK(state.visible && state.hits.pieces.empty());
    state.update(upper.data(),lower.data(),shop,nullptr,nullptr,false,ram.data());
    CHECK(state.page==Page::abilities);
    Canvas floor=dim;
    set(floor,117,164,0x517155);set(floor,151,169,0x597d61);set(floor,216,160,0x517155);
    state.update(dim.data(),floor.data(),shop,nullptr,nullptr,false,ram.data());
    CHECK(!state.visible && !state.hold_previous_parent && state.dismissed);
    state.update(dim.data(),dim.data(),shop,nullptr,nullptr,false,ram.data());
    CHECK(!state.visible);
    write(0x021310a8,7);
    CHECK(menu_owner(ram.data())==Owner::roster);
    state.update(dim.data(),dim.data(),shop,nullptr,nullptr,false,ram.data());
    CHECK(!state.visible);
    write(0x021310a8,11);write(0x02130fc8,0xffffffffu);
    CHECK(menu_owner(ram.data())==Owner::unknown);
    write(0x021310a8,29);
    CHECK(menu_owner(ram.data())==Owner::unknown);
    Canvas dialog(pixels,0),canvas;viewer_clan::Layout hits;
    const Rect box{13,18,228,68};
    for(int y=18;y<86;++y)std::fill_n(dialog.data()+y*256+13,228,0x247d86);
    set(dialog,20,74,0xffcf55);set(dialog,33,74,0xff4d0c);
    set(dialog,20,58,0x002445);set(dialog,33,58,0x1c243c);
    viewer_clan::system_paper(nullptr,canvas);Painter{canvas,hits,nullptr}.dialog(dialog.data(),box,Page::sort);
    const auto default_highlight=canvas;
    CHECK(std::count(canvas.begin(),canvas.end(),0x9e3e19u)==1);
    auto yes=viewer_clan::touch(hits,width,viewer_clan::height,93,128);
    auto cancel=viewer_clan::touch(hits,width,viewer_clan::height,235,128);
    CHECK(yes.y>=192+52 && yes.y<192+68 && cancel.y>=192+68 && cancel.y<192+85);
    viewer_clan::system_paper(nullptr,canvas);Painter{canvas,hits,nullptr}.dialog(dialog.data(),box,Page::sort,1);
    CHECK(canvas==default_highlight);
    viewer_clan::system_paper(nullptr,canvas);Painter{canvas,hits,nullptr}.dialog(dialog.data(),box,Page::sort,0);
    const auto game_selected_yes=canvas;
    CHECK(game_selected_yes!=default_highlight); // The stock pixels still show Cancel.
    std::swap(dialog[58*256+33],dialog[74*256+33]);
    std::swap(dialog[58*256+20],dialog[74*256+20]);
    viewer_clan::system_paper(nullptr,canvas);Painter{canvas,hits,nullptr}.dialog(dialog.data(),box,Page::sort);
    CHECK(canvas==game_selected_yes && std::count(canvas.begin(),canvas.end(),0x9e3e19u)==1);
    Canvas media(pixels,0xe7a634);
    set(media,160,183,0);set(media,171,177,0);set(media,168,182,0xffffef);set(media,175,181,0xffffef);
    set(media,171,184,0xaeae96);set(media,185,182,0xcfe7df);
    viewer_clan::system_paper(nullptr,canvas);hits.pieces.clear();
    Painter{canvas,hits,nullptr}.pill(media.data(),true,302,68);
    const int face=302+(68-36)/2;
    CHECK(canvas[(185+7)*width+face+5]==0xaeae96);
    CHECK(canvas[(185+6)*width+face-6]==0xe7a634);
    set(media,168,182,0);hits.pieces.clear();Painter{canvas,hits,nullptr}.pill(media.data(),true,302,68);
    CHECK(hits.pieces.empty());
    std::fill(media.begin(),media.end(),0x3865ba);
    set(media,23,43,0xff8600);set(media,37,47,0xcf6013);set(media,52,47,0xcfe7df);
    viewer_clan::system_paper(nullptr,canvas);Painter{canvas,hits,nullptr}.description(media.data(),{});
    CHECK(canvas[(48+8)*width+208+7]==0xcf6013);
    CHECK(canvas[(48+8)*width+228+6]==Painter::brown);
}
