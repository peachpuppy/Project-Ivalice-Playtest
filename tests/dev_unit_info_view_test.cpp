// v0.4.3 B + rework: the Unit Info presenter (runtime/dev_unit_info_view.hpp). Authored pixels only.
#include "dev_unit_info_view.hpp"
#include "dev_selected_unit_state.hpp"
#include <cstdio>
#include <cstdlib>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"unit info view check failed at %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)

namespace ui=viewer_unit_info;
struct Box {int x,y,w,h;};
constexpr int stride=342;
constexpr uint32_t floor_a=0x8a9669,floor_b=0xa2ae79,unit=0xc04020,panel_a=0x103850,panel_b=0x07576b;

// A 16:9 frame: the roster's floor and one unit at (ux,100).
static std::vector<uint32_t> frame(int ux){
    std::vector<uint32_t> f(static_cast<size_t>(stride)*192);
    for(int y=0;y<192;++y)for(int x=0;x<stride;++x)f[static_cast<size_t>(y)*stride+x]=((x/16+y/8)%2)?floor_a:floor_b;
    for(int y=100;y<110;++y)for(int x=ux;x<ux+8;++x)f[static_cast<size_t>(y)*stride+x]=unit;
    return f;
}
// A card: the roster scene with one panel.
static ui::Canvas card(const std::vector<uint32_t>& f,Box r,uint32_t colour){
    ui::Canvas c;
    viewer_jobs::roster_scene(c,f.data(),stride);
    for(int y=r.y;y<r.y+r.h;++y)for(int x=r.x;x<r.x+r.w;++x)c[static_cast<size_t>(y)*ui::width+x]=colour;
    return c;
}
static uint32_t at(const ui::Canvas& c,int x,int y){return c[static_cast<size_t>(y)*ui::width+x];}

int main(){
    ui::Presenter p;
    constexpr Box a{3,3,100,40},b{270,3,100,40};
    const int uy=100+viewer_jobs::roster_y; // the unit's canvas row
    // Entry: the rows still show the game's windows (rendered for no card): the game's own picture.
    auto f=frame(150);
    auto ca=card(f,a,panel_a);
    p.update(1,&ca,10,0,f.data(),stride);
    CHECK(!p.use && p.game);
    // Rows without windows: the card itself.
    p.update(1,&ca,10,1,f.data(),stride);
    CHECK(p.use && p.live_card && p.out==ca);
    // Another layout: its panels dissolve in, the old ones out; the roster under neither is live (the unit moved).
    f=frame(160);
    auto cb=card(f,b,panel_b);
    p.update(1,&cb,20,1,f.data(),stride);
    CHECK(p.use && p.live_card);
    CHECK(at(p.out,10,10)!=panel_a && at(p.out,10,10)!=at(cb,10,10));  // A's panel fading out
    CHECK(at(p.out,300,10)!=panel_b);                                  // B's panel fading in
    CHECK(at(p.out,160,uy)==unit && at(p.out,152,uy)!=unit);           // the unit where it is now, no trail
    for(int i=0;i<ui::Presenter::fade_frames;++i)p.update(1,&cb,20,1,f.data(),stride);
    CHECK(p.out==cb && p.fade_left==0);
    // The card holds its parent page: its panels over the live roster, no touch targets.
    f=frame(170);
    p.update(1,nullptr,0,1,f.data(),stride);
    CHECK(p.use && !p.live_card && at(p.out,300,10)==panel_b && at(p.out,170,uy)==unit && at(p.out,160,uy)!=unit);
    // Exit to the game's own picture: the rows lack the windows for up to max_lag frames; the card's panels stay
    // over the live roster, then the game's picture.
    for(int i=0;i<ui::Presenter::max_lag;++i){
        p.update(0,nullptr,0,1,f.data(),stride);
        CHECK(p.use && !p.live_card && at(p.out,300,10)==panel_b);
    }
    p.update(0,nullptr,0,1,f.data(),stride);
    CHECK(!p.use && !p.game);
    p.update(0,nullptr,0,0,f.data(),stride);
    CHECK(!p.use && !p.game && p.last.empty());
    // The plain roster: the scene itself; to a card from it, the card's panels fade in over the live roster.
    p.update(2,nullptr,0,2,f.data(),stride);
    ui::Canvas scene;viewer_jobs::roster_scene(scene,f.data(),stride);
    CHECK(p.use && p.out==scene);
    p.update(1,&ca,10,2,f.data(),stride);   // the rows still keep the windows: the plain roster stays
    CHECK(p.use && p.out==scene && !p.live_card);
    ca=card(f,a,panel_a);
    p.update(1,&ca,10,1,f.data(),stride);
    CHECK(p.use && p.live_card && at(p.out,10,10)!=panel_a && at(p.out,10,10)!=at(scene,10,10));
    // No 16:9 rows: nothing to show.
    p.update(1,&ca,10,1,nullptr,0);
    CHECK(!p.use && p.last.empty());
    // The command window can retain focus offscreen. A different modal
    // must block the hold even if it happens to be the same size.
    std::vector<uint8_t> ram(4*1024*1024);
    auto put=[&](unsigned addr,unsigned value){
        for(unsigned i=0;i<4;++i)ram[addr-0x02000000+i]=static_cast<uint8_t>(value>>(8*i));
    };
    viewer_shop::Ram r{ram.data()};
    CHECK(viewer_selected_unit::command_or_idle(r));
    constexpr unsigned node=0x02030000;
    put(0x021299f0,node);put(node+0x14,0x00640064);
    CHECK(!viewer_selected_unit::command_or_idle(r));
    put(node+0x69c,0x00050003);put(node+0x6a0,0x00070006);
    CHECK(viewer_selected_unit::command_or_idle(r));
    put(0x021299f0,0xffffffffu);
    CHECK(!viewer_selected_unit::command_or_idle(r));
    // Equipment opening (plain roster) and Back (briefly no widget).
    const int widths[]={0,4,8,12,16,20,24,28,30,28,24,20,16,12,8,4};
    for(int y=0;y<16;++y)for(int x=0;x<32;++x)f[y*stride+x]=x<widths[y]?floor_b:floor_a;
    ca=card(f,a,panel_a);
    for(int start : {11,17}){
        p.reset();p.update(1,&ca,start,1,f.data(),stride);
        for(int i=0;i<16;++i){
            p.update(start==11?2:0,nullptr,0,1,f.data(),stride,true);
            CHECK(p.use && !p.live_card && p.bridge==i+1 && at(p.out,10,10)==panel_a);
        }
        p.update(1,&ca,start==11?17:11,1,f.data(),stride);
        CHECK(p.live_card && !p.bridge);
        p.update(0,nullptr,0,1,f.data(),stride,false);
        CHECK(!p.bridge);
        p.update(0,nullptr,0,0,f.data(),stride);
        CHECK(!p.use);
    }
    // Commands and Set Abilities occupy the same area. An old red label
    // and a new blue one must never both contribute to a presented pixel.
    for(int start : {3,11}){
        p.reset();
        const int other=start==3?11:3;
        auto old_page=card(f,a,0xff0000),new_page=card(f,a,0x0000ff);
        p.update(1,&old_page,start,1,f.data(),stride);
        for(int i=0;i<ui::Presenter::fade_frames;++i){
            p.update(1,&new_page,other,1,f.data(),stride);
            const bool outgoing=i<ui::Presenter::fade_frames/2;
            CHECK(p.use && p.live_card==!outgoing);
            auto pixel=at(p.out,10,10),floor=at(p.scene,10,10);
            CHECK(floor==viewer_jobs::outside_frame);
            CHECK((pixel&0xff00u)!=0);  // blue backing, never the black margin
            CHECK(outgoing ? (pixel&255u)<=81u : (pixel>>16)==0);
            CHECK(outgoing ? (pixel>>16)>0 : (pixel&255u)>81u);
        }
        // Moving the new panel must not expose a hole in the outgoing panel.
        // Simulate a native layer that already appeared on the next roster.
        auto shifted=frame(190);
        auto other_page=card(shifted,b,0x0000ff);
        p.reset();
        p.update(1,&old_page,start,1,f.data(),stride);
        p.update(1,&other_page,other,1,shifted.data(),stride);
        CHECK(at(p.out,300,10)==at(old_page,300,10));
        CHECK(at(p.out,190,uy)==at(old_page,190,uy));
        CHECK((at(p.out,10,10)&0xff00u)!=0);
        for(int i=1;i<=ui::Presenter::fade_frames;++i)
            p.update(1,&other_page,other,1,shifted.data(),stride);
        CHECK(p.out==other_page && p.live_card);
    }
    std::puts("dev_unit_info_view: PASS");
    return 0;
}
