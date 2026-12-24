// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Stand-ins for the renderer's polygon types, a quad maker and a tiny drawing routine for the tests of
// runtime/dev_full_picture.hpp and the scenes built on it. All pictures here are invented.
#include "dev_full_picture.hpp"
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <vector>
#define CHECK(x) do{if(!(x)){std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#x);std::exit(1);}}while(0)

struct Vertex {int FinalPosition[2]{},HiresPosition[2]{},FinalColor[3]{};std::int16_t TexCoords[2]{};};
struct Polygon {
    Vertex* Vertices[10]{};
    unsigned NumVertices=4,Attr=0,TexParam=0,TexPalette=0;
    bool Degenerate=false,PerspectiveProjection=false,Translucent=false;
    int Type=0;
    unsigned VTop=0,VBottom=1;
    int FinalZ[10]{},FinalW[10]{};
    int YTop=0,YBottom=0,XTop=0,XBottom=0;
};
using List=std::array<Polygon*,64>;
struct Made {
    Polygon p;std::array<Vertex,4> v{};
    // The game's order: top left, bottom left, bottom right, top right.
    Made(std::uint32_t texture,int x0,int y0,int x1,int y1,int s0,int t0,int s1,int t1){
        const int x[4]={x0,x0,x1,x1},y[4]={y0,y1,y1,y0},s[4]={s0,s0,s1,s1},t[4]={t0,t1,t1,t0};
        for(unsigned i=0;i<4;++i){v[i].FinalPosition[0]=x[i];v[i].FinalPosition[1]=y[i];v[i].TexCoords[0]=static_cast<std::int16_t>(s[i]);
            v[i].TexCoords[1]=static_cast<std::int16_t>(t[i]);v[i].FinalColor[0]=511;p.Vertices[i]=&v[i];}
        p.TexParam=texture;p.YTop=y0;p.YBottom=y1;p.XTop=p.XBottom=x0;
    }
    Made(const Made&)=delete;
};
constexpr std::uint32_t texture(unsigned format,unsigned sw,unsigned sh,unsigned address){return (address>>3)|(sw<<20)|(sh<<23)|(format<<26);}
constexpr std::uint32_t page_texture=texture(4,5,5,0x10000);

// Each covered pixel gets call(column,row,s,t) with the renderer's own straight-line interpolation.
inline void draw(const Polygon& p,const std::function<void(int,int,int,int)>& call){
    full_picture::Quad q;CHECK(full_picture::quad_of(p,q));
    CHECK(q.x0>=0 && q.y0>=0 && q.y1<=192 && p.YTop==q.y0 && p.YBottom==q.y1);
    const auto at=[](int a,int b,int k,int n){return a<b?a+(b-a)*k/n:b+(a-b)*(n-k)/n;};
    for(int y=q.y0;y<q.y1;++y)for(int x=q.x0;x<q.x1;++x)
        call(x,y,at(q.s0,q.s1,x-q.x0,q.x1-q.x0)>>4,at(q.t0,q.t1,y-q.y0,q.y1-q.y0)>>4);
}
