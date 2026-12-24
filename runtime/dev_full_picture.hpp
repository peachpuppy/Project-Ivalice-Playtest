// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Scenes made of one full-screen 8-bit picture (a 3D quad exactly over the DS screen) with other pieces on
// top, and the tools to build a second polygon list for the window's 16:9 picture of them.
//
// A scene is recognised by that quad and the fingerprint of its texels: a number, so no game data is stored
// here. The game's own polygon list, its DS picture and everything it can read stay untouched.
#include <algorithm>
#include <array>
#include <cstdint>

namespace full_picture {
constexpr int picture_w=256,picture_h=192;

inline uint64_t fingerprint(const uint8_t* texels){
    uint64_t h=0xcbf29ce484222325ull;
    for(int i=0;i<picture_w*picture_h;++i){h^=texels[i];h*=0x100000001b3ull;}
    return h;
}
constexpr unsigned texture_format(uint32_t param){return (param>>26)&7u;}
constexpr unsigned texture_address(uint32_t param){return (param&0xffffu)<<3;}
constexpr int texture_width(uint32_t param){return 8<<((param>>20)&7u);}
constexpr int texture_height(uint32_t param){return 8<<((param>>23)&7u);}

// An axis-aligned quad whose s depends only on x and t only on y.
struct Quad {int x0=0,x1=0,y0=0,y1=0,s0=0,s1=0,t0=0,t1=0;};
template<class Polygon> bool quad_of(const Polygon& p,Quad& q){
    if(p.Degenerate || p.NumVertices!=4 || p.PerspectiveProjection || p.Type || p.VTop>=4 || p.VBottom>=4)return false;
    q.x0=q.x1=p.Vertices[0]->FinalPosition[0];q.y0=q.y1=p.Vertices[0]->FinalPosition[1];
    for(unsigned v=1;v<4;++v){
        q.x0=std::min(q.x0,static_cast<int>(p.Vertices[v]->FinalPosition[0]));q.x1=std::max(q.x1,static_cast<int>(p.Vertices[v]->FinalPosition[0]));
        q.y0=std::min(q.y0,static_cast<int>(p.Vertices[v]->FinalPosition[1]));q.y1=std::max(q.y1,static_cast<int>(p.Vertices[v]->FinalPosition[1]));
    }
    if(q.x0>=q.x1 || q.y0>=q.y1)return false;
    unsigned corners=0;int s[2]{},t[2]{};bool have_s[2]{},have_t[2]{};
    for(unsigned v=0;v<4;++v){
        const auto& a=*p.Vertices[v];
        const int c=a.FinalPosition[0]==q.x1,r=a.FinalPosition[1]==q.y1;
        if((!c && a.FinalPosition[0]!=q.x0) || (!r && a.FinalPosition[1]!=q.y0))return false;
        corners|=1u<<(2*r+c);
        if(have_s[c] && s[c]!=a.TexCoords[0])return false;
        if(have_t[r] && t[r]!=a.TexCoords[1])return false;
        s[c]=a.TexCoords[0];t[r]=a.TexCoords[1];have_s[c]=have_t[r]=true;
    }
    q.s0=s[0];q.s1=s[1];q.t0=t[0];q.t1=t[1];
    return corners==15u;
}
// A whole 256x192 picture of 8-bit texels in a 256x256 texture, laid exactly over the DS screen.
template<class Polygon> bool covers_screen(const Polygon& p,int left,Quad& q){
    if(texture_format(p.TexParam)!=4u || texture_width(p.TexParam)!=256 || texture_height(p.TexParam)!=256)return false;
    if(texture_address(p.TexParam)+static_cast<unsigned>(picture_w*picture_h)>0x80000u || !quad_of(p,q))return false;
    return q.x0==left && (q.x1==left+picture_w || q.x1==left+picture_w-1) && q.y0==0 && q.y1==picture_h &&
           q.s0==0 && q.s1>=16*(picture_w-1) && q.s1<=16*picture_w && q.t0==0 && q.t1==16*picture_h;
}
// ---- a piece of the second list ----
constexpr int half_floor(int v){return v>=0?v/2:-((1-v)/2);}   // first pixel whose centre is at or past v/2
// Texture coordinate at the centre of pixel r of a span that runs from a2/2 to b2/2.
inline int at_centre(int r,int a2,int b2,int t0,int t1){
    const int64_t n=(static_cast<int64_t>(2*r+1)-a2)*(t1-t0),d=b2-a2;
    return t0+static_cast<int>(n>=0?(n+d/2)/d:-((-n+d/2)/d));
}
template<class Polygon,class Vertex> struct Piece {
    Polygon polygon{};std::array<Vertex,4> vertices{};
    void set(const Polygon& from,const Quad& was,int x0,int x1,int y0,int y1,int s0,int s1,int t0,int t1){
        polygon=from;
        for(unsigned v=0;v<4;++v){
            Vertex& q=vertices[v];q=*from.Vertices[v];
            const bool right=q.FinalPosition[0]==was.x1,low=q.FinalPosition[1]==was.y1;
            q.FinalPosition[0]=right?x1:x0;q.FinalPosition[1]=low?y1:y0;
            q.HiresPosition[0]=q.FinalPosition[0]*16;q.HiresPosition[1]=q.FinalPosition[1]*16;
            q.TexCoords[0]=static_cast<int16_t>(right?s1:s0);q.TexCoords[1]=static_cast<int16_t>(low?t1:t0);
            polygon.Vertices[v]=&q;
        }
        polygon.YTop=y0;polygon.YBottom=y1;
        polygon.XTop=vertices[polygon.VTop].FinalPosition[0];polygon.XBottom=vertices[polygon.VBottom].FinalPosition[0];
    }
    // `was` moved to the box (x0..x1, y0..y1)/2 and cut at the screen. False when nothing of it is left.
    bool place(const Polygon& from,const Quad& was,int x0,int x1,int y0,int y1,int width){
        const int l=std::max(0,half_floor(x0)),r=std::min(width,half_floor(x1));
        const int t=std::max(0,half_floor(y0)),b=std::min(picture_h,half_floor(y1));
        if(l>=r || t>=b)return false;
        set(from,was,l,r,t,b,at_centre(l,x0,x1,was.s0,was.s1),at_centre(r,x0,x1,was.s0,was.s1),
            at_centre(t,y0,y1,was.t0,was.t1),at_centre(b,y0,y1,was.t0,was.t1));
        return true;
    }
};
// Texture memory (one of the four 128 KB blocks) that no polygon of this frame reads; -1 when there is none.
template<class List> int free_block(const List& list,unsigned count){
    constexpr unsigned bits[8]={0,8,2,4,8,2,8,16};
    std::array<bool,4> busy{};
    for(unsigned i=0;i<count;++i){
        const uint32_t p=list[i]->TexParam;const unsigned format=texture_format(p);
        if(!format)continue;
        const unsigned from=texture_address(p),to=from+static_cast<unsigned>(texture_width(p)*texture_height(p))*bits[format]/8u;
        for(unsigned b=from>>17;b<4u && b<=(to-1u)>>17;++b)busy[b]=true;
        if(format==5u)busy[1]=true;   // compressed textures keep their palette indexes here
    }
    for(int b=3;b>=0;--b)if(!busy[static_cast<unsigned>(b)])return b<<17;
    return -1;
}
} // namespace full_picture
