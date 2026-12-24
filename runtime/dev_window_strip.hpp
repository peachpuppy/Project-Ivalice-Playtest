#pragma once
/* Reader for the unit strip on the DS upper screen's battle page: the big unit in the ring, the small
 * units beside it, the L / R badges, the position number and marks, the "Lv. / job" bubble, and the red
 * objective bar with the law under it.
 *
 * Pure functions, presentation only: they read the picture the game already presented (0x00RRGGBB, 256
 * wide) and never read or write guest state. Lettering and sprites are taken from that live picture, so
 * every language and every unit comes out exactly as the game drew it and no game art is stored here.
 *
 * Used by the placement card (dev_window_roster.hpp). The name bubble under the turn queue can use the
 * same functions: read_strip() gives the bubble's colours and words for any side. */
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace viewer_strip {

constexpr int screen_w=256,screen_h=192;
constexpr uint32_t opaque=0xff000000u; // cut pixels are 0xFFRRGGBB; 0 = clear

// A cut-out piece of the game's picture, trimmed to what it holds.
struct Bits {
    int x=0,y=0,w=0,h=0;          // where it was on the DS screen
    std::vector<uint32_t> px;
    bool empty() const{return w<=0 || h<=0;}
    uint32_t get(int cx,int cy) const{return px[static_cast<size_t>(cy)*static_cast<size_t>(w)+static_cast<size_t>(cx)];}
    bool operator==(const Bits& o) const{return x==o.x && y==o.y && w==o.w && h==o.h && px==o.px;}
};
inline uint32_t at(const uint32_t* s,int x,int y){return s[y*screen_w+x]&0xffffffu;}
inline bool near_rgb(uint32_t a,uint32_t b,int tol=10){
    for(int k=0;k<24;k+=8)if(std::abs(static_cast<int>((a>>k)&255)-static_cast<int>((b>>k)&255))>tol)return false;
    return true;
}
// The pixels of x0..x1-1, y0..y1-1 that `keep(rgb,x,y)` accepts.
template<class K> Bits cut(const uint32_t* s,int x0,int y0,int x1,int y1,K&& keep){
    x0=std::max(0,x0);y0=std::max(0,y0);x1=std::min(screen_w,x1);y1=std::min(screen_h,y1);
    int ax=x1,ay=y1,bx=x0-1,by=y0-1;
    for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x)if(keep(at(s,x,y),x,y)){
        ax=std::min(ax,x);bx=std::max(bx,x);ay=std::min(ay,y);by=std::max(by,y);}
    Bits b;if(bx<ax)return b;
    b.x=ax;b.y=ay;b.w=bx-ax+1;b.h=by-ay+1;b.px.assign(static_cast<size_t>(b.w)*static_cast<size_t>(b.h),0u);
    for(int y=ay;y<=by;++y)for(int x=ax;x<=bx;++x){
        const uint32_t v=at(s,x,y);
        if(keep(v,x,y))b.px[static_cast<size_t>(y-ay)*static_cast<size_t>(b.w)+static_cast<size_t>(x-ax)]=opaque|v;
    }
    return b;
}
// Clears pieces of fewer than `least` pixels.
inline void drop_specks(Bits& b,int least){
    std::vector<char> done(b.px.size(),0);std::vector<int> part;
    for(size_t i=0;i<b.px.size();++i){
        if(!b.px[i] || done[i])continue;
        part.assign(1,static_cast<int>(i));done[i]=1;
        for(size_t k=0;k<part.size();++k){
            const int x=part[k]%b.w,y=part[k]/b.w;
            for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx){
                const int nx=x+dx,ny=y+dy,j=ny*b.w+nx;
                if(nx<0 || ny<0 || nx>=b.w || ny>=b.h || !b.px[static_cast<size_t>(j)] || done[static_cast<size_t>(j)])continue;
                done[static_cast<size_t>(j)]=1;part.push_back(j);
            }
        }
        if(static_cast<int>(part.size())<least)for(const int j:part)b.px[static_cast<size_t>(j)]=0;
    }
}
// Keeps the word around column `middle` (page): what is farther than a word space from it is no lettering.
inline void keep_word(Bits& b,int middle){
    if(b.empty())return;
    constexpr int space=8;             // the widest gap inside a name is 3 columns
    std::vector<char> ink(static_cast<size_t>(b.w),0);
    for(int y=0;y<b.h;++y)for(int x=0;x<b.w;++x)if(b.get(x,y))ink[static_cast<size_t>(x)]=1;
    int at=-1;
    for(int d=0;at<0 && d<=space;++d)for(const int x:{middle-b.x-d,middle-b.x+d})if(x>=0 && x<b.w && ink[static_cast<size_t>(x)])at=x;
    if(at<0)return;
    int x0=at,x1=at;
    for(int x=at-1;x>=0 && x0-x<=space;--x)if(ink[static_cast<size_t>(x)])x0=x;
    for(int x=at+1;x<b.w && x-x1<=space;++x)if(ink[static_cast<size_t>(x)])x1=x;
    int y0=b.h,y1=-1;
    for(int y=0;y<b.h;++y)for(int x=x0;x<=x1;++x)if(b.get(x,y)){y0=std::min(y0,y);y1=std::max(y1,y);}
    Bits r;r.x=b.x+x0;r.y=b.y+y0;r.w=x1-x0+1;r.h=y1-y0+1;
    for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x)r.px.push_back(b.get(x,y));
    b=std::move(r);
}
// Whether the game drew this piece with every pixel doubled: then nearly every pixel has an equal neighbour
// beside it and above or below it, whatever grid each layer (figure, crossed swords) starts on. Measured:
// 94.4% or more when doubled; while the figure grows or shrinks at most 93.8%, at its small size under 20%.
inline bool doubled(const Bits& b){
    int n=0,pairs=0;
    for(int y=0;y<b.h;++y)for(int x=0;x<b.w;++x){
        const uint32_t v=b.get(x,y);if(!v)continue;
        ++n;pairs+=((x>0 && b.get(x-1,y)==v) || (x+1<b.w && b.get(x+1,y)==v)) && ((y>0 && b.get(x,y-1)==v) || (y+1<b.h && b.get(x,y+1)==v));
    }
    return n>0 && pairs*1000>=n*941;
}
// A doubled piece at its real size. Every second pixel is exact for each layer, also when two layers start
// on different grids; the grid most blocks agree with is used.
inline Bits halve(const Bits& b){
    int best=-1,bx=0,by=0;
    for(int oy=0;oy<2;++oy)for(int ox=0;ox<2;++ox){
        int n=0;
        for(int y=oy;y+1<b.h;y+=2)for(int x=ox;x+1<b.w;x+=2){
            const uint32_t v=b.get(x,y);
            n+=v && v==b.get(x+1,y) && v==b.get(x,y+1) && v==b.get(x+1,y+1);
        }
        if(n>best){best=n;bx=ox;by=oy;}
    }
    Bits r;r.x=b.x+bx;r.y=b.y+by;r.w=(b.w-bx+1)/2;r.h=(b.h-by+1)/2;
    r.px.assign(static_cast<size_t>(r.w)*static_cast<size_t>(r.h),0u);
    for(int y=0;y<r.h;++y)for(int x=0;x<r.w;++x)
        r.px[static_cast<size_t>(y)*static_cast<size_t>(r.w)+static_cast<size_t>(x)]=b.get(bx+2*x,by+2*y);
    return r;
}

// ---- the page behind the strip ----------------------------------------------
// Cream page, darker border, and the ring: plain circles around (127.5, 156).
constexpr uint32_t k_cream=0xebd38a,k_sand=0xebc369,k_ring=0xeba210;
// After a broken law the whole page is teal, without the Judge: the same circles and the same strip in two colours only
// (menu crawl, 21 pictures). Its lower border may run through the circles, so there either colour is the page.
constexpr uint32_t k_teal=0x206971,k_teal_ring=0x208282;
struct Ground {uint32_t rgb=0;bool edge=false;}; // edge: within a pixel and a half of a circle (blended colours)
inline Ground ground(int x,int y,bool teal=false){
    constexpr int r2[5]={127,103,95,71,63}; // twice the radii 63.5, 51.5, 47.5, 35.5, 31.5
    constexpr uint32_t c[5]={k_sand,k_cream,k_ring,k_cream,k_ring};
    const int dx=2*x-255,dy=2*y-312,d=dx*dx+dy*dy;
    Ground g{(y>=188 || x<4 || x>=252)?k_sand:k_cream,false};
    for(int i=0;i<5;++i){
        if(d<=r2[i]*r2[i])g.rgb=c[i];
        g.edge|=d>=(r2[i]-3)*(r2[i]-3) && d<=(r2[i]+3)*(r2[i]+3);
    }
    if(teal){
        const bool inside=d<=r2[0]*r2[0];
        g.edge|=inside && y>=188;
        g.rgb=g.rgb==k_ring || (g.rgb==k_sand && !inside)?k_teal_ring:k_teal;
    }
    return g;
}
inline bool is_ground(uint32_t v,int x,int y,bool teal=false){
    const Ground g=ground(x,y,teal);
    if(near_rgb(v,g.rgb,3))return true;
    if(!g.edge)return false;
    if(teal){for(uint32_t p:{k_teal,k_teal_ring,0x207179u,0x207971u})if(near_rgb(v,p,3))return true;return false;}
    // All nine colours on the circles' edges (measured on an empty ring: no other pixel differs from ground()).
    for(uint32_t p:{k_cream,k_sand,k_ring,0xebb241u,0xebc361u,0xebd382u,0xebcb71u,0xebcb79u,0xebaa28u})if(near_rgb(v,p,3))return true;
    return false;
}

// ---- objective and law --------------------------------------------------------
constexpr uint32_t k_label=0xba5951;
struct Header {
    Bits objective,mark,label,law;
    bool ok=false;                // the red bar and the page under it are at full colour
    bool operator==(const Header& o) const{return ok==o.ok && objective==o.objective && mark==o.mark && label==o.label && law==o.law;}
};
inline bool page_ready(const uint32_t* s){ // the battle page; row 0 because a tall accent reaches row 1
    return s && near_rgb(at(s,60,0),0xb23028) && near_rgb(at(s,200,0),0xb23028) && near_rgb(at(s,128,20),k_cream) && near_rgb(at(s,20,40),0x928241);
}
inline Header read_header(const uint32_t* s){
    Header h;h.ok=page_ready(s);if(!h.ok)return h;
    auto any=[](uint32_t v,std::initializer_list<uint32_t> l){for(uint32_t c:l)if(near_rgb(v,c,4))return true;return false;};
    h.objective=cut(s,30,0,screen_w,16,[&](uint32_t v,int,int){return !any(v,{0xb23028u,0x822818u,0x922818u,0xa23020u});});
    h.label=cut(s,24,18,112,25,[&](uint32_t v,int,int){return near_rgb(v,k_label,4);});
    if(h.label.empty())return h; // a battle without a law
    h.mark=cut(s,18,24,37,42,[&](uint32_t v,int,int){return any(v,{0xf3d382u,0xb29a59u,0xcbb269u,0x928241u});});
    h.law=cut(s,38,25,214,40,[&](uint32_t v,int,int y){return !any(v,{0xdbc371u,0xcbaa59u,k_cream}) && !(y<26 && near_rgb(v,k_label,4));});
    return h;
}

// ---- the unit strip -------------------------------------------------------------
struct Tab {                      // the "Lv. / job" bubble, or the "01/02 / status" one
    bool shown=false;
    uint32_t fill=0,line=0,shade=0; // cyan for our side, pink for enemies, orange for a status: the bubble's own colours
    Bits level,job,icon;
    bool operator==(const Tab& o) const{return shown==o.shown && fill==o.fill && line==o.line && level==o.level && job==o.job && icon==o.icon;}
};
struct Unit {                     // one figure of the strip, at its small size
    Bits px;
    int center=0;                 // DS column of its middle, x2 (so half columns count)
    bool big=false;               // drawn doubled in the ring
    bool hidden=false;            // a badge, the number or the bubble lies over part of it
};
constexpr int ring_column=128;    // the middle of the ring
struct Strip {
    bool ok=false;                // the ring is at full colour and at least one figure is there
    bool left=false,right=false;  // the L / R badges
    Bits badge_l,badge_r,number,marks;
    Tab tab,status;               // name (right of the ring), status (left of it)
    std::vector<Unit> units;      // left to right
    std::vector<uint32_t> art;    // rows art_y0..art_y1-1 with only the figures left
    std::vector<int> middle;      // for each pixel of `art`: the middle of its figure, x2 (-1: two figures touch there)
};
constexpr int badge_y0=169,badge_y1=181,badge_lx=96,badge_rx=144,badge_w=16;
inline bool badge(const uint32_t* s,int x0){ // a white key with a dark letter
    return near_rgb(at(s,x0+3,badge_y0+1),0xfbfbeb) && near_rgb(at(s,x0+12,badge_y0+1),0xfbfbeb) && near_rgb(at(s,x0+3,badge_y0+7),0xfbfbeb);
}
constexpr int bubble_x0=129,bubble_x1=241,bubble_y1=121; // the bubble without its tail
constexpr int status_dx=-114;     // the status bubble is the same shape this far to the left
// `status`: the orange bubble left of the ring; its counter ("01/02") stands where the level does.
inline Tab read_tab(const uint32_t* page,bool status=false){
    Tab t;
    const auto same=[&](int x,int y,uint32_t c){return near_rgb(at(page,x,y),c,3);};
    // Places no word reaches (the widest job ends in column 226), on the side a big monster does not cover.
    const uint32_t f=status?at(page,60,100):at(page,238,105);
    if(near_rgb(f,k_cream,20) || near_rgb(f,k_sand,20) || near_rgb(f,k_ring,20))return t;
    if(status?!same(90,100,f) || !same(17,108,f) || !same(17,115,f):!same(232,100,f) || !same(232,116,f) || !same(190,101,f))return t;
    const int edge=status?15:240;
    t.line=at(page,edge,107);
    if(near_rgb(t.line,f,20) || !same(edge,113,t.line))return t;
    t.shown=true;t.fill=f;t.shade=at(page,status?50:200,120);
    const int dx=status?status_dx:0;
    t.level=cut(page,134+dx,99,170+dx,105,[](uint32_t v,int,int){return near_rgb(v,0x182028,4) || near_rgb(v,0x712818,4) || near_rgb(v,0x382841,4);}); // 2nd: the counter's stroke, 3rd: on the teal page
    t.job=cut(page,132+dx,105,239+dx,119,[&](uint32_t v,int,int){
        return near_rgb(v,0x182038,6) || near_rgb(v,0x184182,6) || near_rgb(v,0xcbe3db,6) || near_rgb(v,0x82a2a2,6);});
    // Letters hang together by their outline; one or two such pixels alone belong to a big monster behind them.
    drop_specks(t.job,6);
    keep_word(t.job,184+dx); // the game centres it in the bubble
    if(status){ // a status may bring its small white picture, left of its name
        const auto white=[&](int x){return near_rgb(at(page,x,110),0xfbfbeb,4) || near_rgb(at(page,x,107),0xfbfbeb,4);};
        if(white(22) && white(33))t.icon=cut(page,20,104,36,120,[&](uint32_t v,int,int y){return !near_rgb(v,f,3) && !(y>118 && (near_rgb(v,t.line,3) || near_rgb(v,t.shade,3)));});
        if(!t.icon.empty())t.job=cut(page,37,105,125,119,[&](uint32_t v,int,int){
            return near_rgb(v,0x182038,6) || near_rgb(v,0xcbe3db,6) || near_rgb(v,0x82a2a2,6);});
    }
    return t;
}
constexpr int art_y0=98,art_y1=184,number_x0=116,number_x1=140,number_y0=176,marks_y0=184;
constexpr uint32_t k_number=0xebcb79,k_teal_number=0x69bab2;
// The place of the ring's unit in the turn order, 1 = acting: the marks left of the lit one, 8 columns each.
// The page's edge hides those before the 15th.
constexpr int marks_left_max=15;
inline int marks_left(const uint32_t* s){
    int n=0;
    const auto page=[&](int x,int y){return is_ground(at(s,x,y),x,y) || is_ground(at(s,x,y),x,y,true);}; // no mark has a colour of either
    while(n<marks_left_max && !page(119-8*n,190) && !page(119-8*n,191))++n;
    return n;
}
inline bool ring_shows(const uint32_t* s,bool teal){ // the ring at full colour, at places no figure reaches
    int n=0;
    if(read_tab(s,true).shown){ // the status bubble lies over them: lower ones, left of its tail
        for(const int x:{68,71,74,77})for(const int y:{126,131,136})n+=is_ground(at(s,x,y),x,y,teal);
        return n>=9;
    }
    for(const int x:{74,78,84,88,92})for(const int y:{114,119,124})n+=is_ground(at(s,x,y),x,y,teal);
    return n>=12;
}
inline bool ring_ready(const uint32_t* s){return ring_shows(s,false) || ring_shows(s,true);}
inline bool mark_colour(uint32_t v){
    for(uint32_t c:{0x102828u,0x2059c3u,0x188abau,0x103882u,0x10baf3u,0x00e3fbu})if(near_rgb(v,c,4))return true;
    return false;
}
inline Strip read_strip(const uint32_t* s){
    Strip r;
    if(!s || !ring_ready(s))return r;
    const bool teal=!ring_shows(s,false);
    auto key=[](uint32_t v,int,int){return near_rgb(v,0x101008,4) || near_rgb(v,0x516959,4) || near_rgb(v,0xfbfbeb,4);};
    r.left=badge(s,badge_lx);r.right=badge(s,badge_rx);
    if(r.left)r.badge_l=cut(s,badge_lx,badge_y0,badge_lx+badge_w,badge_y1,key);
    if(r.right)r.badge_r=cut(s,badge_rx,badge_y0,badge_rx+badge_w,badge_y1,key);
    r.number=cut(s,number_x0,number_y0,number_x1,marks_y0,[&](uint32_t v,int,int){return near_rgb(v,teal?k_teal_number:k_number,2);});
    r.marks=cut(s,0,marks_y0,screen_w,screen_h,[](uint32_t v,int,int){return mark_colour(v);});
    r.tab=read_tab(s);r.status=read_tab(s,true);

    // What is left between the bubble and the marks once the page, the badges, the number and the bubble are gone.
    constexpr int H=art_y1-art_y0;
    r.art.assign(static_cast<size_t>(screen_w*H),0u);
    std::vector<uint32_t>& art=r.art;
    auto px=[&](int x,int y)->uint32_t&{return art[static_cast<size_t>((y-art_y0)*screen_w+x)];};
    const bool affinity=(near_rgb(at(s,20,95),0xc3a271) && near_rgb(at(s,12,99),0x8a6941)) || (teal && !is_ground(at(s,20,95),20,95,true)); // the Weak / Immune box ends in row 99
    // A blend of the bubble's fill and outline (its rounded corners and the shade along its tail).
    auto bubble=[teal](const Tab& t,uint32_t v){
        const uint32_t fill=t.fill,line=t.line;
        if(near_rgb(v,fill,4) || near_rgb(v,line,4) || near_rgb(v,t.shade,4))return true;
        if(near_rgb(fill,0xd3aaaa,4) && (near_rgb(v,0xb26969,4) || near_rgb(v,0xc38a8a,4)))return true; // the pink one's own blends
        for(int k=0;k<24;k+=8){const int a=static_cast<int>((v>>k)&255),f=static_cast<int>((fill>>k)&255),l=static_cast<int>((line>>k)&255);
            if(a<std::min(f,l)-4 || a>std::max(f,l)+4)return false;}
        // The teal page's bubble (b2f3fb, line 181828) has blends of its own; for another one there any colour between.
        if(teal)return !near_rgb(fill,0xb2f3fb,4) || near_rgb(v,0x59a2b2,4) || near_rgb(v,0x79cbdb,4) || near_rgb(v,0x382841,4);
        const int fr=static_cast<int>((fill>>16)&255)-static_cast<int>((line>>16)&255),fb=static_cast<int>(fill&255)-static_cast<int>(line&255);
        const int vr=static_cast<int>((v>>16)&255)-static_cast<int>((line>>16)&255),vb=static_cast<int>(v&255)-static_cast<int>(line&255);
        return std::abs(vr*fb-vb*fr)<3200; // the same mix in red and blue
    };
    auto in=[](const Bits& b,int x,int y){return !b.empty() && x>=b.x && x<b.x+b.w && y>=b.y && y<b.y+b.h && b.get(x-b.x,y-b.y)!=0;};
    for(int y=art_y0;y<art_y1;++y)for(int x=0;x<screen_w;++x){
        const uint32_t v=at(s,x,y);
        if(is_ground(v,x,y,teal) || (affinity && y<100))continue;
        if(in(r.badge_l,x,y) || in(r.badge_r,x,y) || in(r.number,x,y))continue;
        if(r.tab.shown && x>=bubble_x0-2 && x<bubble_x1+2 && y<bubble_y1 && (bubble(r.tab,v) || in(r.tab.level,x,y) || in(r.tab.job,x,y)))continue;
        if(r.tab.shown && y>=bubble_y1 && y<136 && x>=148 && x<174 && bubble(r.tab,v))continue;
        if(r.status.shown && x>=bubble_x0+status_dx-2 && x<bubble_x1+status_dx+2 && y<bubble_y1 && (bubble(r.status,v) || in(r.status.level,x,y) || in(r.status.job,x,y)))continue;
        if(!r.status.icon.empty() && x>=20 && x<36 && y>=103 && y<bubble_y1)continue;
        if(r.status.shown && y>=bubble_y1 && y<136 && x>=82 && x<108 && bubble(r.status,v))continue;
        px(x,y)=opaque|v;
    }
    // One pixel of a page colour inside a figure (a light spot in the hair) belongs to the figure.
    for(int y=1;y+1<H;++y)for(int x=1;x+1<screen_w;++x){
        const size_t i=static_cast<size_t>(y*screen_w+x);
        if(!art[i] && art[i-1] && art[i+1] && art[i-screen_w] && art[i+screen_w])art[i]=opaque|at(s,x,art_y0+y);
    }
    // Pieces that hang together; specks (a blended bubble corner) are dropped, everything else belongs to the
    // figure whose columns it shares.
    std::vector<int> id(art.size(),-1);
    struct Piece {int x0,x1,y0,y1,n;};
    std::vector<Piece> pieces;std::vector<int> todo;
    for(int i=0;i<static_cast<int>(art.size());++i){
        if(!art[static_cast<size_t>(i)] || id[static_cast<size_t>(i)]>=0)continue;
        const int k=static_cast<int>(pieces.size());Piece p{screen_w,-1,H,-1,0};
        todo.assign(1,i);id[static_cast<size_t>(i)]=k;
        while(!todo.empty()){
            const int c=todo.back(),x=c%screen_w,y=c/screen_w;todo.pop_back();
            p.x0=std::min(p.x0,x);p.x1=std::max(p.x1,x);p.y0=std::min(p.y0,y);p.y1=std::max(p.y1,y);++p.n;
            for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx){
                const int nx=x+dx,ny=y+dy,j=ny*screen_w+nx;
                if(nx<0 || ny<0 || nx>=screen_w || ny>=H || !art[static_cast<size_t>(j)] || id[static_cast<size_t>(j)]>=0)continue;
                id[static_cast<size_t>(j)]=k;todo.push_back(j);
            }
        }
        pieces.push_back(p);
    }
    std::vector<int> owner(pieces.size(),-1);
    std::vector<Piece> figure;
    const auto picture=[&](const Piece& p){ // the white one a status shows above a figure: it belongs to that figure
        int white=0;for(int y=p.y0;y<=p.y1;++y)for(int x=p.x0;x<=p.x1;++x)white+=near_rgb(art[static_cast<size_t>(y*screen_w+x)],0xfbfbeb,4);
        return p.x1-p.x0<=17 && p.y1-p.y0<=17 && white*5>=p.n*2;
    };
    for(size_t k=0;k<pieces.size();++k)if(pieces[k].n>=60 && !picture(pieces[k])){owner[k]=static_cast<int>(figure.size());figure.push_back(pieces[k]);}
    for(size_t k=0;k<pieces.size();++k){
        if(owner[k]>=0 || pieces[k].n<8)continue;
        if(pieces[k].x1<6 || pieces[k].x0>=screen_w-6)continue; // the first columns of a unit beyond the edge
        int best=6,who=-1; // a loose lock of hair or a floating ball: the nearest figure within a few columns
        for(size_t f=0;f<figure.size();++f){
            const int gap=std::max({0,figure[f].x0-pieces[k].x1,pieces[k].x0-figure[f].x1});
            if(gap<best){best=gap;who=static_cast<int>(f);}
        }
        owner[k]=who;
    }
    r.middle.assign(art.size(),-1);
    for(size_t i=0;i<art.size();++i)if(id[i]>=0){
        const size_t k=static_cast<size_t>(id[i]);const Piece& p=owner[k]>=0?figure[static_cast<size_t>(owner[k])]:pieces[k];
        const bool ring=p.x0<ring_column && p.x1>ring_column && p.y1<=170+12-art_y0;
        if(p.x1-p.x0<(ring?66:36))r.middle[i]=p.x0+p.x1+1;
    }
    for(size_t f=0;f<figure.size();++f){
        Unit u;Bits& b=u.px;
        int x0=screen_w,x1=-1,y0=H,y1=-1;
        for(size_t k=0;k<pieces.size();++k)if(owner[k]==static_cast<int>(f)){
            x0=std::min(x0,pieces[k].x0);x1=std::max(x1,pieces[k].x1);y0=std::min(y0,pieces[k].y0);y1=std::max(y1,pieces[k].y1);}
        b.x=x0;b.y=art_y0+y0;b.w=x1-x0+1;b.h=y1-y0+1;b.px.assign(static_cast<size_t>(b.w)*static_cast<size_t>(b.h),0u);
        for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x){
            const int i=y*screen_w+x,k=id[static_cast<size_t>(i)];
            if(k>=0 && owner[static_cast<size_t>(k)]==static_cast<int>(f))b.px[static_cast<size_t>(y-y0)*static_cast<size_t>(b.w)+static_cast<size_t>(x-x0)]=art[static_cast<size_t>(i)];
        }
        u.center=x0+x1+1;
        const auto over=[&](const Bits& o){return !o.empty() && o.x<=b.x+b.w && b.x<=o.x+o.w && o.y<=b.y+b.h && b.y<=o.y+o.h;};
        u.hidden=over(r.badge_l) || over(r.badge_r) || over(r.number);
        if(doubled(b)){u.px=halve(b);u.big=true;}
        r.units.push_back(std::move(u));
    }
    std::sort(r.units.begin(),r.units.end(),[](const Unit& a,const Unit& b){return a.center<b.center;});
    r.ok=!r.units.empty();
    return r;
}

} // namespace viewer_strip
