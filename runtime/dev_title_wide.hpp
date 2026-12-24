// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The title in 16:9 (owner: option A with the slide, 21 Dec 2026).
//
// The game's crest is one tall 256x384 picture: its upper half is the upper DS screen's background, its lower
// half a full-screen 3D quad under the lettering and the menu. In the 16:9 picture the crest is enlarged
// evenly (width/256 both ways) and rests with its bottom at the bottom of the screen; the drifting lights lie
// on the crest and are enlarged with it. Lettering, menu and copyright keep their size and place.
// When the game plays its opening (the crest fading in alone), the picture starts at the crest's top and
// slides down to that rest. Everywhere else the crest is at rest from the first picture.
#include "dev_full_picture.hpp"
#include <cmath>

namespace title_wide {
using namespace full_picture;
constexpr uint64_t texels=0x0f28870a1a243850ull;   // the crest's lower half

// The rings and the small moving light over the crest: square A5I3 pictures. The lettering's are all wide.
template<class Polygon> bool light(const Polygon& p){
    return texture_format(p.TexParam)==6u && texture_width(p.TexParam)==texture_height(p.TexParam) && !p.Degenerate &&
           !p.PerspectiveProjection && !p.Type && p.NumVertices>=3 && p.NumVertices<=10;
}
// One light moved with the crest. The small lights turn, and the DS screen's edge may already have cut them, so
// this takes any convex piece, maps its corners and cuts it at the window's edges.
template<class Polygon,class Vertex> struct Light {
    Polygon polygon{};std::array<Vertex,10> vertices{};
    template<class X,class Y> bool place(const Polygon& from,X&& map_x,Y&& map_y,int width){
        struct Point {double v[4];};   // x, y, s, t
        // Ten corners, and each of the four cuts can make half as many again when the piece crosses itself: 10, 15, 22, 33, 49.
        constexpr size_t most_corners = 49;
        std::array<Point, most_corners> a{}, b{};
        unsigned n = 0;
        for(unsigned i=0;i<from.NumVertices;++i){const Vertex& q=*from.Vertices[i];
            a[n++]={{map_x(q.FinalPosition[0]),map_y(q.FinalPosition[1]),static_cast<double>(q.TexCoords[0]),static_cast<double>(q.TexCoords[1])}};}
        const auto cut=[&](unsigned axis,double limit,double side){   // keeps side*(v-limit)>=0
            unsigned m=0;
            for(unsigned i=0;i<n;++i){
                const Point &p=a[i],&q=a[(i+1u)%n];
                const double dp=side*(p.v[axis]-limit),dq=side*(q.v[axis]-limit);
                if(dp>=0)b[m++]=p;
                if((dp>=0)!=(dq>=0)){Point c;for(unsigned k=0;k<4;++k)c.v[k]=p.v[k]+(q.v[k]-p.v[k])*dp/(dp-dq);b[m++]=c;}
            }
            a=b;n=m;
        };
        cut(0,0,1);cut(0,width,-1);cut(1,0,1);cut(1,picture_h,-1);
        polygon=from;unsigned m=0;
        for(unsigned i=0;i<n;++i){
            const int x=static_cast<int>(a[i].v[0]+0.5),y=static_cast<int>(a[i].v[1]+0.5);
            if(m && vertices[m-1].FinalPosition[0]==x && vertices[m-1].FinalPosition[1]==y)continue;
            if(m==vertices.size())return false;
            Vertex& q=vertices[m];q=*from.Vertices[0];
            q.FinalPosition[0]=x;q.FinalPosition[1]=y;q.HiresPosition[0]=x*16;q.HiresPosition[1]=y*16;
            q.TexCoords[0]=static_cast<int16_t>(std::lround(a[i].v[2]));q.TexCoords[1]=static_cast<int16_t>(std::lround(a[i].v[3]));
            polygon.Vertices[m]=&q;polygon.FinalZ[m]=from.FinalZ[0];polygon.FinalW[m]=from.FinalW[0];++m;
        }
        if(m<3)return false;
        polygon.NumVertices=m;polygon.VTop=polygon.VBottom=0;   // the ends, chosen as the game's own pieces have them
        polygon.YTop=picture_h;polygon.YBottom=polygon.XBottom=0;
        for(unsigned i=0;i<m;++i){
            const int x=vertices[i].FinalPosition[0],y=vertices[i].FinalPosition[1];
            if(y<polygon.YTop){polygon.YTop=y;polygon.XTop=x;polygon.VTop=i;}
            if(y>polygon.YBottom || (y==polygon.YBottom && x>polygon.XBottom)){polygon.YBottom=y;polygon.XBottom=x;polygon.VBottom=i;}
        }
        return polygon.YTop<polygon.YBottom;
    }
};

// How far the picture still is from its rest, counted in finished pictures. Buttons never touch it.
struct Slide {
    static constexpr int wait=16,frames=148;   // the first pictures of the fade-in, then the movement
    bool on=false;int age=0;
    void update(bool title,bool opening){
        if(!title){on=false;age=0;return;}
        if(!on){on=true;age=opening?0:wait+frames;}
        else if(age<wait+frames)++age;
    }
    bool resting() const {return !on || age>=wait+frames;}
    // Whole screen rows the crest lies below its rest: from its top at the screen's top down to 0.
    int rows(int width) const {
        const int all=std::max(0,(3*width-2*picture_h)/2);
        if(resting())return 0;
        const double t=std::max(0,age-wait)/static_cast<double>(frames);
        return all-static_cast<int>(all*(t*t*(3.0-2.0*t))+0.5);
    }
};

// The window's list. The pieces live here until the next picture.
template<class Polygon,class Vertex> class Pictures {
    std::array<Piece<Polygon,Vertex>,2> halves_{};
    std::array<Light<Polygon,Vertex>,128> lights_{};
public:
    // Fills `out` with the window's list and returns its length; 0 = leave the frame as it is.
    // upper_param: the texture parameter of the upper half's picture, 0 when it is not needed.
    template<class List> unsigned build(const List& list,unsigned count,unsigned crest,int width,int rows,uint32_t upper_param,List& out){
        const int left=(width-picture_w)/2;
        Quad q;
        if(crest>=count || count+1u>out.size() || !covers_screen(*list[crest],left,q))return 0;
        q.s1=16*picture_w;
        const int seam=2*picture_h-3*width/2+2*rows;   // twice the row where the two halves meet
        unsigned n=0,used=0;
        for(unsigned i=0;i<count;++i){
            Polygon* p=list[i];
            if(i==crest){
                if(upper_param && halves_[0].place(*p,q,0,2*width,seam-3*width/2,seam,width)){
                    halves_[0].polygon.TexParam=upper_param;halves_[0].polygon.TexPalette=0;
                    out[n++]=&halves_[0].polygon;
                }
                if(halves_[1].place(*p,q,0,2*width,seam,seam+3*width/2,width))out[n++]=&halves_[1].polygon;
            }else if(light(*p) && used<lights_.size()){
                const double scale=width/static_cast<double>(picture_w);
                if(lights_[used].place(*p,[&](int v){return (v-left)*scale;},[&](int v){return seam/2.0+v*scale;},width))
                    out[n++]=&lights_[used++].polygon;
            }else out[n++]=p;
        }
        return n;
    }
};

// ---- the upper half ----
constexpr unsigned upper_bytes=2u*picture_w*picture_h;
constexpr uint32_t upper_texture(unsigned address){return (address>>3)|(5u<<20)|(5u<<23)|(7u<<26);}   // 256x256, direct colour
// The upper DS screen's text backgrounds (on the title four: two hold the crest, two are empty) as a direct-colour picture, without the screen's own
// brightness (the crest quad's fade applies to both halves alike). False when it is built in another way.
template<class ReadBg> bool decode_upper(uint32_t dispcnt,const std::array<uint16_t,4>& control,ReadBg&& bg,const uint16_t* palette,uint16_t* out){
    if(((dispcnt>>16)&3u)!=1u || (dispcnt&(1u<<30)) || (dispcnt&0x80u))return false;
    std::array<unsigned,4> order{};unsigned layers=0;
    for(unsigned priority=0;priority<4;++priority)for(unsigned i=0;i<4;++i)
        if((dispcnt&(0x100u<<i)) && (control[i]&3u)==priority)order[layers++]=i;
    if(!layers)return false;
    for(unsigned k=0;k<layers;++k)if(order[k]>1u && (dispcnt&7u))return false;
    for(unsigned y=0;y<static_cast<unsigned>(picture_h);++y)for(unsigned x=0;x<static_cast<unsigned>(picture_w);++x){
        unsigned index=0;
        for(unsigned k=0;k<layers && !index;++k){
            const unsigned c=control[order[k]],map=((c>>8)&31u)*0x800u+2u*((y/8u)*32u+x/8u);
            const unsigned e=bg(map)|(static_cast<unsigned>(bg(map+1u))<<8);
            const unsigned tx=(e&0x400u)?7u-(x&7u):x&7u,ty=(e&0x800u)?7u-(y&7u):y&7u;
            const unsigned tiles=((c>>2)&15u)*0x4000u,tile=e&0x3ffu;
            if(c&0x80u)index=bg(tiles+tile*64u+ty*8u+tx);
            else if((index=(bg(tiles+tile*32u+ty*4u+tx/2u)>>((tx&1u)*4u))&15u))index+=(e>>12)*16u;   // 16 colours
        }
        out[y*static_cast<unsigned>(picture_w)+x]=static_cast<uint16_t>(palette[index]|0x8000u);
    }
    return true;
}
} // namespace title_wide
