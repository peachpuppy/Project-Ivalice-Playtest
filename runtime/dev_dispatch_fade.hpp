#pragma once
#include "dev_dispatch_cards.hpp"

namespace viewer_dispatch {
// On entry the field appears before the formation controller. On exit
// the controller outlives the scene. These are the common widgets from
// Mushroom Chef and Loar Airships Grounded, in drawing order.
// Scene 0x90000 is the field fading in from black, with the first widget alone. The
// scene's own number follows 20 pictures later (back from Equip Units, 11314 to 11333).
enum class Boundary {none,enter,leave};
constexpr uint32_t button_line=0x020deb14; // the kind of every line of buttons
inline Boundary boundary(const viewer_shop::Ram& r,bool leaving){
    const auto scene=r.u32(0x0212ee24);
    const bool rising=scene==0x90000 && !leaving;
    if((scene!=0x90002 && !(leaving && scene==2) && !rising) || r.u32(0x021299f0))return Boundary::none;
    constexpr uint32_t order[]={0x020def9c,0x020e40bc,0x020e40bc,0x02135158,0x0213cc28,0x0213921c};
    unsigned found=0;
    for(const auto& [node,kind]:viewer_parts::open_parts(r)){
        // After an earlier visit its buttons are still in the list, hidden. They say nothing about this page.
        const bool left_behind=kind==button_line && !viewer_parts::part(r,node).up;
        if(left_behind)continue;
        if(found>=6 || kind!=order[found])return Boundary::none;
        if(++found==4 && leaving)return Boundary::leave;
    }
    if(rising && found!=1)return Boundary::none;
    return !leaving && (found==1 || found==2 || found==3 || found==6)?Boundary::enter:Boundary::none;
}

// The first widget also appears in other scenes. Require the repeating
// floor on both sides, its green gradient and a lit red leader tile.
// Compare within this picture so the test works while fading up from black.
// The bare field repeats at all 20 places, with the page's own buttons over it at 15
// (16 and 11 in the 16:9 picture before the centre-column fix, dev_wide_clip.hpp).
// A field with buttons is a page of its own, not an entry: this picture has no place
// for its roster and would repeat the buttons at both sides.
inline bool field_entering(const uint32_t* l){
    if(!l)return false;
    int green=0,repeated=0;
    for(int y:{80,112,144,164})for(int x:{0,4,12,20,28}){
        const auto p=px(l,x,y);
        if(p==px(l,x+32,y) && p==px(l,x+224,y))++repeated;
        if((p>>8&255)>(p&255) && (p>>8&255)>=(p>>16))++green;
    }
    if(green<10 || repeated<18)return false;
    int red=0;
    for(int y=99;y<146;y+=2)for(int x=92;x<164;x+=2){
        const auto p=px(l,x,y);
        if((p>>16)>(p>>8&255) && (p>>16)>(p&255) && ++red>=12)return true;
    }
    return false;
}

inline void entering_picture(Canvas& out,const uint32_t* l){
    out.resize(viewer_clan::width*viewer_clan::height);
    // Fill from the game's own 32-pixel diamond pattern. Preserve all
    // central pixels, including any larger formation and the moving header.
    for(int y=0;y<192;++y){
        for(int x=0;x<384;++x){
            const int sx=x>=64 && x<320?x-64:x%32;
            out[y*384+x]=px(l,sx,y);
        }
    }
    // Continue the diamond pattern with the last row's two shades.
    // Copying the earlier row's brighter colours creates a horizontal seam.
    const auto dark=px(l,16,190),light=px(l,0,190);
    for(int y=192;y<216;++y){
        const int sy=y-32;
        const auto midpoint=((px(l,0,sy)>>8&255)+(px(l,16,sy)>>8&255))/2;
        for(int x=0;x<384;++x)
            out[y*384+x]=(px(l,x%32,sy)>>8&255)>midpoint?light:dark;
    }
    // The header slides in from above. Only expand rows that have
    // actually arrived, using a blank gap between the title and rank.
    int rows=0;
    for(;rows<32;++rows){
        int warm=0;
        for(int x=0;x<256;x+=4){
            const auto p=px(l,x,rows);
            if((p>>16)>(p>>8&255))++warm;
        }
        if(warm<6)break;
    }
    const int split=split_header(l,rows);
    for(int y=0;y<rows;++y){
        if(split<0){
            for(int x=0;x<64;++x)out[y*384+x]=out[y*384+x+320]=px(l,x%32,32+y);
            continue;
        }
        for(int x=0;x<384;++x)out[y*384+x]=px(l,x<split?x:x<split+128?split:x-128,y);
    }
}

// Use the exposed left floor margin as a light meter: the sliding
// prompt and return tab never cover these columns. Shade from the
// pristine card every time, so skipped frames do not delay the fade.
inline int field_light(const uint32_t* l){
    int light=0;
    if(l)for(int y=80;y<160;y+=4)for(int x:{1,4,7})light+=int(px(l,x,y)>>8&255);
    return light;
}
struct ExitFade {
    Canvas original;
    int full=0,frames=0,previous=16;
    void clear(){full=frames=0;previous=16;}
    bool draw(Canvas& out,const uint32_t* l){
        if(!l || !full || frames>=24 || out.size()!=384*216)return false;
        const int level=(field_light(l)*16+full/2)/full;
        if(level<=0 || level>previous)return false;
        if(!frames)original=out;
        ++frames;
        if(level==previous)return true;
        previous=level;
        for(size_t i=0;i<original.size();++i){
            uint32_t color=0;
            for(int shift:{0,8,16}){
                const auto value=((((original[i]>>shift)&255)>>2)*level+8)>>4;
                color|=((value<<2)|(value>>4))<<shift;
            }
            out[i]=color;
        }
        return true;
    }
};
} // namespace viewer_dispatch
