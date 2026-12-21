#pragma once
#include "dev_system_slots.hpp"
#include "dev_system_menu.hpp"
#include "dev_system_config.hpp"

// The game's popups animate before they have any readable text. Only bridge
// those specific animations between recognized pages. Never reuse their input.
namespace viewer_system_transition {
using Canvas=viewer_system_slots::Canvas;
using viewer_clan::DrawData;
using viewer_clan::Layout;
enum class Page {none,menu,config,slots,cover,overlay,quick_save,wide_sheet};
constexpr int corner_left=238; // Includes the outline of the expanding Main button rectangle.
struct State {
    Page last=Page::none;
    int age=0,main_age=100,quick_row=-1,slot_return_age=150;
    bool config_closing=false,quick_closing=false,main_closing=false;
    Canvas previous,main_scene;
};
inline uint32_t at(const uint32_t* p,int x,int y){return p[y*256+x]&0xffffffu;}
constexpr uint32_t red=viewer_system_slots::modal_ground;
inline bool main_focus(const uint32_t* p){
    return at(p,217,7)==red && at(p,249,64)==red && at(p,223,56)==0xffffa6 &&
           at(p,215,32)==0 && at(p,225,9)==0x551c1c;
}
inline int quick_focus(const uint32_t* p){
    for(int n=0;n<3;++n)if(at(p,189,16+n*16)==0xffffa6)return n;
    return -1;
}
// During animation the game temporarily draws even right-edge boxes in the
// 256-wide centre. Identify the box by its own midpoint and convex plain fill;
// the Main box and the three-command System box have different centres.
inline bool popup(const uint32_t* p,int cx,int cy){
    if(at(p,cx,cy)!=red)return false;
    int x0=cx,x1=cx,y0=cy,y1=cy;
    while(x0>0 && at(p,x0-1,cy)==red)--x0;
    while(x1<255 && at(p,x1+1,cy)==red)++x1;
    while(y0>0 && at(p,cx,y0-1)==red)--y0;
    while(y1<191 && at(p,cx,y1+1)==red)++y1;
    return std::abs(x0+x1-2*cx)<=3 && std::abs(y0+y1-2*cy)<=3 &&
           x1-x0<=82 && y1-y0<=69;
}
inline bool config_animation(const uint32_t* p){
    // The two windows animate independently about these centres.
    return (at(p,126,64)==red || at(p,127,64)==red) &&
           (at(p,126,147)==red || at(p,127,148)==red || at(p,127,141)==red || at(p,127,159)==red);
}
inline uint32_t shade(uint32_t color,int level){
    uint32_t result=0;
    for(int shift=0;shift<24;shift+=8){
        const unsigned six=(((color>>(shift+2))&63)*level+8)/16;
        result|=(six<<2|six>>4)<<shift;
    }
    return result;
}
inline int slot_fade(const uint32_t* p,bool load){
    const uint32_t first=load?0x204d55:0x966d5d,last=load?0x79ba9e:0x382c28;
    const uint32_t top=at(p,2,31),bottom=at(p,2,169);
    // Contrast and both independent rules distinguish a real slot picker
    // from the preceding black hold, map fade, title or other dark screen.
    if((top|bottom)==0)return 0;
    for(int k=1;k<16;++k)
        if(top==shade(first,k) && bottom==shade(last,k) &&
           at(p,5,10)==shade(0x964534,k) && at(p,9,23)==shade(0x141414,k) &&
           (at(p,16,60)==shade(0x141414,k) || at(p,16,130)==shade(0x141414,k)) &&
           (at(p,57,40)==shade(0x864534,k) || at(p,57,40)==shade(0x6d5d45,k)) &&
           (at(p,57,110)==shade(0x864534,k) || at(p,57,110)==shade(0x6d5d45,k)))return k;
    return 0;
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
            0x1c242c,0x4d1c24,0x3c1c1c,0xdfd7cf,0xffcf6d,0xff4d0c};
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
inline void fading_slots(bool load,int level,const uint32_t* upper,const uint32_t* lower,
                         const uint32_t* wide,int stride,const uint32_t* parchment,
                         const DrawData& draw,Canvas& out,Layout& hits){
    using namespace viewer_system_slots;
    viewer_system_slots::State tmp;
    tmp.page=load?viewer_system_slots::Page::load:viewer_system_slots::Page::save;
    tmp.visible=true;tmp.selected=-1;
    for(int n=0;n<2;++n){
        const int y=70*n;
        tmp.empty[n]=at(lower,21,y+39)==shade(0x6d5d45,level) &&
                     at(lower,60,y+58)==shade(0x4d3c34,level);
        if(at(lower,11,y+40)==shade(0xffefbe,level) &&
           at(lower,9,y+37)==shade(0xff6500,level))tmp.selected=n;
    }
    const Restore restore(level);
    tmp.cards.resize(256*192);std::transform(lower,lower+256*192,tmp.cards.begin(),restore);
    // Edge controls are composited separately at 8-bit precision. Decode just
    // the native B pill, using its live 8-bit fade instead of the DS 6-bit map.
    Canvas bright_wide(stride*192);
    auto wide_rim=[&](uint32_t color){
        uint32_t out=0;
        for(int shift=0;shift<24;shift+=8)
            out|=((((color>>shift)&255u)*level+15)/16)<<shift;
        return out;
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
    if(at(lower,200,59)!=0 || at(lower,237,15)==0)return 0;
    for(int k=1;k<16;++k){
        const auto ground=shade(red,k);
        if(at(lower,181,10)!=shade(0xef6545,k) || at(lower,237,15)!=ground ||
           at(lower,237,33)!=ground || at(lower,237,50)!=ground)continue;
        // Three labelled rows must exist, including the current native pip.
        if(at(lower,197,15)==ground || at(lower,196,31)==ground || at(lower,196,49)==ground)continue;
        for(int row=0;row<3;++row)
            if(at(lower,189,16+16*row)==shade(0xffffa6,k))return k;
    }
    return 0;
}
inline void fading_quick(const uint32_t* lower,int level,Canvas& c,const DrawData& data,Layout& hits){
    const Restore restore(level);
    Canvas bright(256*64);
    for(int y=7;y<57;++y)for(int x=184;x<238;++x)bright[y*256+x]=restore(lower[y*256+x]);
    viewer_system_menu::compose(bright.data(),data,c,hits);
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
inline Page step(State& s,Page settled,const uint32_t* upper,const uint32_t* lower,const uint32_t* wide,
                 int stride,Canvas& canvas,Layout& hits,const DrawData& draw,const uint32_t* parchment){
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
        s={};return settled;
    }
    if(s.slot_return_age<150)++s.slot_return_age;
    if(settled!=Page::none){
        s.slot_return_age=settled==Page::slots?0:150;
        // The modal reaches its final rectangle one or two guest frames before
        // its two labels appear. Give the slot owner the existing cards until
        // the game actually has a cursor and therefore an actionable answer.
        if(settled==Page::slots && s.last==Page::slots && !s.previous.empty() && s.age<10 &&
           at(lower,128,100)==red && (at(lower,128,69)==red || at(lower,128,70)==red)){
            bool choice=false;
            for(int y:{90,106})for(int x=62;x<106;++x)
                if(at(lower,x,y)==0xffcf55)choice=true;
            if(!choice){++s.age;hits.pieces.clear();canvas=s.previous;return Page::cover;}
        }
        s.previous=canvas;s.last=settled;s.age=0;s.main_age=100;
        s.config_closing=false;s.quick_closing=false;
        if(settled==Page::menu)s.quick_row=quick_focus(lower);
        return settled;
    }
    hits.pieces.clear();
    if(s.main_age<100)++s.main_age;
    if(main_focus(lower)){
        if(s.main_age!=1 || s.main_scene.empty())capture_main_corner(wide,stride,s.main_scene);
        s.main_age=0;s.main_closing=false;s.last=Page::none;s.age=0;return Page::none;
    }
    if(s.age<200)++s.age;
    // Once the two actual complete slots have appeared beneath the fading
    // screen, use a native-colour reconstruction of this very frame. No
    // previously visited Save, Load, or selected file is needed.
    for(bool load:{false,true}){
        const int level=slot_fade(lower,load);
        if(level){
            s.slot_return_age=0;
            fading_slots(load,level,upper,lower,wide,stride,parchment,draw,canvas,hits);
            return Page::cover;
        }
    }
    // While the Save/Load page is still on the lower screen, a box that is opening, closing or
    // sliding (e.g. "Saving data..." sliding across the centre crop) is not a settled slot state.
    // Keep the last slot picture for those few frames instead of showing the native page
    // (owner's Legion flash, Dec 8: 3 frames on opening, 2 on closing). Any box shape counts,
    // including one already off the lower screen, and the hold ends after 10 frames.
    if(s.last==Page::slots && s.age<=10 && !s.previous.empty() &&
       viewer_system_slots::page_type(lower)!=viewer_system_slots::Page::none){
        canvas=s.previous;return Page::cover;
    }
    if(s.slot_return_age<=140 || (s.last==Page::menu && s.age<=32)){
        const int level=quick_fade(lower);
        if(level){fading_quick(lower,level,canvas,draw,hits);return Page::overlay;}
    }
    const bool quick_box=popup(lower,214,32) || popup(lower,215,32);
    if(s.last==Page::config && config_animation(lower))s.config_closing=true;
    if(s.last==Page::config && s.age<=18 && !s.previous.empty() && s.config_closing){
        canvas=s.previous;return Page::cover;
    }
    if(s.last==Page::menu && s.quick_row==2 && s.age<=18 && config_animation(lower)){
        viewer_system_config::config_card(parchment,draw,canvas);return Page::cover;
    }
    const bool was_main=s.main_age<=18,was_system=s.last==Page::menu && s.age<=18;
    const bool main_box=popup(lower,209,35) || popup(lower,211,36);
    if(was_main && main_box)s.main_closing=true;
    const bool main_gap=was_main && s.main_closing && s.main_age<=6 && !quick_box;
    if((was_main || was_system) && !s.main_scene.empty() && (main_box || main_gap)){
        canvas=s.main_scene;return Page::overlay;
    }
    if(was_system && quick_box)s.quick_closing=true;
    // One blank map frame separates the shrinking System popup from the next page.
    // Once its native closing box was seen, keep the popup through that frame.
    const bool quick_gap=was_system && s.quick_closing && s.age<=6;
    if((was_main || was_system || s.slot_return_age<=140 || (s.last==Page::config && s.age<=18)) && (quick_box || quick_gap)){
        if(was_system && !s.previous.empty())canvas=s.previous;
        else viewer_system_menu::quick_card(draw,canvas);
        return Page::overlay;
    }
    if(s.age>100){s.last=Page::none;s.previous.clear();}
    return Page::none;
}
} // namespace viewer_system_transition

