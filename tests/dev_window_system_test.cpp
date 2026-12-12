#include "dev_system_config.hpp"
#include "dev_system_menu.hpp"
#include "dev_system_slots.hpp"
#include "dev_system_transition.hpp"
#include <cstdio>
#include <cstdlib>

static void check(bool ok,int line){
    if(!ok){std::fprintf(stderr,"System menu check failed at line %d\n",line);std::exit(1);}
}
#define CHECK(expr) check((expr),__LINE__)

int main(){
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
