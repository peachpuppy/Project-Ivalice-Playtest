#pragma once
#include "dev_system_slots.hpp"
#include "dev_system_menu.hpp"
#include "dev_system_config.hpp"
#include "dev_config_opening.hpp"
#include "dev_picture_limits.hpp"

// The game's popups animate before they have any readable text. Only bridge
// those specific animations between recognized pages. Never reuse their input.
namespace viewer_system_transition {
// Lower-screen columns are DS columns of the corrected 16:9 picture (runtime/dev_wide_clip.hpp,
// tools/prepare_dev_soft3d_source.py); the 3D-drawn System box right of the centre arrives one
// column further right than in the old picture (selection pip 189 -> 190, frame corner 181 -> 182).
using Canvas=viewer_system_slots::Canvas;
using viewer_clan::DrawData;
using viewer_clan::Layout;
enum class Page {none,menu,config,slots,cover,overlay,quick_save,wide_sheet};
constexpr int corner_left=238; // Includes the outline of the expanding Main button rectangle.
constexpr int popup_left=200;  // Nothing of either popup is drawn left of this, in any language.
// Where the drawn part of a popup's canvas begins: at `left`, or further left for a wider box.
inline int popup_start(const Canvas& canvas,int left){
    const auto used=[&](int x){
        for(int y=0;y<90;++y)if(canvas[y*viewer_clan::width+x]!=viewer_system_menu::transparent)return true;
        return false;
    };
    while(left>popup_left && used(left-1))--left;
    return left;
}
struct State {
    Page last=Page::none;
    int age=0,main_age=100,quick_row=-1,slot_return_age=150;
    int main_held=0; // pictures shown with main_scene while the reopened Main Menu had no title yet (1: its box was still growing)
    bool quick_closing=false,quick_back=false,main_closing=false;
    Canvas previous,main_scene;
    bool main_back=false;  // the Main Menu closes because the player went back: no System card follows
    bool main_shown=false; // this picture shows the Main Menu's held picture (hold_main)
    viewer_config_opening::Motion config_motion;
    bool config_shown = false; // this overlay is the Config page: it may cover the whole picture, not only a corner
    Canvas main_wide,main_fine; // the menu in the pixels of the 16:9 picture, and of the enlarged one
    viewer_clan::Rect main_box{},system_box{}; // The last boxes of another size (French, Spanish); 0 wide in English.
};
inline uint32_t at(const uint32_t* p,int x,int y){return picture_limits::ds_pixel(p,x,y);}
constexpr uint32_t red=viewer_system_slots::modal_ground;
inline bool main_focus(const uint32_t* p){
    return at(p,218,7)==red && at(p,250,64)==red && at(p,224,56)==0xffffa6 &&
           at(p,216,32)==0 && at(p,226,9)==0x551c1c;
}
inline int quick_focus(const uint32_t* p){
    for(int n=0;n<3;++n)if(at(p,190,16+n*16)==0xffffa6)return n;
    return -1;
}
// Identify an opening or closing box by its own midpoint and convex plain fill;
// the Main box and the three-command System box have different centres. The System
// box stands in the 256-wide centre. The Main box opens and closes at the edge of the
// 16:9 picture (dev_ui_windows.hpp): there `p` is the wide picture and `from` the
// column where its DS column 0 would be.
// The result is that fill; no width: no such box.
inline viewer_clan::Rect popup_fill(const uint32_t* p,int cx,int cy,int stride=256,int from=0,int most_w=82,int most_h=69){
    const auto fill=[&](int x,int y){return (p[y*stride+from+x]&0xffffffu)==red;};
    if(from+cx>=stride || !fill(cx,cy))return {};
    int x0=cx,x1=cx,y0=cy,y1=cy;
    while(x0>0 && fill(x0-1,cy))--x0;
    while(from+x1<stride-1 && fill(x1+1,cy))++x1;
    while(y0>0 && fill(cx,y0-1))--y0;
    while(y1<191 && fill(cx,y1+1))++y1;
    if(std::abs(x0+x1-2*cx)>3 || std::abs(y0+y1-2*cy)>3 || x1-x0>most_w || y1-y0>most_h)return {};
    return {x0,y0,x1-x0+1,y1-y0+1};
}
inline bool popup(const uint32_t* p,int cx,int cy,int stride=256,int from=0){return popup_fill(p,cx,cy,stride,from).w>0;}
// The same for a box of another size.
inline viewer_clan::Rect popup_fill(const uint32_t* p,const viewer_clan::Rect& box,int stride=256,int from=0){
    if(!box.w)return {};
    const int cx=box.x+box.w/2,cy=box.y+box.h/2;
    for(int dx=-2;dx<=0;++dx)for(int dy=-1;dy<=0;++dy)
        if(const auto fill=popup_fill(p,cx+dx,cy+dy,stride,from,box.w+2,box.h+4);fill.w)return fill;
    return {};
}
inline bool popup(const uint32_t* p,const viewer_clan::Rect& box,int stride=256,int from=0){return popup_fill(p,box,stride,from).w>0;}
// Our System card beside the game's box while that opens or closes: as large a part of the card as `fill` is of the
// box. It grows from the middle of the box and shrinks into it, so it always covers it; coming from the Main Menu or
// going back there, it changes from and into that menu's place (`main_box`) instead.
inline viewer_clan::Rect card_step(const viewer_clan::Rect& fill,viewer_clan::Rect box,int stride,const viewer_clan::Rect* main_box=nullptr){
    using viewer_clan::Rect;
    if(!box.w)box={180,4,viewer_system_menu::system_width,56};
    const int side=(stride-256)/2,left=viewer_system_menu::card_left(box);
    const Rect card{left,2,371-left,87};
    const auto across=[&](int x,int round){return (x*viewer_clan::width+round)/stride;};
    const auto down=[](int y,int round){return (y*viewer_clan::height+round)/192;};
    Rect start{across(box.x+box.w/2+side,0)-1,down(box.y+box.h/2,0)-1,2,2};
    if(main_box){                                          // it stands at the edge of the 16:9 picture
        const int x=across(main_box->x+2*side,0),y=down(main_box->y,0);
        start={x,y,across(main_box->x+main_box->w+2*side,stride-1)-x,down(main_box->y+main_box->h,191)-y};
    }
    // The fill has a border of about 3 pixels on each side.
    const int part=std::min(1000,std::max((fill.w+6)*1000/box.w,(fill.h+6)*1000/box.h));
    const auto mix=[&](int a,int b,int round){return (a*(1000-part)+b*part+round)/1000;};
    const int x0=mix(start.x,card.x,0),y0=mix(start.y,card.y,0);
    return {x0,y0,mix(start.x+start.w,card.x+card.w,999)-x0,mix(start.y+start.h,card.y+card.h,999)-y0};
}
// The open Main Menu of another size with the cursor on System; it stands `shift` further right in the centre crop.
inline bool main_focus(const uint32_t* p,const viewer_system_menu::Commands& c,int shift){
    const int x=c.box.x+shift+1; // its dark outline
    if(!c.other_main() || c.row!=2 || x<0 || x+44>256)return false;
    if(at(p,x,32)!=0 || at(p,x+1,32)!=0xef6545 || at(p,x+2,7)!=red || at(p,x+8,56)!=0xffffa6)return false;
    for(int j=6;j<13;++j)for(int i=x+6;i<x+40;++i)if(at(p,i,j)==0x551c1c)return true; // its title is there
    return false;
}
inline uint32_t shade(uint32_t color,int level){
    uint32_t result=0;
    for(int shift=0;shift<24;shift+=8){
        const unsigned six=(((color>>(shift+2))&63)*level+8)/16;
        result|=(six<<2|six>>4)<<shift;
    }
    return result;
}
// Reverse only the paint/mask keys used by the proven slot composer. Other
// pixels use the nearest full-bright colour. Reapplying the game's exact fade
// reproduces their live shade, including player names, numbers and the clock.
// Dark levels can collapse colours together; prefer the panel backing there.
struct Restore {
    struct Pair{uint32_t dim=0,full=0;bool set=false;};
    std::array<Pair,128> entries{};
    std::array<uint32_t,64> channel{};
    static size_t hash(uint32_t v){return (v^(v>>8)*53u^(v>>16)*97u)&127u;}
    explicit Restore(int k){
        for(unsigned v=0;v<64;++v){
            const unsigned full=std::min(63u,(v*16+k/2)/k);
            channel[v]=full<<2|full>>4;
        }
        constexpr uint32_t keys[]={0x964534,0xbe653c,0x864534,0xe78e5d,0xd77555,0xc78655,
            0x8e342c,0xb66555,0x4d3c34,0x6d5d45,0x866d55,0x141414,0x963c2c,
            0xffffe7,0xe7e7ae,0xffefbe,0xff9e0c,0xffffa6,0xffcf55,0x652c0c,
            0x1c242c,0x4d1c24,0x3c1c1c,0xdfd7cf,0xffcf6d,0xff4d0c,
            0xffc765,0x7d3c1c,0xff6500,0xbe5d24}; // the sign of a finished game and the dot beside it
        for(uint32_t v:keys){
            uint32_t d=shade(v,k);size_t i=hash(d);
            while(entries[i].set && entries[i].dim!=d)i=(i+1)&127;
            if(!entries[i].set)entries[i]={d,v,true};
        }
    }
    uint32_t operator()(uint32_t pixel)const{
        const uint32_t rgb=pixel&0xffffffu;
        size_t i=hash(rgb);
        while(entries[i].set){
            if(entries[i].dim==rgb)return entries[i].full;
            i=(i+1)&127;
        }
        return channel[(rgb>>18)&63]<<16|channel[(rgb>>10)&63]<<8|channel[(rgb>>2)&63];
    }
};
// The Save or Load page while it fades in or out: this very picture, brightened, composed like a finished one and
// darkened again. It needs no picture seen before.
inline void fading_slots(const viewer_slot_pages::Page& page,const uint32_t* upper,const uint32_t* lower,
                         const uint32_t* wide,int stride,const uint32_t* parchment,
                         const DrawData& draw,Canvas& out,Layout& hits){
    const int level=page.light;
    viewer_system_slots::State tmp;
    tmp.page=viewer_system_slots::page_of(page.kind);
    tmp.visible=true;
    tmp.selected=page.chosen;
    for(int n=0;n<2;++n)tmp.empty[n]=!page.has_game[static_cast<size_t>(n)];
    const Restore restore(level);
    tmp.cards.resize(256*192);std::transform(lower,lower+256*192,tmp.cards.begin(),restore);
    tmp.light=level;
    // Edge controls are composited separately at 8-bit precision. Decode just
    // the native B pill, using its live 8-bit fade instead of the DS 6-bit map.
    Canvas bright_wide(stride*192);
    auto wide_rim=[&](uint32_t color){
        uint32_t rim=0;
        for(int shift=0;shift<24;shift+=8)
            rim|=((((color>>shift)&255u)*level+15)/16)<<shift;
        return rim;
    };
    const uint32_t dim_rim=wide_rim(0x652c0c);
    for(int y=168;y<192;++y)for(int x=stride-40;x<stride;++x){
        const uint32_t dim=wide[y*stride+x]&0xffffffu;
        uint32_t px=0;
        for(int shift=0;shift<24;shift+=8)
            px|=std::min(255u,((dim>>shift)&255u)*16/level)<<shift;
        bright_wide[y*stride+x]=dim==dim_rim?0x652c0c:px;
    }
    viewer_system_slots::compose(tmp,upper,tmp.cards.data(),out,parchment,draw,hits,bright_wide.data(),stride);
    for(auto& v:out)v=shade(v,level);
    hits.pieces.clear();
}
inline int quick_fade(const uint32_t* lower){
    if(at(lower,200,59)!=0 || at(lower,238,15)==0)return 0;
    for(int k=1;k<16;++k){
        const auto ground=shade(red,k);
        if(at(lower,182,10)!=shade(0xef6545,k) || at(lower,238,15)!=ground ||
           at(lower,238,33)!=ground || at(lower,238,50)!=ground)continue;
        // Three labelled rows must exist, including the current native pip.
        if(at(lower,198,15)==ground || at(lower,197,31)==ground || at(lower,197,49)==ground)continue;
        for(int row=0;row<3;++row)
            if(at(lower,190,16+16*row)==shade(0xffffa6,k))return k;
    }
    return 0;
}
inline void fading_quick(const uint32_t* lower,int level,Canvas& c,const DrawData& data,Layout& hits,
                         viewer_clan::Rect box={180,4,viewer_system_menu::system_width,56}){
    const Restore restore(level);
    Canvas bright(256*64);
    const int end=box.w==viewer_system_menu::system_width?239:box.x+box.w-3;
    for(int y=7;y<57;++y)for(int x=box.x+5;x<end;++x)bright[y*256+x]=restore(lower[y*256+x]);
    viewer_system_menu::compose(bright.data(),data,c,hits,box);
    for(auto& v:c)if(v!=viewer_system_menu::transparent)v=shade(v,level);
    hits.pieces.clear();
}
inline void capture_main_corner(const uint32_t* wide,int stride,Canvas& scene){
    // Keep the normal map renderer alive under this corner. Presenting the raw
    // wide map full screen would reintroduce its relocated edge icons.
    constexpr int w=viewer_clan::width,h=viewer_clan::height;
    scene.assign(w*h,viewer_system_menu::transparent);
    for(int y=0;y<90;++y){
        const auto* row=wide+((2*y+1)*192/(2*h))*stride;
        for(int x=corner_left;x<w;++x)scene[y*w+x]=row[(2*x+1)*stride/(2*w)];
    }
}
// The held Main Menu goes back into the 16:9 picture itself, pixel for pixel. Our canvas is 384 wide and the picture 342:
// drawn from the canvas its letters changed for as long as it was held. Only the menu's own box is held, so whatever
// moves beside it on the map keeps moving. `scale`: 1, or the enlarged picture's.
inline viewer_clan::Rect main_place(const State& s){
    return s.main_box.w?s.main_box:viewer_clan::Rect{172,4,viewer_system_menu::main_width,65};
}
inline void hold_main(const State& s,Canvas& menu,uint32_t* picture,int width,int scale=1){
    if(!picture || width<=256*scale)return;
    const auto box=main_place(s);                          // it stands at the edge of the 16:9 picture
    const int left=box.x*scale+width-256*scale,wide=box.w*scale,top=box.y*scale,rows=box.h*scale;
    if(left<0 || wide<=0 || left+wide>width || top<0 || rows<=0 || top+rows>192*scale)return;
    const auto row=[&](int y){return picture+static_cast<size_t>(top+y)*width+left;};
    if(s.main_age==0 && !s.main_shown){
        menu.resize(static_cast<size_t>(wide)*rows);
        for(int y=0;y<rows;++y)std::copy_n(row(y),wide,menu.begin()+static_cast<ptrdiff_t>(y)*wide);
    }else if(s.main_shown && menu.size()==static_cast<size_t>(wide)*rows)
        for(int y=0;y<rows;++y)std::copy_n(menu.begin()+static_cast<ptrdiff_t>(y)*wide,wide,row(y));
}
inline Page step(State& s,Page settled,const uint32_t* upper,const uint32_t* lower,const uint32_t* wide,
                 int stride,Canvas& canvas,Layout& hits,const DrawData& draw,const uint32_t* parchment,
                 viewer_system_menu::Commands commands={},const viewer_system_slots::State& slots={},
                 viewer_shop::Ram ram={}){
    s.main_shown=false;
    s.config_shown = false;
    if(!lower || !upper){s={};return settled;}
    if(!wide || stride<=256 || stride>448){
        // A real Save/Load transition temporarily has no wide surface during
        // the black hold. Keep its return direction, but expose no old picture
        // or controls during the gap. Any other scene clears this knowledge.
        if(s.slot_return_age<140 && at(lower,2,31)==0 && at(lower,2,169)==0 &&
           at(lower,128,96)==0 && at(lower,250,190)==0){
            ++s.slot_return_age;s.last=Page::none;s.previous.clear();hits.pieces.clear();
            return Page::none;
        }
        auto scene=std::move(s.main_scene),corner=std::move(s.main_wide),fine=std::move(s.main_fine);const auto box=s.main_box;
        s={};s.main_scene=std::move(scene);s.main_wide=std::move(corner);s.main_fine=std::move(fine); // for B from System
        s.main_box=box;return settled;
    }
    if(commands.main)s.main_back=commands.back && !commands.opening; // a new window can still have an old answer
    const auto show_main=[&]{canvas=s.main_scene;s.main_shown=true;return Page::overlay;};
    if(commands.main)s.main_box=commands.other_main()?commands.box:viewer_clan::Rect{};
    if(commands.system)s.system_box=commands.other_system()?commands.box:viewer_clan::Rect{};
    if(s.slot_return_age<150)++s.slot_return_age;
    if(settled!=Page::none){
        s.slot_return_age=settled==Page::slots?0:150;
        // An answer was chosen: the game takes its pointer away some pictures before the question goes.
        if(settled==Page::slots && slots.answer_was_chosen && s.last==Page::slots && !s.previous.empty()){
            hits.pieces.clear();canvas=s.previous;return Page::cover;
        }
        s.previous=canvas;s.last=settled;s.age=0;s.main_age=100;
        s.quick_closing=false;s.quick_back=false;
        if(settled==Page::menu)s.quick_row=s.system_box.w?commands.row:quick_focus(lower);
        return settled;
    }
    hits.pieces.clear();
    if(s.main_age<100)++s.main_age;
    if(main_focus(lower) || main_focus(lower,commands,(stride-256)/2)){
        if(s.main_age!=1 || s.main_scene.empty())capture_main_corner(wide,stride,s.main_scene);
        s.main_age=0;s.main_closing=false;s.main_held=0;s.last=Page::none;s.age=0;return Page::none;
    }
    if(s.age<200)++s.age;
    // The Config page grows and shrinks with the game's boxes. Once it has been complete, only a box that is
    // really closing brings it back: a complete page without its own colours is a fade, which stays the game's.
    const auto& config = s.config_motion.on_screen;
    if (config.is_moving() || (config.is_whole() && s.last != Page::config)) {
        if (viewer_config_opening::draw_page(ram, config, {wide, stride}, parchment, draw, canvas)) {
            s.config_shown = true;
            return config.is_whole() ? Page::cover : Page::overlay;
        }
    }
    const viewer_slot_pages::Page& slot_page=slots.memory.now;
    if(slot_page.kind!=viewer_slot_pages::Kind::none && slot_page.light>0 && !slot_page.is_fully_lit()){
        s.slot_return_age=0;
        fading_slots(slot_page,upper,lower,wide,stride,parchment,draw,canvas,hits);
        return Page::cover;
    }
    if(s.slot_return_age<=140 || (s.last==Page::menu && s.age<=32)){
        const int level=quick_fade(lower);
        if(level){fading_quick(lower,level,canvas,draw,hits);return Page::overlay;}
        for(int k=1;k<16 && commands.other_system();++k)
            if(viewer_system_menu::drawn(lower,commands,[k](uint32_t v){return shade(v,k);})){
                fading_quick(lower,k,canvas,draw,hits,commands.box);return Page::overlay;
            }
    }
    auto quick_fill=popup_fill(lower,s.system_box);
    for(int x:{215,216})if(!s.system_box.w && !quick_fill.w)quick_fill=popup_fill(lower,x,32);
    const bool quick_box=quick_fill.w>0;
    if(commands.system)s.quick_back=commands.back;         // the window is gone one picture before its box
    const bool was_main=s.main_age<=18,was_system=s.last==Page::menu && s.age<=18;
    const bool main_box=s.main_box.w?popup(wide,s.main_box,stride,stride-256):popup(wide,210,35,stride,stride-256) || popup(wide,212,36,stride,stride-256);
    if(was_main && main_box)s.main_closing=true;
    // Between the two boxes the game shows some pictures of bare map. While it is already opening the System window
    // the Main Menu's picture stays until that box shows; without that window (B, another page) only the short hold.
    const bool main_gap=was_main && s.main_closing && !quick_box &&
        (s.main_age<=6 || (commands.system && commands.opening));
    // After B in the Main Menu the game's own box shrinks, as it does with the cursor on another row.
    if((was_main || was_system) && !s.main_back && !s.main_scene.empty() && (main_box || main_gap)){
        s.main_held=1;return show_main();
    }
    // Reopened after System, the game's Main Menu is complete for one picture before its title is there.
    if(s.main_held>0 && s.main_held<3 && commands.main && commands.open && !s.main_scene.empty()){
        ++s.main_held;return show_main();
    }
    s.main_held=0;
    if(was_system && quick_box)s.quick_closing=true;
    // After B some pictures of bare map come before the Main Menu grows: its picture is back at once.
    const bool to_main=was_system && s.quick_back && !s.main_scene.empty();
    if(to_main && s.quick_closing && !quick_box && (s.age<=6 || (commands.main && commands.opening))){
        s.main_held=1;return show_main();
    }
    if((was_main || was_system || s.slot_return_age<=140 || (s.last==Page::config && s.age<=18)) && quick_box){
        const bool from_main=!was_system && was_main && !s.main_scene.empty();
        // Before the box grows it is a single dot for some pictures. Our card would stand there as a small oval.
        const bool is_dot = quick_fill.w == 1 && quick_fill.h == 1;
        if (is_dot && !from_main && !to_main) {
            return Page::none;
        }
        const viewer_clan::Rect menu=main_place(s);
        viewer_system_menu::moving_card(canvas,card_step(quick_fill,s.system_box,stride,from_main || to_main?&menu:nullptr));
        return Page::overlay;
    }
    if(s.age>100){s.last=Page::none;s.previous.clear();}
    return Page::none;
}
} // namespace viewer_system_transition

