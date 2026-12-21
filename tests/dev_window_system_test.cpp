#include "dev_system_config.hpp"
#include "dev_system_menu.hpp"
#include "dev_system_slots.hpp"
#include "dev_system_transition.hpp"
#include "dev_quick_save.hpp"
#include "dev_wide_sheets.hpp"
#include <cstdio>
#include <cstdlib>

static void check(bool ok,int line){
    if(!ok){std::fprintf(stderr,"System menu check failed at line %d\n",line);std::exit(1);}
}
#define CHECK(expr) check((expr),__LINE__)

static void check_quick_save(){
    using namespace viewer_quick_save;
    std::vector<uint8_t> memory(viewer_shop::ram_size);
    const viewer_shop::Ram ram{memory.data()};
    auto put=[&](uint32_t address,uint32_t value){
        for(unsigned i=0;i<4;++i)memory.at(address-viewer_shop::ram_base+i)=uint8_t(value>>(8*i));
    };
    constexpr uint32_t manager=0x02001000,dialog=0x02002000,table=0x021312dc;
    CHECK(!viewer_quick_save::read({},0).node);
    put(0x021299ec,manager);put(manager,0x023ffffc);
    CHECK(!viewer_quick_save::read(ram,0).node);
    put(manager,dialog);put(dialog+0x274,dialog);
    put(dialog+0x10,0x200002);put(dialog+0x14,0x6800fb);
    put(dialog+0x318,0x102);put(dialog+0x320,0x50004);
    put(dialog+0x270,0x26);put(dialog+0x1a0,1);put(dialog+0x1a8,0x300);
    put(dialog+0x19c,table);
    CHECK(!viewer_quick_save::read(ram,0).node);
    for(unsigned i=0;i<2;++i){
        const auto a=table+20*i;
        put(a,10);put(a+4,100+16*i);put(a+8,245);put(a+12,116+16*i);put(a+16,1);
    }
    State state;
    Canvas pixels;
    viewer_clan::Layout hits;
    auto step=[&](int frame){return compose(state,ram,frame,{},pixels,hits);};
    CHECK(step(1) && state.last.cancel && hits.pieces.empty());
    put(dialog+0x270,0x36);put(dialog+0x1a0,2);put(dialog+0x1a8,4096);
    put(dialog+0x288,7);put(0x021299f0,dialog);put(dialog+0x318,0x10102);
    CHECK(step(2) && state.last.cancel && state.last.interactive);
    const auto cancel=pixels;
    for(int y=142;y<178;++y)for(int x=40;x<344;++x){
        const auto p=viewer_clan::touch(hits,1536,864,x*4,y*4);
        const int first=192+100+(y>=160?16:0);
        CHECK(p.x>=10 && p.x<245 && p.y>=first && p.y<first+16);
    }
    CHECK(viewer_clan::touch(hits,384,216,41,141).x<0);
    put(dialog+0x318,0x102);
    CHECK(step(3) && !state.last.cancel && cancel!=pixels);
    put(dialog+0x318,0x20102);
    CHECK(!viewer_quick_save::read(ram,dialog).node);
    put(dialog+0x318,0x10102);put(dialog+0x19c,table+4);
    CHECK(!viewer_quick_save::read(ram,dialog).node);
    put(dialog+0x19c,0);put(dialog+0x270,0x76);put(dialog+0x1a0,3);
    put(dialog+0x1a8,0x100);
    CHECK(!viewer_quick_save::read(ram,0).node);
    CHECK(step(4) && state.last.cancel && hits.pieces.empty());
    // A retiring dialog may still occupy the list on the last visible frame.
    put(dialog+0x270,0);
    CHECK(step(5) && pixels[108*384+192]==0 && hits.pieces.empty());
    CHECK(!step(6));
    put(manager,0);
    CHECK(!step(7));
}

static void check_name_prompt(){
    namespace sheet=viewer_wide_sheets;
    std::vector<uint8_t> memory(viewer_shop::ram_size);
    const viewer_shop::Ram ram{memory.data()};
    auto put=[&](uint32_t a,uint32_t n){
        for(unsigned i=0;i<4;++i)memory.at(a-viewer_shop::ram_base+i)=uint8_t(n>>(8*i));
    };
    constexpr uint32_t grid=0x02001000,manager=0x02002000,n=0x02003000,table=0x021312dc;
    sheet::Canvas pixels(256*192),canvas;
    for(int y=0;y<166;++y){
        pixels[y*256+6]=pixels[y*256+249]=0x9e5534;
        pixels[y*256+7]=0x7d4d2c;
    }
    pixels[166*256+6]=pixels[166*256+249]=pixels[167*256+7]=0x7d4d2c;
    pixels[166*256+7]=0x9e5534;
    CHECK(!sheet::keyboard_rows(pixels.data(),ram));
    put(0x021d51a8,0x003c000a);put(0x021d51bc,grid);
    put(grid+0x90,0x006c00aa);put(grid+0x94,0x00120011);put(grid+0x98,0x000a0006);put(grid+0xa0,60);
    CHECK(sheet::keyboard_rows(pixels.data(),ram)==168);
    put(grid+0xa0,59);CHECK(!sheet::keyboard_rows(pixels.data(),ram));
    put(grid+0xa0,60);
    put(0x021299ec,manager);put(n+0x274,n);put(n+0x318,0x10102);
    sheet::NamePrompt prompt;
    viewer_clan::Layout hits;
    auto draw=[&](){prompt.draw(canvas,{},pixels.data(),168,hits,ram);};
    auto tap=[&](int x,int y){return viewer_clan::touch(hits,768,432,2*x,2*y);};
    for(int w:{106,131}){
        const int x=(256-w)/2;
        put(manager,0);put(0x021299f0,0);
        for(int y=68;y<124;++y)std::fill_n(&pixels[y*256+x],w,0xae4d2c);
        draw();const auto clean=canvas;
        CHECK(tap(310,138).x>=0);
        put(manager,n);put(n+0x10,(68u<<16)+x);put(n+0x14,(56u<<16)+w);
        put(n+0x19c,table);put(n+0x1a0,1);put(n+0x1a8,768);put(n+0x288,0);
        for(unsigned i=0;i<2;++i){
            const auto p=table+20*i;
            put(p,x+8);put(p+4,88+16*i);put(p+8,x+w-8);put(p+12,104+16*i);put(p+16,1);
        }
        draw();CHECK(hits.pieces.empty() && canvas==clean);
        for(int y=69;y<123;++y)std::fill_n(&pixels[y*256+x+1],w-2,0x963c2c);
        pixels[95*256+128]=0xff4d0c;
        draw();CHECK(hits.pieces.empty() && canvas[107*384+192]==0xff4d0c);
        put(0x021299f0,n);put(n+0x1a0,2);put(n+0x1a8,4096);put(n+0x288,7);
        draw();CHECK(hits.pieces.size()==2 && tap(310,138).x<0);
        for(int py=88;py<120;++py)for(int px=x+8;px<x+w-8;++px){
            auto t=tap(px+64,py+12);CHECK(t.x==px && t.y==py+192);
        }
        prompt.reset();canvas.clear();draw();
        CHECK(canvas[107*384+192]==0xff4d0c && hits.pieces.size()==2);
        put(table+4,89);draw();CHECK(hits.pieces.empty());
        put(table+4,88);put(n+0x19c,0);draw();CHECK(hits.pieces.empty());
        put(manager,0);draw();CHECK(tap(310,138).x>=0 && prompt.behind.empty());
    }
}

static void check_sheets(){
    namespace sheet=viewer_wide_sheets;
    using viewer_auction_house::fade;
    using viewer_clan::touch;
    sheet::Canvas src(256*192),canvas;
    viewer_clan::Layout hits;
    auto set=[&](int x,int y,uint32_t v){src[y*256+x]=v;};
    auto s=src.data();
    CHECK(!sheet::records_light(s) && !sheet::keyboard_rows(s));
    set(49,188,0xe79e4d);set(191,188,0xae6534);
    set(57,191,0xd76534);set(193,191,0xe79e4d);
    CHECK(sheet::strip_only(s));
    set(2,8,0x00cc44);
    CHECK(!sheet::strip_only(s));
    std::fill(src.begin(),src.end(),0);
    for(int k=1;k<=16;++k){
        set(105,10,fade(0x4d1c1c,k));
        for(int i=0;i<10;i++){
            set(105,29+i*15,fade(i%2?0x9e3c3c:0x86343c,k));
            set(238,29+i*15,fade(0x241424,k));
        }
        CHECK(sheet::records_light(s)==k);
        set(235,174,fade(0xffcf55,k));
        sheet::records(s,k,{},canvas,hits);
        CHECK(hits.pieces.empty()==(k!=16));
    }
    for(int x=320;x<365;++x){
        auto t=touch(hits,384,216,x,193);
        CHECK(t.x>=223 && t.x<256 && t.y>=192+173 && t.y<384);
    }
    // Back can destroy the table geometry during a fade. Preserve the
    // full-brightness ledger, with no clickable area and no compounded dimming.
    sheet::LedgerExit closing;
    closing.ready(50);
    auto full=canvas;
    sheet::Canvas partial(256*192);
    for(int k=15;k>=1;--k){
        partial[123]=fade(0xffffff,k);
        CHECK(closing.dim(partial.data(),canvas,hits,66-k));
        CHECK(hits.pieces.empty());
        CHECK(canvas[30*384+34]==fade(full[30*384+34],k));
    }
    partial[123]=0;
    CHECK(!closing.dim(partial.data(),canvas,hits,66));
    closing.ready(70);
    partial[123]=0x888888;
    CHECK(!closing.dim(partial.data(),canvas,hits,73));
    closing.ready(74);
    CHECK(closing.dim(partial.data(),canvas,hits,75));
    partial[123]=0xffffff;
    CHECK(!closing.dim(partial.data(),canvas,hits,76));
    set(235,174,0);
    sheet::records(s,16,{},canvas,hits);
    CHECK(hits.pieces.empty());
    for(int i=0;i<3;i++)set(238,29+i*15,0);
    CHECK(!sheet::records_light(s));
    for(int rows:{8,80,168}){
        std::fill(src.begin(),src.end(),0);
        for(int y=0;y<rows-2;y++){
            set(6,y,0x9e5534);set(7,y,0x7d4d2c);set(248,y,0x9e5534);
        }
        set(6,rows-2,0x7d4d2c);set(248,rows-2,0x7d4d2c);
        set(7,rows-2,0x9e5534);set(7,rows-1,0x7d4d2c);
        CHECK(sheet::keyboard_rows(s)==rows);
        sheet::keyboard(canvas,{},s,rows,hits);
        CHECK(hits.pieces.empty()==(rows!=168));
    }
    for(int i=0;i<60;++i)for(int dx:{0,11,22})for(int dy:{0,9,18}){
        int row=i/10,col=i%10;
        auto t=touch(hits,1536,864,4*(24+24*col+dx),4*(69+20*row+dy));
        CHECK(t.x>=16 && (t.x-16)/17==col && t.y>=239 && (t.y-239)/18==row);
    }
    CHECK(touch(hits,384,216,310,103).y>=192+80 && touch(hits,384,216,310,103).y<192+108);
    CHECK(touch(hits,384,216,28,48).x==15);
    CHECK(touch(hits,384,216,245,48).x==173);
    for(int i=0;i<3;i++){
        auto t=touch(hits,384,216,64+i*60,50);
        CHECK(t.x>=35+i*47 && t.x<73+i*47);
    }
    CHECK(touch(hits,384,216,310,138).y>=192+112);
    set(201,119,0x65452c);set(237,119,0x65452c);
    sheet::keyboard(canvas,{},s,168,hits);
    CHECK(touch(hits,384,216,310,138).x<0 && touch(hits,384,216,310,103).x>=0);
    set(201,119,0xae4d2c);set(237,119,0xae4d2c);
    sheet::keyboard(canvas,{},s,168,hits);
    CHECK(touch(hits,384,216,310,138).y>=192+112);
    CHECK(touch(hits,384,216,150,20).x<0);
    set(248,0,0);
    CHECK(!sheet::keyboard_rows(s));
}

int main(){
    check_name_prompt();
    check_sheets();
    check_quick_save();
    using namespace viewer_clan;
    std::vector<uint32_t> lower(256*192,0x963c2c),canvas;
    Layout hits;
    auto set=[&](int x,int y,uint32_t rgb){lower[y*256+x]=rgb;};
    // A window with the same fill as a menu must not take over input.
    CHECK(!viewer_system_menu::matches(lower.data()));
    CHECK(!viewer_system_config::matches(lower.data()));
    viewer_system_slots::State state{};
    viewer_system_slots::update(state,lower.data());
    CHECK(!viewer_system_slots::active(state));
    CHECK(viewer_system_slots::directions(state,0x12)==0x12);
    // A synthetic three-row command menu. Its wider hit areas must all lead
    // back inside the corresponding original command (also at laptop scale).
    set(181,10,0xef6545);set(200,59,0);
    set(197,15,1);set(196,31,2);set(196,49,3);
    CHECK(viewer_system_menu::matches(lower.data()));
    viewer_system_menu::compose(lower.data(),{},canvas,hits);
    for(int row=0;row<3;++row){
        const int y=36+row*17;
        for(int x:{254,301,313,361}){
            const auto at=touch(hits,1616,909,(x*1616+width-1)/width,(y*909+height-1)/height);
            CHECK(at.y==192+14+row*16 && at.x>=184 && at.x<240);
        }
    }
    CHECK(touch(hits,width,height,290,12).x<0);
    CHECK(canvas[width+244]==viewer_system_menu::transparent);
    set(200,59,0x121212);
    CHECK(!viewer_system_menu::matches(lower.data()));
    // Both occupied files are fabricated. The game owns the selection: the
    // viewer changes only the directions presented by the side-by-side layout.
    std::fill(lower.begin(),lower.end(),0);
    set(5,10,0x964534);set(9,23,0x141414);
    set(2,31,0x966d5d);set(2,169,0x382c28);
    set(10,40,0xffefbe);
    set(32,79,0xe7e7ae);set(32,149,0xe7e7ae);
    viewer_system_slots::update(state,lower.data());
    CHECK(viewer_system_slots::active(state) && state.selected==0);
    // The source's instruction strip once became a second header by sampling
    // the left edge of every scanline as the new card's backdrop.
    set(0,8,0x964534);
    viewer_system_slots::compose(state,lower.data(),lower.data(),canvas,nullptr,{},hits);
    CHECK(canvas[9*width+width/2]==0xae7d3c);
    CHECK(viewer_system_slots::directions(state,DEV_BUTTON_RIGHT|DEV_BUTTON_B)==(DEV_BUTTON_DOWN|DEV_BUTTON_B));
    CHECK(viewer_system_slots::directions(state,DEV_BUTTON_LEFT|DEV_BUTTON_A)==(DEV_BUTTON_UP|DEV_BUTTON_A));
    set(10,40,0);set(10,110,0xffefbe);
    viewer_system_slots::update(state,lower.data());
    CHECK(state.selected==1);
    for(int y=66;y<118;++y)for(int x=65;x<186;++x)set(x,y,0x963c2c);
    viewer_system_slots::update(state,lower.data());
    CHECK(state.stage==viewer_system_slots::Stage::confirm && state.selected==1);
    CHECK(viewer_system_slots::directions(state,DEV_BUTTON_B)==DEV_BUTTON_B);
    // The game highlights Cancel first, then moves its two orange glyph inks
    // to Overwrite when selected. Only the Save dialog carries those inks.
    for(int selected_answer:{1,0}){
        for(int row=0;row<2;++row){
            const int y=84+16*row;
            set(80,y,row==selected_answer?0xff4d0c:0x3c1c1c);
            set(81,y,row==selected_answer?0xffcf6d:0xdfd7cf);
        }
        for(auto page:{viewer_system_slots::Page::save,viewer_system_slots::Page::load}){
            auto dialog=state;
            dialog.page=page;
            viewer_system_slots::compose(dialog,nullptr,lower.data(),canvas,nullptr,{},hits);
            for(int row=0;row<2;++row){
                const bool orange=page==viewer_system_slots::Page::save && row==selected_answer;
                const int x=row?307:173;
                CHECK(canvas[149*width+x]==(orange?0xff4d0cu:0x3c1c1cu));
                CHECK(canvas[149*width+x+1]==(orange?0xffcf6du:0xdfd7cfu));
            }
        }
    }
    for(int y=66;y<118;++y)for(int x=65;x<186;++x)set(x,y,0);
    viewer_system_slots::update(state,lower.data());
    CHECK(state.stage==viewer_system_slots::Stage::pick && state.selected==1);
    set(5,10,0);
    viewer_system_slots::update(state,lower.data());
    CHECK(!viewer_system_slots::active(state));
    CHECK(viewer_system_slots::directions(state,DEV_BUTTON_RIGHT)==DEV_BUTTON_RIGHT);
    // A moving confirmation on an identified slot screen must keep the last
    // real card, but tapping that old card must no longer reach a save slot.
    namespace transition=viewer_system_transition;
    transition::State motion;
    std::vector<uint32_t> wide(342*192,0);
    set(5,10,0x964534);
    canvas.assign(width*height,0x876543);
    auto present=[&](transition::Page p){
        return transition::step(motion,p,lower.data(),lower.data(),wide.data(),342,canvas,hits,{},nullptr);
    };
    CHECK(present(transition::Page::slots)==transition::Page::slots);
    for(int y=82;y<=102;++y)for(int x=97;x<158;++x)set(x,y,0x963c2c);
    hits.map({10,10,40,14},25,100);
    CHECK(present(transition::Page::none)==transition::Page::cover);
    CHECK(canvas.front()==0x876543 && hits.pieces.empty());
    // Owner's Legion flash (Dec 8): "Saving data..." slides wider than the old 55..200 window,
    // and on closing the box can already be gone. Both keep the last slot picture, for at most
    // 10 frames after the page was last recognised.
    for(int y=82;y<=102;++y)for(int x=97;x<158;++x)set(x,y,0);
    canvas.assign(width*height,0x111111);
    CHECK(present(transition::Page::slots)==transition::Page::slots);
    for(int y=66;y<=101;++y)for(int x=12;x<244;++x)set(x,y,0x963c2c);
    canvas.assign(width*height,0x222222);
    CHECK(present(transition::Page::none)==transition::Page::cover && canvas.front()==0x111111);
    for(int y=66;y<=101;++y)for(int x=12;x<244;++x)set(x,y,0);
    for(int i=2;i<=10;++i)CHECK(present(transition::Page::none)==transition::Page::cover);
    CHECK(canvas.front()==0x111111);
    CHECK(present(transition::Page::none)!=transition::Page::cover);
    set(5,10,0);
    CHECK(present(transition::Page::none)==transition::Page::none);
}
