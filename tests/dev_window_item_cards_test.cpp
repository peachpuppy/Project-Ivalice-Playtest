#include "dev_item_cards.hpp"
#include <cstdio>
#include <cstdlib>
static void check(bool result,int line){
    if(!result){std::fprintf(stderr,"Item List check failed at line %d\n",line);std::exit(1);}
}
#define CHECK(result) check((result),__LINE__)
using namespace viewer_item_cards;
int main(){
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
    std::swap(dialog[58*256+33],dialog[74*256+33]);
    std::swap(dialog[58*256+20],dialog[74*256+20]);
    viewer_clan::system_paper(nullptr,canvas);Painter{canvas,hits,nullptr}.dialog(dialog.data(),box,Page::sort);
    CHECK(canvas!=default_highlight && std::count(canvas.begin(),canvas.end(),0x9e3e19u)==1);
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
