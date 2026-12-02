#pragma once
/* The game's soft edge fade for panels the viewer draws (v0.4.0, owner: "the fading slightly we see on
 * the edges from the original, I like that. Apply it to other UI elements too").
 *
 * Measured on the game's own UNIT MENU card (battle Unit Info, lower screen, 966-86 frame 11800,
 * 1 px = 1 DS px): a dark outline, one light bevel line, then a 6-px ramp from the bevel colour to the
 * panel's fill on all four sides (green channel 8e | 69 61 5d 55 55 55 | 4d fill, the other channels
 * alike). The ramp's weights toward the fill, out of 256, are `weights` below.
 *
 * Presentation only; one helper for every viewer panel (the battle Unit Info panel, the Unit Info page,
 * the shop and fitting-room panels, the Judge card, the System-menu panels), each in its own palette.
 * Only pixels that still have the panel's plain fill colour change: text, icons, bars and lines keep
 * their colours exactly. */
#include <algorithm>
#include <cstdint>

namespace dev_ui_fade {

constexpr int steps=6;
constexpr int weights[steps]={146,177,200,225,225,225}; // toward the fill, /256, from the frame inward

// a and b (0x00RRGGBB) mixed: w256/256 of b.
inline uint32_t mix(uint32_t a,uint32_t b,int w256){
    w256=std::clamp(w256,0,256);
    uint32_t out=0;
    for(int s=0;s<24;s+=8){
        const int x=static_cast<int>((a>>s)&255u),y=static_cast<int>((b>>s)&255u);
        out|=static_cast<uint32_t>(x+((y-x)*w256)/256)<<s;
    }
    return out;
}
// The bevel colour of a panel that has none of its own: its fill lifted the way the game's card is
// (fill 044d69 -> bevel 108e92, about x1.5 plus a little).
inline uint32_t light_of(uint32_t fill){
    uint32_t out=0;
    for(int s=0;s<24;s+=8)out|=static_cast<uint32_t>(std::min(255,static_cast<int>((fill>>s)&255u)*3/2+8))<<s;
    return out;
}
// The fade inside a w x h panel. `inside(x,y,k)`: whether (x,y) lies inside the panel's shape shrunk by k
// px. `inset`: the frame's width (outline and bevel lines); the ramp begins right inside it. Pixels of
// colour `fill` within `steps` px of the frame take the ramp from `light` toward `fill`.
template<class Inside> void apply(uint32_t* px,int w,int h,uint32_t fill,uint32_t light,int inset,Inside inside){
    if(!px || w<=0 || h<=0)return;
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){
        uint32_t& v=px[static_cast<size_t>(y)*static_cast<size_t>(w)+static_cast<size_t>(x)];
        if(v!=fill || !inside(x,y,inset))continue;
        for(int d=0;d<steps;++d)if(!inside(x,y,inset+d+1)){v=mix(light,fill,weights[d]);break;}
    }
}
// A plain rectangle with rounded corners of radius r (0 = square), shrunk by k: the usual `inside`.
inline bool rounded_inside(int x,int y,int w,int h,int r,int k){
    const int x0=k,y0=k,x1=w-1-k,y1=h-1-k,rr=std::max(0,r-k);
    if(x<x0 || y<y0 || x>x1 || y>y1)return false;
    const int cx=x<x0+rr?x0+rr:x>x1-rr?x1-rr:x,cy=y<y0+rr?y0+rr:y>y1-rr?y1-rr:y;
    return (x-cx)*(x-cx)+(y-cy)*(y-cy)<=rr*rr;
}

// ---- panel shapes (owner: "some of the edges are sharper corners vs rounder"; "the side it came out from
// has no border or shading, so it looks like it's extending") -----------------------------------------
// Measured on the game's UNIT MENU card (frame 11800): its top corner is a 1-px notch (only the very
// corner pixel left out), its bottom corner a 5-px diagonal (pixels with dx+dy < 5 from the corner left
// out); the side that touches the screen edge has no outline, bevel or fade - the top and bottom frame
// lines and the fill run straight to the edge. The game's description box has 1-px notches at all four.
enum class Corner : unsigned char {square,notch,chamfer};
inline int corner_cut(Corner c){return c==Corner::notch?1:c==Corner::chamfer?5:0;}
struct Shape {
    int w=0,h=0;
    bool left=true,top=true,right=true,bottom=true;            // false: that side touches a screen edge
    Corner tl=Corner::square,tr=Corner::square,bl=Corner::square,br=Corner::square;
};
// Inside the shape shrunk by k px on its free sides (attached sides do not shrink: no frame there).
inline bool shape_inside(const Shape& s,int x,int y,int k){
    const int x0=s.left?k:0,y0=s.top?k:0,x1=s.right?s.w-1-k:s.w-1,y1=s.bottom?s.h-1-k:s.h-1;
    if(x<x0 || y<y0 || x>x1 || y>y1)return false;
    if(s.left && s.top && (x-x0)+(y-y0)<corner_cut(s.tl))return false;
    if(s.right && s.top && (x1-x)+(y-y0)<corner_cut(s.tr))return false;
    if(s.left && s.bottom && (x-x0)+(y1-y)<corner_cut(s.bl))return false;
    if(s.right && s.bottom && (x1-x)+(y1-y)<corner_cut(s.br))return false;
    return true;
}
// The card's frame on a w x h panel already filled: outside the shape `clear` (not drawn), then the dark
// outline, the light bevel line, and the soft edge from the bevel toward `fill` (free sides only).
inline void frame(uint32_t* px,const Shape& s,uint32_t fill,uint32_t outline,uint32_t bevel,uint32_t clear){
    if(!px || s.w<=0 || s.h<=0)return;
    for(int y=0;y<s.h;++y)for(int x=0;x<s.w;++x){
        uint32_t& v=px[static_cast<size_t>(y)*static_cast<size_t>(s.w)+static_cast<size_t>(x)];
        if(!shape_inside(s,x,y,0))v=clear;
        else if(!shape_inside(s,x,y,1))v=outline;
        else if(!shape_inside(s,x,y,2))v=bevel;
    }
    apply(px,s.w,s.h,fill,bevel,2,[&](int x,int y,int k){return shape_inside(s,x,y,k);});
}

} // namespace dev_ui_fade
