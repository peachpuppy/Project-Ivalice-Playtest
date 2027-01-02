#pragma once
// v0.4.7 (owner, Dec 22: "the floor continues behind the panels"). The Unit Info roster stands on a floor that the DS
// screen cuts off at its top row and the 16:9 frame at its last column. Our pages are 24 rows higher and 42 columns wider
// than that frame. This is the rest of the same floor, worked out from the game's own pieces of each picture:
//  - light: untextured bands, one colour per row, that move with the camera. Three colour stops 126 rows apart; the
//    polygon list has them cut at the screen's edges.
//  - pattern: a 128x128 picture of diamonds over it, its shade one step more per row for the first 96 rows.
// Nothing is copied from another place of the picture, stretched or mirrored. A floor that is not made exactly like this
// is not continued (ok stays false): the page keeps its black there.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace roster_floor {
constexpr int above=24,rows=192,width=384,pattern_size=128;
using Color=std::array<int,3>;                        // r, g, b as the renderer has them at a corner (9 bits)
struct Band {int y0=0,y1=0;Color c0{},c1{};};         // light: rows y0..y1-1
struct Tile {int x0=0,x1=0,y0=0,y1=0,s0=0,s1=0,t0=0,t1=0;Color c0{},c1{};}; // pattern; s, t in 1/16
struct Pieces {
    int frame=0;                                      // columns of the 16:9 frame
    int bands=0,tiles=0,strange=0;                    // strange: far pieces that are neither
    std::array<Band,4> band{};
    std::array<Tile,8> tile{};
    int alpha=0;                                      // of the pattern's polygons, 0-31
    std::array<uint8_t,pattern_size*pattern_size> texel{};     // 5 bits alpha, 3 bits colour number
    std::array<uint16_t,8> colour{};
    void clear(){frame=bands=tiles=strange=alpha=0;}
    bool any()const{return bands || tiles;}
    void add(const Band& b){if(bands<static_cast<int>(band.size()))band[static_cast<size_t>(bands++)]=b;else ++strange;}
    void add(const Tile& t){if(tiles<static_cast<int>(tile.size()))tile[static_cast<size_t>(tiles++)]=t;else ++strange;}
};
// The renderer's straight interpolation: from the smaller value up, whichever end it is at.
constexpr int between(int a,int b,int i,int n){return n<=0 || a==b?a:a<b?a+(b-a)*i/n:b+(a-b)*(n-i)/n;}
constexpr int down(int v,int n){return v>=0?v/n:-((n-1-v)/n);}
constexpr int spacing=126;
// The last one is seen whole only with a big clan (24 units, Sort Units: rows 184-192); with a small one the edge cuts it.
constexpr std::array<Color,3> stop{{{399,383,271},{287,319,223},{143,223,175}}};

// The finished pixels, 6 bits a channel as the renderer has them (r, g<<8, b<<16, alpha 31<<24).
struct Beyond {
    bool ok=false;
    int frame=0;
    std::vector<uint32_t> pixel;                      // width x (above+rows); only what the frame does not show is meant
};
struct Light {
    bool ok=false;int middle=0;Color top{};           // row of the middle stop; the first row's colour as the game cut it
    const Pieces* p=nullptr;
    Color at(int y)const{
        if(y>=0){
            for(int i=0;i<p->bands;++i){const Band& b=p->band[static_cast<size_t>(i)];
                if(y>=b.y0 && y<b.y1){Color c{};for(size_t k=0;k<3;++k)c[k]=between(b.c0[k],b.c1[k],y-b.y0,b.y1-b.y0);return c;}}
            return top;
        }
        int y1=0;Color c1=top;                         // up from the cut edge to the next stop, then from stop to stop
        for(int s=2;s>=0;--s){
            const int row=middle+(s-1)*spacing;
            if(row>=0)continue;
            if(y>=row){Color c{};for(size_t k=0;k<3;++k)c[k]=between(stop[static_cast<size_t>(s)][k],c1[k],y-row,y1-row);return c;}
            y1=row;c1=stop[static_cast<size_t>(s)];
        }
        return stop[0];                                // over the last stop the light stays as it is
    }
};
inline Light read_light(Pieces& p){
    Light l;l.p=&p;
    if(p.bands<1 || p.bands>3)return l;
    std::sort(p.band.begin(),p.band.begin()+p.bands,[](const Band& a,const Band& b){return a.y0<b.y0;});
    int y=0;bool found=false;
    for(int i=0;i<p.bands;++i){const Band& b=p.band[static_cast<size_t>(i)];
        if(b.y0!=y || b.y1<=y || (i && b.c0!=p.band[static_cast<size_t>(i-1)].c1))return l;
        y=b.y1;
        if(i+1==p.bands)break;
        const auto at=std::find(stop.begin(),stop.end(),b.c1); // two bands meet at a stop
        if(at==stop.end())return l;
        const int middle=y-(static_cast<int>(at-stop.begin())-1)*spacing;
        if(found && middle!=l.middle)return l;
        l.middle=middle;found=true;
    }
    if(y!=rows)return l;
    l.top=p.band[0].c0;
    if(!found){                                        // one colour from top to bottom: beyond an outer stop
        if(p.band[0].c0!=p.band[0].c1)return l;
        if(p.band[0].c0==stop[0])l.middle=rows+spacing;else return l;
    }
    // The cut edge must be on this light, or the way up from it would show a step: at most one 5-bit step off.
    const int row=-l.middle;
    for(size_t k=0;k<3;++k){
        const int want=row<=-spacing?stop[0][k]:row<=0?between(stop[0][k],stop[1][k],row+spacing,spacing):
                       row<spacing?between(stop[1][k],stop[2][k],row,spacing):stop[2][k];
        if(std::abs(want-l.top[k])>16)return l;
    }
    l.ok=true;return l;
}
inline bool good_tiles(const Pieces& p){
    if(p.tiles<2 || p.strange || p.alpha<1 || p.alpha>31)return false;
    for(int i=0;i<p.tiles;++i){const Tile& t=p.tile[static_cast<size_t>(i)];
        if(t.x1<=t.x0 || t.y1<=t.y0 || t.s1-t.s0!=(t.x1-t.x0)*16)return false;}
    return true;
}
// whole: every pixel, also those the frame shows itself (for a comparison with it).
inline void draw(Beyond& out,Pieces& p,bool whole=false){
    out.ok=false;out.frame=p.frame;
    const Light light=read_light(p);
    if(!light.ok || p.frame<256 || p.frame>width || !good_tiles(p))return;
    // Each column of the page: the piece of the top row that holds it, or the last piece going on.
    const auto piece=[&p](int x,int y)->const Tile*{
        const Tile* last=nullptr;
        for(int i=0;i<p.tiles;++i){const Tile& t=p.tile[static_cast<size_t>(i)];
            if(y<t.y0 || y>=t.y1)continue;
            if(x>=t.x0 && x<t.x1)return &t;
            if(t.x1==p.frame)last=&t;}
        return x>=p.frame?last:nullptr;
    };
    for(int y=0;y<rows;++y)for(int x:{0,p.frame-1,p.frame})if(!piece(x,y))return;
    out.pixel.resize(static_cast<size_t>(width)*(above+rows));
    for(int y=-above;y<rows;++y){
        const Color lit=light.at(y);
        uint32_t* row=out.pixel.data()+static_cast<size_t>(y+above)*width;
        for(int x=whole || y<0?0:p.frame;x<width;++x){
            const Tile* t=piece(x,std::max(0,y));
            if(!t)return;
            const int n=t->y1-t->y0,i=y-t->y0;
            const int tv=y>=0?between(t->t0,t->t1,i,n):t->t0+down((t->t1-t->t0)*i,n);
            const int u=down(t->s0+(x-t->x0)*16,16)&(pattern_size-1),v=down(tv,16)&(pattern_size-1);
            const uint8_t texel=p.texel[static_cast<size_t>(v)*pattern_size+static_cast<size_t>(u)];
            const int a=(((texel>>3)+1)*(p.alpha+1)-1)>>5;
            const uint16_t ink=p.colour[texel&7u];
            uint32_t rgb=31u<<24;
            for(size_t k=0;k<3;++k){
                int c=lit[k]>>3;
                if(a){
                    const int shade=std::clamp(y>=0?between(t->c0[k],t->c1[k],i,n):t->c0[k]+down((t->c1[k]-t->c0[k])*i,n),0,511)>>3;
                    int tex=(ink>>(5*k)&31)<<1;if(tex)++tex;
                    c=((((tex+1)*(shade+1)-1)>>6)*(a+1)+c*(31-a))>>5;
                }
                rgb|=static_cast<uint32_t>(c&63)<<(8*k);
            }
            row[x]=rgb;
        }
    }
    out.ok=true;
}
} // namespace roster_floor
// The pieces of the picture whose 16:9 rows are ready (dev_geometry.cpp); empty where the scene has no such floor.
const roster_floor::Pieces& dev_geometry_roster_floor();
// Those of the saved picture after a state was loaded; empty if it had none (dev_video_states.inc).
const roster_floor::Pieces& dev_video_restored_floor();
