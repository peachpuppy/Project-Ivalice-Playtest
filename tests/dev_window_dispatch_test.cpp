#include "dev_dispatch_view.hpp"
#include <cstdio>

using namespace viewer_dispatch;

static bool test_owner(){
    std::vector<uint8_t> ram(4u*1024u*1024u);
    const auto word=[&](uint32_t address,uint32_t value){
        const auto off=address-0x02000000u;
        for(unsigned i=0;i<4;++i)ram[off+i]=static_cast<uint8_t>(value>>(8*i));
    };
    const auto page=[&]{return read({ram.data()});};
    const auto node=[&](unsigned i,uint32_t type,uint32_t command){
        const uint32_t address=0x02290000u+0x100*i;
        word(0x02130fc8u+4*i,address);word(address,type);word(address+0x7c,command);
    };
    word(0x0212ee24,0x00090002);word(0x021310a8,2);
    node(0,0x02135158,0);node(1,0x020deb14,0x63);
    if(page()!=Page::none)return false;
    word(0x0212ee24,0x000c0002);
    if(page()!=Page::leader)return false;
    node(2,0x0213d3dc,0);word(0x021310a8,3);
    if(page()!=Page::original)return false;
    constexpr uint32_t buttons[]={0x11,6,1,2,0x12};
    for(unsigned i=0;i<5;++i)node(i+1,0x020deb14,buttons[i]);
    word(0x021310a8,6);
    if(page()!=Page::place)return false;
    // Browsing a unit for placement: A reads Place Unit (4), R Swap Units (5).
    node(3,0x020deb14,4);node(2,0x020deb14,5); // RAM: {4,2,0x11,0x12,5}
    if(page()!=Page::browse)return false;
    node(3,0x020deb14,1);node(2,0x020deb14,6);
    // A native Yes/No question over the field (spare RAM, build 18): the
    // formation's own window, mode 0x16, 51,64 153x56, owning input.
    constexpr uint32_t manager=0x022a0000,window=0x022b0000;
    word(0x021299ec,manager);word(manager,window);word(window,0);word(window+4,0);
    word(window+0x274,window);word(window+0x270,0x16);word(window+0x10,0x00400033);word(window+0x14,0x00380099);
    word(0x021299f0,window);
    {const auto s=read_state({ram.data()});
     if(s.page!=Page::question || s.box.x!=51 || s.box.y!=64 || s.box.w!=153 || s.box.h!=56)return false;}
    word(window+0x270,0x56);if(page()!=Page::question)return false; // closing in place
    word(window+0x270,0x50);if(page()!=Page::question)return false; // closed, still owning input
    word(window+0x270,0x1066);if(page()!=Page::original)return false; // another kind of window
    word(window+0x270,0x16);word(window+0x10,0x00400004);if(page()!=Page::original)return false; // not over the field
    word(0x021299f0,0);word(window+0x10,0x00400033);
    if(page()!=Page::place)return false;
    node(5,0x020deb14,2); // Missing native Equip control.
    if(page()!=Page::original)return false;
    word(0x0212ee24,0x00090003);
    return page()==Page::none;
}

static bool test_dispatch(){
    Canvas upper(256*192,0xebd38a),lower(256*192,0x799658),out;
    for(int y=26;y<91;++y)for(int x=0;x<4;++x){
        upper[y*256+x]=upper[y*256+255-x]=0xebc369;
    }
    // Dummy markers stand for upper-screen artwork, a capacity digit and
    // two different possible formations. No original game images are used.
    upper[120*256+85]=0x990011;
    upper[191*256+160]=0x10baf3;
    lower[45*256+66]=0xa11441;
    lower[53*256+236]=0x793511;
    lower[110*256+113]=0xad54af;
    lower[110*256+142]=0x77aaff;
    lower[179*256+171]=0x712245;
    Layout hits;
    if(!draw(out,hits,upper.data(),lower.data(),LayoutStage::place))return false;
    const auto picked=viewer_clan::touch(hits,768,432,2*(113-field_source_x),2*(79+40));
    if(picked.x!=113 || picked.y!=302)return false;
    const auto tab=viewer_clan::touch(hits,384,216,351+13,32+9);
    if(tab.x!=236 || tab.y!=245 || out[41*384+364]!=0x793511)return false;
    const auto empty=viewer_clan::touch(hits,384,216,275,120);
    if(empty.x>=0 || out[50*384+39]!=0xa11441 || out[203*384+299]!=0x712245)return false;
    if(out[(52+129)*384+card_content_x+160-(256-roster_width)]!=0x10baf3 ||
       out[(52+130)*384+card_content_x+160-(256-roster_width)]!=0x102828)return false;
    if(!draw(out,hits,upper.data(),lower.data(),LayoutStage::leader))return false;
    if(out[47*384+66]!=0xa11441 || out[(75+129)*384+card_content_x+160-(256-roster_width)]!=0x10baf3)return false;
    lower[98*256+8]=0x223346;
    if(draw(out,hits,upper.data(),lower.data(),LayoutStage::place)||!hits.pieces.empty())return false;
    lower[98*256+8]=0x799658;
    upper[78*256+130]=0x112233;
    if(draw(out,hits,upper.data(),lower.data(),LayoutStage::place))return false;
    upper[78*256+130]=0xebd38a;
    // A neighbour left of the ring after a swap: 178 columns still fit (spare 11620).
    upper[120*256+70]=upper[120*256+247]=0x112233;
    if(!draw(out,hits,upper.data(),lower.data(),LayoutStage::place) ||
       out[(52+29+120-91)*384+card_content_x]!=0x112233 || out[(52+29+120-91)*384+card_content_x+177]!=0x112233 ||
       out[60*384+card_x-1]==0x53372b)return false;
    upper[120*256+70]=upper[120*256+247]=0xebd38a;
    upper[120*256+1]=upper[120*256+254]=0x112233;
    if(draw(out,hits,upper.data(),lower.data(),LayoutStage::leader))return false;
    upper[120*256+1]=upper[120*256+254]=0xebd38a;
    // Browsing: a portrait in the left gutter (authored mask, no game art) is kept
    // out of the field and drawn whole with the bottom row's offset (+24).
    viewer_jobs_portrait::Portrait face{};
    face.left=0;face.top=90;face.width=40;face.height=102;face.pixels.assign(40*102,1);
    for(int y=90;y<192;++y)for(int x=0;x<40;++x)lower[y*256+x]=0x405060;
    if(draw(out,hits,upper.data(),lower.data(),LayoutStage::place))return false; // the plain edges reject it
    Hidden hidden;hidden.face=&face;
    if(!draw(out,hits,upper.data(),lower.data(),LayoutStage::place,hidden))return false;
    if(out[(100+24)*384+5]!=0x405060 || out[(100+9)*384+(35-field_source_x)]==0x405060)return false;
    // A question box: copied whole with the field's offset, its answers tappable.
    Hidden question;question.box={80,90,60,30};
    for(int y=90;y<120;++y)for(int x=80;x<140;++x)lower[y*256+x]=0x223344;
    for(int y=90;y<192;++y)for(int x=0;x<40;++x)lower[y*256+x]=0x799658;
    if(!draw(out,hits,upper.data(),lower.data(),LayoutStage::place,question))return false;
    if(out[(100+9)*384+(100-field_source_x)]!=0x223344)return false;
    const auto yes=viewer_clan::touch(hits,384,216,100-field_source_x,100+9);
    if(yes.x!=100 || yes.y!=192+100)return false;
    return true;
}
// A slide the card cannot draw keeps the last card (no touch targets) for at
// most View::max_hold frames; an unknown state never does.
static bool test_hold(){
    std::vector<uint8_t> ram(4u*1024u*1024u);
    const auto word=[&](uint32_t address,uint32_t value){
        const auto off=address-0x02000000u;
        for(unsigned i=0;i<4;++i)ram[off+i]=static_cast<uint8_t>(value>>(8*i));
    };
    const auto node=[&](unsigned i,uint32_t type,uint32_t command){
        const uint32_t address=0x02290000u+0x100*i;
        word(0x02130fc8u+4*i,address);word(address,type);word(address+0x7c,command);
    };
    word(0x0212ee24,0x000c0002);word(0x021310a8,6);node(0,0x02135158,0);
    constexpr uint32_t buttons[]={0x11,6,1,2,0x12};
    for(unsigned i=0;i<5;++i)node(i+1,0x020deb14,buttons[i]);
    Canvas upper(256*192,0xebd38a),lower(256*192,0x799658);
    for(int y=26;y<91;++y)for(int x=0;x<4;++x)upper[y*256+x]=upper[y*256+255-x]=0xebc369;
    upper[120*256+120]=0x990011; // one roster sprite
    View v;
    v.update(upper.data(),lower.data(),ram.data());
    if(!v.visible || v.hits.pieces.empty())return false;
    lower[100*256+5]=0x223346; // a sliding portrait in the gutter
    for(int i=0;i<View::max_hold;++i){
        v.update(upper.data(),lower.data(),ram.data());
        if(!v.visible || v.native_pair || !v.hits.pieces.empty())return false;
    }
    v.update(upper.data(),lower.data(),ram.data());
    if(v.visible || !v.native_pair)return false;
    lower[100*256+5]=0x799658;
    v.update(upper.data(),lower.data(),ram.data());
    return v.visible;
}
int main(){
    if(!test_owner() || !test_dispatch() || !test_hold())return 1;
    std::puts("dev_window_dispatch: PASS");
    return 0;
}
