// The roster's floor beyond the 16:9 frame (dev_roster_floor.hpp). Corner colours, rows and coordinates are those of the
// game's own polygon lists; the pattern is drawn here (diamonds of 32 columns and 16 rows, as the game's).
#include "dev_jobs_backdrop.hpp"
#include "dev_roster_floor.hpp"
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"check failed at line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace roster_floor;
namespace {
constexpr int frame=342;
constexpr Color high=stop[0],middle=stop[1],low{159,239,191}; // low: as the edge of the screen cuts it with six units
Pieces pieces(std::initializer_list<Band> light){
    Pieces p;p.frame=frame;p.alpha=5;
    for(const Band& b:light)p.add(b);
    const Color dim{79,79,79},full{175,175,175};
    for(int x:{0,171}){
        p.add(Tile{x,x+171,96,192,85*16+x*16,(85+171)*16+x*16,0,1536,full,full}); // any order
        p.add(Tile{x,x+171,0,96,85*16+x*16,(85+171)*16+x*16,511,2048,dim,full});
    }
    static constexpr int wide[16]={0,4,8,12,16,20,24,28,30,28,24,20,16,12,8,4};
    for(int t=0;t<128;++t)for(int s=0;s<128;++s){
        const int w=wide[(t-1)&15],at=s%32;
        p.texel[static_cast<size_t>(t*128+s)]=static_cast<uint8_t>(at>=16-w/2 && at<16+w/2?1:23<<3|2);
    }
    p.colour[2]=static_cast<uint16_t>(6|12<<5|15<<10);
    return p;
}
uint32_t at(const Beyond& f,int x,int y){return f.pixel[static_cast<size_t>(y+above)*width+static_cast<size_t>(x)];}
int bright(uint32_t c){return static_cast<int>((c&63)+(c>>8&63)+(c>>16&63));}
bool draws(Pieces p){Beyond f;draw(f,p);return f.ok;}
}
int main(){
    // At rest with a clan of six: the middle stop in row 66 (dump 2290).
    const std::initializer_list<Band> rest{{66,192,middle,low},{0,66,{351,367,255},middle}};
    {
        Pieces p=pieces(rest);Beyond f;draw(f,p,true);
        CHECK(f.ok && f.frame==frame && f.pixel.size()==384u*216u);
        // Row 0 in the window: 0xaeb67d and 0x929a69 (6 bits: 43 45 31 and 36 38 26).
        uint32_t light=0,dark=0xffffffff;
        for(int x=0;x<32;++x){const uint32_t c=at(f,x,0);if(bright(c)>bright(light))light=c;if(bright(c&0xffffff)<bright(dark&0xffffff))dark=c;}
        CHECK((light&0xffffff)==(43u|45u<<8|31u<<16));CHECK((dark&0xffffff)==(36u|38u<<8|26u<<16));
        // The pattern goes on in step over the top edge (16 rows) and to the right (32 columns).
        const auto lit=[&](int x,int y){int m=0;for(int i=0;i<32;++i)m=std::max(m,bright(at(f,i,y)));return bright(at(f,x,y))==m;};
        for(int y=-above;y<0;++y){int n=0;for(int x=0;x<32;++x)n+=lit(x,y)!=lit(x,y+32);CHECK(n==0);}
        for(int y=-above;y<rows;++y)for(int x=frame;x<width;++x)CHECK(at(f,x,y)==at(f,x-32,y));
        // No step in the light over the edge, and it only gets lighter on the way up, by at most one of 63 a row.
        const auto field=[&](int y){int m=0;for(int x=0;x<32;++x)m=std::max(m,static_cast<int>(at(f,x,y)&63));return m;};
        for(int y=-above,was=99;y<=1;++y)if((y&15)!=2){CHECK(field(y)<=was && (was==99 || field(y)>=was-1));was=field(y);} // row 2 is all dark
        CHECK(field(-above)>field(0));
        // Without `whole` the same pixels, but only outside the frame.
        Beyond o;Pieces q=pieces(rest);draw(o,q);
        CHECK(o.ok);
        for(int y=-above;y<rows;++y)for(int x=y<0?0:frame;x<width;++x)CHECK(at(o,x,y)==at(f,x,y));
    }
    {   // Further down (dumps 2438, 2298): the light over its last stop is one colour; a stop just over the edge.
        Pieces p=pieces({{0,12,high,high},{12,138,high,middle},{138,192,middle,{239,287,207}}});Beyond f;draw(f,p,true);
        CHECK(f.ok);for(int x=0;x<width;++x)CHECK(at(f,x,-20)==at(f,x,-4) || bright(at(f,x,-20))!=bright(at(f,x,-4)));
        Pieces q=pieces({{0,106,{383,383,271},middle},{106,192,middle,{191,255,191}}});draw(f,q,true);
        CHECK(f.ok);int m=0;for(int x=0;x<32;++x)m=std::max(m,static_cast<int>(at(f,x,-21)&63));CHECK(m==high[0]>>3);
        CHECK(draws(pieces({{0,20,high,high},{20,146,high,middle},{146,192,middle,{239,287,207}}})));
        CHECK(draws(pieces({{0,114,high,middle},{114,192,middle,{207,271,207}}})));
        CHECK(draws(pieces({{0,192,high,high}})));
    }
    {   // A clan of 24, Sort Units (dumps 2356, 2400, 2545): the light ends above the last row and stays as it is there.
        constexpr Color last{143,223,175};
        CHECK(draws(pieces({{0,63,{351,367,255},middle},{63,189,middle,last},{189,192,last,last}})));
        CHECK(draws(pieces({{0,71,{351,367,255},middle},{71,192,middle,low}})));
        Pieces p=pieces({{0,58,{351,351,255},middle},{58,184,middle,last},{184,192,last,last}});Beyond f;draw(f,p,true);
        CHECK(f.ok);
        const auto field=[&](int y){int m=0;for(int x=0;x<32;++x)m=std::max(m,static_cast<int>(at(f,x,y)&63));return m;};
        for(int y=-above,was=99;y<=1;++y)if((y&15)!=2){CHECK(field(y)<=was && (was==99 || field(y)>=was-1));was=field(y);}
        CHECK(!draws(pieces({{0,58,{351,351,255},middle},{58,184,middle,low},{184,192,low,low}})));   // not the game's colour there
    }
    {   // The pattern moved for a taller panel (scene_room): the rows above it follow.
        Pieces p=pieces(rest),q=pieces(rest);Beyond a,b;
        for(int i=0;i<q.tiles;++i){Tile& t=q.tile[static_cast<size_t>(i)];t.s0+=16*12;t.s1+=16*12;t.t0+=16*5;t.t1+=16*5;}
        draw(a,p,true);draw(b,q,true);CHECK(a.ok && b.ok);
        const auto dark=[](const Beyond& f,int x,int y){int m=0;for(int i=0;i<32;++i)m=std::max(m,bright(at(f,i,y)));return bright(at(f,x,y))<m;};
        for(int y=-above;y<-8;++y)for(int x=0;x<width-32;++x)if((y&15)!=2)CHECK(dark(b,x,y)==dark(a,x+12,y+5) || (y+5)%16==2);
    }
    // Anything else is not this floor.
    CHECK(!draws(Pieces{}));
    CHECK(!draws(pieces({{0,66,{351,367,255},middle}})));                               // not down to the last row
    CHECK(!draws(pieces({{0,66,{351,367,255},{287,319,239}},{66,192,{287,319,239},low}}))); // other colours
    CHECK(!draws(pieces({{0,66,{255,367,255},middle},{66,192,middle,low}})));            // the cut edge is not on the light
    CHECK(!draws(pieces({{0,66,{351,367,255},middle},{60,192,middle,low}})));            // bands that do not meet
    {Pieces p=pieces(rest);p.strange=1;CHECK(!draws(p));}
    {Pieces p=pieces(rest);p.tiles=0;CHECK(!draws(p));}
    {Pieces p=pieces(rest);for(int i=0;i<p.tiles;++i)if(p.tile[static_cast<size_t>(i)].x1==frame)p.tile[static_cast<size_t>(i)].x1=305;CHECK(!draws(p));}
    {   // The page: the frame at (0,24), the floor around it; black without it, or when it is another width's.
        std::vector<uint32_t> wide(static_cast<size_t>(frame)*192,0x123456),floor(384u*216u),c;
        for(size_t i=0;i<floor.size();++i)floor[i]=0x010000u+static_cast<uint32_t>(i);
        viewer_jobs::floor_beyond={floor.data(),frame};viewer_jobs::roster_scene(c,wide.data(),frame);
        for(int y=0;y<216;++y)for(int x=0;x<384;++x){const size_t i=static_cast<size_t>(y)*384+static_cast<size_t>(x);CHECK(c[i]==(y>=24 && x<frame?0x123456u:floor[i]));}
        for(int k=0;k<2;++k){
            viewer_jobs::floor_beyond={k?floor.data():nullptr,k?frame-2:frame};viewer_jobs::roster_scene(c,wide.data(),frame);
            for(int y=0;y<216;++y)for(int x=0;x<384;++x)CHECK(c[static_cast<size_t>(y)*384+static_cast<size_t>(x)]==(y>=24 && x<frame?0x123456u:viewer_jobs::outside_frame));
        }
        viewer_jobs::floor_beyond={};
    }
    std::puts("dev_roster_floor: PASS");
}
