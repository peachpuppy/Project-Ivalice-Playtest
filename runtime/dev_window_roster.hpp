#pragma once
/* Widescreen placement card: what the DS upper screen shows while units are placed before a battle, as one
 * card hung from the middle of the picture's top edge (owner, Dec 21: "Option B").
 *
 *   78                                                                321
 *   +--------------------------------------------------------------+  0
 *   | objective            | FORBIDDEN / the law with its mark     |
 *   | unit unit unit [L] UNIT [R] 06  | Lv.24 / job |  unit unit unit |
 *   |            position marks, sitting on the lower edge          |
 *   +--------------------------------------------------------------+  72
 *
 * It ends above row 73, where the game's own "Select units for the battle party." and "Proceed with these
 * party members?" boxes start, and stands between the "2/6 Unit(s)" badge and the Judge button. A unit's
 * Weak / Half Damage / Immune / Absorb box stands under the Judge button while the DS shows it.
 *
 * Pure presentation: figures and lettering come from the live upper screen (dev_window_strip.hpp), so they
 * move, change and disappear exactly when the DS's do; panels, bars and the tab are drawn here. Shared by
 * the Windows and the SDL window. Nothing on the card is a touch area (the upper screen never was one). */
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>
#include "dev_window_layout.hpp"
#include "dev_window_strip.hpp"

namespace viewer_roster {

using viewer_strip::Bits;
constexpr int grid_w=384,grid_h=216;          // the 16:9 picture in card pixels
constexpr uint32_t clear=0xff000000u;         // not drawn (as viewer_law::card_clear)
constexpr int card_x=78,card_w=244,card_h=73; // frame and shadow included
constexpr int in_x=80,in_w=239,in_h=70;       // inside the frame
constexpr unsigned slide_frames=10;           // as the Judge card (viewer_hud::law_slide_frames)

constexpr uint32_t c_shadow=0x0c1826,c_outer=0x073455,c_rim=0x55bfdb,c_fill=0x144d7d;
constexpr uint32_t c_bar=0xb23028,c_bar_edge=0x822818,c_paper=0xdbc371,c_rule=0xcbaa59,c_mark=0xf3d382,c_mark_shade=0xb29a59;
constexpr uint32_t c_box=0xc3a271,c_box_line=0x382810,c_box_shade=0x8a6941;

inline int eased(int from,int to,unsigned step,unsigned n){ // quick at first, settling into place
    if(step>=n)return to;
    const int64_t N=n,left=N-step;
    return from+static_cast<int>((to-from)*(N*N*N-left*left*left)/(N*N*N));
}

struct Canvas {
    std::vector<uint32_t> px=std::vector<uint32_t>(static_cast<size_t>(grid_w*grid_h),clear);
    int x0=0,y0=0,x1=grid_w,y1=grid_h; // clip
    int ox=0,oy=0;                     // origin
    void put(int x,int y,uint32_t c){
        x+=ox;y+=oy;
        if(x>=x0 && x<x1 && y>=y0 && y<y1)px[static_cast<size_t>(y*grid_w+x)]=c&0xffffffu;
    }
    void erase(int x,int y){x+=ox;y+=oy;if(x>=x0 && x<x1 && y>=y0 && y<y1)px[static_cast<size_t>(y*grid_w+x)]=clear;}
    void rect(int x,int y,int w,int h,uint32_t c){for(int j=0;j<h;++j)for(int i=0;i<w;++i)put(x+i,y+j,c);}
    void bits(const Bits& b,int x,int y){for(int j=0;j<b.h;++j)for(int i=0;i<b.w;++i)if(const uint32_t v=b.get(i,j))put(x+i,y+j,v);}
};

// ---- objective and law ---------------------------------------------------------
constexpr int header_h=27; // the rim under it is row 27
constexpr const char* small_mark[11]={ // the law's crossed mark for the narrow row
    ".x.......x.","xXx.....xXx",".xXx...xXx.","..xXx.xXx..","...xXxXx...","....xXx....","...xXxXx...","..xXx.xXx..",".xXx...xXx.","xXx.....xXx",".x.......x."};
struct HeaderLook {bool law=false,rows=false;int split=0,red_h=header_h,extra=0;};
inline HeaderLook header_look(const viewer_strip::Header& h){
    HeaderLook l;l.law=!h.label.empty() || !h.law.empty();
    if(!l.law)return l;
    const int block=std::max({h.mark.x+h.mark.w,h.label.x+h.label.w,h.law.x+h.law.w})-h.mark.x;
    l.split=h.objective.w+12;
    if(l.split+block+8<=in_w)return l;
    // Both do not fit side by side: two full rows, the objective above the law.
    l.rows=true;
    const int a=h.objective.h,b=std::max(h.law.h,h.label.h);
    l.extra=std::max(0,a+b+3-header_h);
    l.red_h=std::min(a+2,header_h+l.extra-b-1);
    return l;
}
inline void draw_header(Canvas& c,const viewer_strip::Header& h){
    const HeaderLook l=header_look(h);
    const int H=header_h+l.extra;
    if(!l.law){
        c.rect(0,0,in_w,H-2,c_bar);c.rect(0,H-2,in_w,2,c_bar_edge);
        c.bits(h.objective,(in_w-h.objective.w)/2,(H-2-h.objective.h)/2);
    }else if(!l.rows){
        c.rect(0,0,l.split,H-2,c_bar);c.rect(0,H-2,l.split,2,c_bar_edge);
        c.rect(l.split,0,in_w-l.split,H-2,c_paper);c.rect(l.split,H-2,in_w-l.split,2,c_rule);
        c.bits(h.objective,6,(H-2-h.objective.h)/2);
        // The law as the DS sets it: the label over it, the mark beside it.
        const int x=l.split+4-h.mark.x,y=2-h.label.y;
        c.bits(h.mark,x+h.mark.x,y+h.mark.y);c.bits(h.label,x+h.label.x,y+h.label.y);c.bits(h.law,x+h.law.x,y+h.law.y);
    }else{
        c.rect(0,0,in_w,l.red_h,c_bar);
        c.rect(0,l.red_h,in_w,H-l.red_h,c_paper);
        c.bits(h.objective,(in_w-h.objective.w)/2,1);
        const int row=H-l.red_h,w=11+4+h.label.w+5+h.law.w;
        int x=std::max(1,(in_w-w)/2);
        for(int j=0;j<11;++j)for(int i=0;i<11;++i){const char m=small_mark[j][i];
            if(m!='.')c.put(x+i,l.red_h+(row-11)/2+j,m=='X'?c_mark:c_mark_shade);}
        x+=15;c.bits(h.label,x,l.red_h+(row-h.label.h)/2);
        x+=h.label.w+5;c.bits(h.law,x,l.red_h+(row-h.law.h)/2);
    }
    c.rect(0,H,in_w,1,c_rim);
}

// ---- the strip -------------------------------------------------------------------
// Where a DS column of the strip's middle line stands on the card: three figures, the L badge, the unit in the
// ring, the R badge with the number, the tab, three figures. In between the figures move in proportion, so a
// scrolling strip scrolls here too.
constexpr int ring_x=92,foot_y=61,ds_ring=128,badge_gap=13; // badge_gap: from the unit's middle to a badge
constexpr std::array<int,9> ds_slot{-13,17,47,77,ds_ring,179,209,239,269};
// A figure reaches up to 13 columns left and 10 right of its slot (recorded, crossed swords and pom-poms included):
// so the first and the last one stand whole, with a free column to the card's edge.
constexpr std::array<int,9> card_slot{-10,14,33,52,ring_x,189,208,227,251};
inline int slot_x(int center2){ // DS column x2 -> card column x2
    for(size_t i=1;i<ds_slot.size();++i)if(center2<=2*ds_slot[i] || i+1==ds_slot.size()){
        const int a=2*ds_slot[i-1],b=2*ds_slot[i],p=2*card_slot[i-1],q=2*card_slot[i];
        const int n=(center2-a)*(q-p),d=b-a;
        return p+(n>=0?(2*n+d)/(2*d):-((-2*n+d)/(2*d)));
    }
    return 0;
}
inline int settled_slot(int center2){ // the slot a resting figure stands in, or -1
    for(size_t i=1;i+1<ds_slot.size();++i)if(std::abs(center2-2*ds_slot[i])<=(ds_slot[i]==ds_ring?28:16))return static_cast<int>(i);
    return -1;
}
constexpr int tab_x=105,tab_y=29,tab_w=71,tab_h=22;
inline void draw_tab(Canvas& c,const viewer_strip::Tab& t,int y){
    if(!t.shown)return;
    const int w=std::max(tab_w,std::max(t.level.w,t.job.w)+4);
    c.rect(tab_x+1,y,w-2,1,t.line);c.rect(tab_x+1,y+tab_h-1,w-2,1,t.line);
    c.rect(tab_x,y+1,w,tab_h-2,t.line);c.rect(tab_x+1,y+1,w-2,tab_h-2,t.fill);
    for(int i=0;i<3;++i){ // the point toward the unit in the ring
        c.rect(tab_x-i,y+8+i,i+1,5-2*i,t.fill);
        c.put(tab_x-i,y+7+i,t.line);c.put(tab_x-i,y+13-i,t.line);
    }
    c.put(tab_x-3,y+10,t.line);
    c.bits(t.level,tab_x+3,y+2);
    c.bits(t.job,tab_x+(w-t.job.w)/2,y+tab_h-1-std::max(t.job.h,12));
}
// Position marks: the lit one stays in the middle, as on the DS. Its neighbours keep their size; from the eighth
// on each gives up one empty column, so the DS's whole width of marks fits and runs out at the card's edges.
inline int mark_x(int x){
    constexpr int lit0=125,lit1=132,near_n=56; // the lit mark's columns; seven marks of 8 beside it
    const bool right=x>lit1;
    if(!right && x>=lit0)return in_w/2+x-ds_ring;
    const int i=right?x-lit1-1:lit0-1-x;
    int k=i;
    if(i>=near_n){const int f=i-near_n;if(f%8==7)return -1;k=near_n+f/8*7+f%8;}
    return right?in_w/2+lit1-ds_ring+1+k:in_w/2+lit0-ds_ring-1-k;
}
inline void draw_marks(Canvas& c,const Bits& m){
    for(int y=0;y<m.h;++y)for(int x=0;x<m.w;++x)if(const uint32_t v=m.get(x,y)){
        const int to=mark_x(m.x+x);
        if(to>=0 && to<in_w)c.put(to,in_h-viewer_strip::screen_h+m.y+y,v);
    }
}

// ---- Weak / Half Damage / Immune / Absorb ----------------------------------------
struct Affinity {
    std::array<Bits,4> label,icons;   // only the lines that name something
    bool shown=false;
    bool any() const{for(const Bits& b:icons)if(!b.empty())return true;return false;}
};
inline Affinity read_affinity(const uint32_t* s){
    using namespace viewer_strip;
    Affinity a;
    if(!s || !near_rgb(at(s,128,70),c_box) || !near_rgb(at(s,128,80),c_box) || !near_rgb(at(s,20,95),c_box))return a;
    struct Line {int x0,x1,y0,x2;}; // label columns x0..x1, icons x1..x2, 13 rows from y0 (inside the box's outline)
    constexpr Line line[4]={{11,60,70,130},{11,60,84,130},{132,170,70,246},{132,170,84,246}};
    auto ink=[](uint32_t v,int,int){return !near_rgb(v,c_box,12);};
    for(size_t i=0;i<4;++i){
        const Bits icons=cut(s,line[i].x1,line[i].y0,line[i].x2,line[i].y0+13,ink);
        if(icons.empty() || icons.w<3)continue;
        a.icons[i]=icons;a.label[i]=cut(s,line[i].x0,line[i].y0,line[i].x1,line[i].y0+13,ink);
    }
    a.shown=a.any();
    return a;
}
constexpr int box_x=322,box_y=24,box_w=62,box_in=58; // under the Judge button and Back, at the right edge; room for a line
// The icons stand beside their label, also after the longest one ("Half Damage:"); a group too wide for that
// goes under it, in as many rows as it needs.
inline bool beside(const Bits& label,const Bits& icons){return label.w+2+icons.w<=box_in;}
inline int icon_row(const Bits& k,int from){ // where the row that starts at column `from` ends: between two icons
    if(k.w-from<=box_in)return k.w;
    for(int x=from+box_in;x>from+8;--x){bool free=true;for(int y=0;y<k.h;++y)free=free && !k.get(x,y);if(free)return x;}
    return from+box_in;
}
inline int icon_rows(const Bits& k){int n=0;for(int x=0;x<k.w;x=icon_row(k,x))++n;return n;}
inline int affinity_height(const Affinity& a){
    int h=5;
    for(size_t i=0;i<4;++i)if(!a.icons[i].empty())h+=beside(a.label[i],a.icons[i])?14:12+13*icon_rows(a.icons[i]);
    return h;
}
inline void draw_affinity(Canvas& c,const Affinity& a){
    const int h=affinity_height(a);
    c.rect(1,0,box_w-2,h,c_box_line);c.rect(0,1,box_w,h-2,c_box_line);c.rect(1,1,box_w-2,h-3,c_box);c.rect(1,h-2,box_w-2,1,c_box_shade);
    int y=2;
    for(size_t i=0;i<4;++i){
        const Bits& l=a.label[i];const Bits& k=a.icons[i];
        if(k.empty())continue;
        if(beside(l,k)){c.bits(l,2,y+(13-l.h)/2);c.bits(k,2+l.w+2,y+(13-k.h)/2);y+=14;continue;}
        c.bits(l,2,y+1);y+=12;
        for(int x=0;x<k.w;y+=13){
            const int end=icon_row(k,x);
            for(int j=0;j<k.h;++j)for(int q=x;q<end;++q)if(const uint32_t v=k.get(q,j))c.put(2+q-x,y+j,v);
            x=end;
        }
    }
}

// ---- the card ---------------------------------------------------------------------
// The game's own state word (viewer_hud::battle_phase_addr): 0x0102xxxx with a zero low half while units are
// placed, its two questions included. Dialogue, the privilege menu, COMMENCE and the turns have other values.
// Without game memory (`word` 0) the "2/6 Unit(s)" badge decides.
inline bool placing(uint32_t word,bool badge){return (word>>24)==0x01u?(word&0x00ffffffu)==0x00020000u:word==0 && badge;}
// The canvas parts to copy: the card, and the box under the Judge button.
constexpr viewer_layout::Rect card_part{card_x,0,card_w,card_h},box_part{box_x,box_y,grid_w-box_x,grid_h-box_y-60};
struct Card {
    viewer_strip::Header header;
    viewer_strip::Strip strip;
    Affinity affinity;
    // The figures of the last frame at their small size, by place: the ring's unit grows and shrinks on the DS
    // and stays small here, and a figure partly covered on the DS (a badge, another figure) stays whole here.
    // fresh: how far its picture can be trusted. 2: only seen cut by the screen's edge so far; 1: seen free of it, but
    // the figure beside it may have covered or touched it; 0: the same free picture twice.
    struct Known {int center=0,speed=0;Bits px;int fresh=0;};
    std::vector<Known> known;
    bool moving=false;            // figures changed place in this frame
    int exact=0;                  // frames the ring's unit has been drawn doubled
    unsigned slide=0,side=0;      // 0..slide_frames: the card, the affinity box
    int light=256;                // the game's own fade (256 = full colour)
    Canvas canvas;

    bool visible() const{return slide>0;}
    void reset(){*this=Card{};}
    // Where the card covers a picture of w x h now: nothing under it takes a touch.
    std::array<viewer_layout::Rect,2> cover(int w,int h) const{
        const viewer_layout::Rect a=viewer_layout::fit_aspect(0,0,w,h,16,9);
        const auto at=[&](int x,int y,int cw,int ch){
            const int l=a.x+x*a.w/grid_w,t=a.y+y*a.h/grid_h;
            return viewer_layout::Rect{l,t,a.x+(x+cw)*a.w/grid_w-l,a.y+(y+ch)*a.h/grid_h-t};
        };
        std::array<viewer_layout::Rect,2> r{};
        const int shown=card_h+eased(-card_h,0,slide,slide_frames);
        if(slide>0 && shown>0)r[0]=at(card_x,0,card_w,shown);
        if(slide>0 && side>0)r[1]=at(eased(grid_w,box_x,side,slide_frames),box_y,box_w,affinity_height(affinity));
        return r;
    }
    // `upper`: the DS upper screen; `placing`: units are being placed (the game's own state);
    // `aside`: the player opened something else in this place (the Judge card).
    void update(const uint32_t* upper,bool placing,bool aside=false){
        const viewer_strip::Header h=viewer_strip::read_header(upper);
        const bool ready=placing && h.ok && viewer_strip::ring_ready(upper);
        light=256;
        if(ready){
            header=h;
            take(viewer_strip::read_strip(upper));
            const Affinity a=read_affinity(upper);
            if(a.shown)affinity=a;
            side=a.shown?std::min(side+1,slide_frames):side>0?side-1:0;
        }else if(side>0)--side;
        if(!ready && slide>0 && upper){
            // The page goes dark (Equip Units): the card goes dark with it, and is gone when it is black.
            const uint32_t v=viewer_strip::at(upper,128,20);
            const int r=static_cast<int>((v>>16)&255)*256/0xeb;
            const auto part=[&](int full){return full*r/256;};
            if(r<250 && std::abs(static_cast<int>((v>>8)&255)-part(0xd3))<=12 && std::abs(static_cast<int>(v&255)-part(0x8a))<=12){
                light=r;if(r<8){slide=0;side=0;}
                else if(!placing)--slide; // already on its way out: no part of it waits for the black screen
                if(slide>0)return;
            }
        }
        if(ready && !aside)slide=std::min(slide+1,slide_frames);
        else if(slide>0)--slide;
        if(slide==0){side=0;known.clear();exact=0;}
    }
    const Canvas& draw(){
        std::fill(canvas.px.begin(),canvas.px.end(),clear);
        if(slide==0)return canvas;
        canvas.x0=0;canvas.x1=grid_w;canvas.y0=0;canvas.y1=grid_h;
        if(side>0){
            canvas.oy=box_y+eased(-card_h-box_y,0,slide,slide_frames);
            canvas.ox=eased(grid_w,box_x,side,slide_frames);
            draw_affinity(canvas,affinity);
        }
        canvas.ox=in_x;canvas.oy=eased(-card_h,0,slide,slide_frames);
        frame();
        canvas.x0=in_x;canvas.x1=in_x+in_w; // figures that enter or leave do so at the card's edge
        draw_header(canvas,header);
        const int extra=header_look(header).extra;
        body(extra);
        canvas.x0=0;canvas.x1=grid_w;
        if(light<256)for(uint32_t& v:canvas.px)if(v!=clear)
            v=((((v>>16)&255)*static_cast<uint32_t>(light)>>8)<<16)|((((v>>8)&255)*static_cast<uint32_t>(light)>>8)<<8)|((v&255)*static_cast<uint32_t>(light)>>8);
        return canvas;
    }
private:
    static int count(const Bits& b){int n=0;for(uint32_t v:b.px)n+=v!=0;return n;}
    // The same unit, whatever its size or pose, and if only a part of it shows: its colours are the known figure's.
    // (The outline's black is left out: every figure has it.)
    static bool alike(const Bits& now,const Bits& was){
        std::vector<uint32_t> of(was.px);std::sort(of.begin(),of.end());
        int all=0,in=0;for(uint32_t v:now.px)if(v && (v&0xffffff)!=0x101008u){++all;in+=std::binary_search(of.begin(),of.end(),v);}
        return in*5>=all*4;
    }
    static Bits placed(const Bits& figure,int center,int foot){
        Bits moved=figure;
        moved.x=(center-moved.w)/2;
        moved.y=foot-moved.h;
        return moved;
    }
    void take(viewer_strip::Strip s){
        using viewer_strip::Unit;
        constexpr int foot=181; // the row under every small figure
        std::vector<Unit> out;std::vector<Known> now;
        std::vector<bool> used(known.size(),false);
        moving=false;
        bool ring_exact=false;
        for(Unit& u:s.units){
            // Which figures of the last frame are these? The nearest one, or, when two have run together on the DS,
            // every one whose expected place lies inside.
            std::vector<size_t> in;
            const int left=2*u.px.x,right=u.big?2*(u.px.x+2*u.px.w):2*(u.px.x+u.px.w);
            for(size_t k=0;k<known.size();++k){
                const int at=known[k].center+known[k].speed;
                if(!used[k] && at>=left && at<=right)in.push_back(k);
            }
            const int width=(right-left)/2;
            if(in.size()<2 && width>=34 && !u.big){
                // Too wide for one. The unit that leaves the ring runs faster than the row: its colours tell it.
                std::vector<size_t> more;
                for(size_t k=0;k<known.size();++k)
                    if(!used[k] && std::find(in.begin(),in.end(),k)==in.end() && std::abs(u.center-known[k].center)<=120 && alike(known[k].px,u.px))more.push_back(k);
                std::sort(more.begin(),more.end(),[&](size_t a,size_t b){return std::abs(u.center-known[a].center)<std::abs(u.center-known[b].center);});
                for(size_t k:more)if(in.size()<2)in.push_back(k);
                std::sort(in.begin(),in.end(),[&](size_t a,size_t b){return known[a].center<known[b].center;}); // they keep their order
            }
            if(in.size()>=2 && width>=34 && !u.big){
                for(size_t j=0;j<in.size();++j){
                    const Known& k=known[in[j]];used[in[j]]=true;
                    int c=j==0?left+k.px.w:std::min(k.center+k.speed,right-k.px.w);
                    if(j>0)c=std::max(c,now.back().center+k.px.w); // never past the one beside it: they keep the DS's order
                    Unit part;part.px=placed(k.px,c,foot);part.center=c;
                    now.push_back({c,c-k.center,k.px,k.fresh});out.push_back(std::move(part));moving=true;
                }
                continue;
            }
            int who=-1,best=33;
            for(size_t k=0;k<known.size();++k){
                const int d=std::min(std::abs(u.center-known[k].center),std::abs(u.center-known[k].center-known[k].speed));
                if(!used[k] && d<best){best=d;who=static_cast<int>(k);}
            }
            const bool in_ring=std::abs(u.center-2*ds_ring)<=28;
            if(who<0 || !alike(u.px,known[static_cast<size_t>(who)].px)){
                // Nobody near, or the nearest place was another unit's: a scroll goes a whole place in few frames, and
                // the unit that leaves the ring goes faster still. Look for its own one farther off; if there is none
                // and the DS shows it whole, take what is there.
                int near_one=-1,far_off=121; // (out of the ring one goes 40 columns in a frame)
                for(size_t k=0;k<known.size();++k){
                    const int d=std::min(std::abs(u.center-known[k].center),std::abs(u.center-known[k].center-known[k].speed));
                    if(!used[k] && d<far_off && alike(u.px,known[k].px)){far_off=d;near_one=static_cast<int>(k);}
                }
                if(near_one>=0)who=near_one;
                else if(!in_ring && !u.hidden && u.px.x>0 && u.px.x+u.px.w<viewer_strip::screen_w)who=-1;
            }
            const bool cut_off=u.px.x==0 || u.px.x+u.px.w>=viewer_strip::screen_w;
            if(who<0){ // new on the strip (or the first frame seen)
                if(u.big){ring_exact|=in_ring;now.push_back({u.center,0,u.px,cut_off?2:0});out.push_back(std::move(u));}
                else if(u.px.h<=(in_ring?36:46)){now.push_back({u.center,0,u.px,cut_off?2:1});out.push_back(std::move(u));}
                continue; // a half-grown figure never seen small: not drawn
            }
            const Known& k=known[static_cast<size_t>(who)];used[static_cast<size_t>(who)]=true;
            const int shift=u.center-k.center;
            const int n=count(u.px),was=count(k.px);
            const bool whole=n*10>=was*9 && n*10<=was*11 && u.px.h<=k.px.h+3;
            bool keep_new;
            if(u.big){ring_exact=true;keep_new=exact>=1;} // a frame of standing at full size first
            else keep_new=(whole && !(u.hidden && in_ring)) || (cut_off && n>was) || (!in_ring && !u.hidden && !cut_off && u.px.h<=k.px.h+3 && std::abs(shift)<=2);
            // A new one is whole as soon as it stands free, not only when it rests.
            int fresh=k.fresh;
            if(fresh && !cut_off && !u.big && !u.hidden && width<34 && u.px.h<=(fresh==1?k.px.h+3:in_ring?36:46)){keep_new=true;fresh=fresh==1 && whole?0:1;}
            else if(cut_off && keep_new)fresh=2;
            if(std::abs(shift)>5)moving=true;
            if(keep_new){now.push_back({u.center,std::abs(shift)>5?shift:0,u.px,fresh});out.push_back(std::move(u));}
            else{
                Unit v;v.px=placed(k.px,u.center,foot);v.center=u.center;
                if(cut_off && u.px.x==0){v.center=2*(u.px.x+u.px.w)-k.px.w;v.px=placed(k.px,v.center,foot);}
                else if(cut_off){v.center=2*u.px.x+k.px.w;v.px=placed(k.px,v.center,foot);}
                else if(width>=34 && fresh<2 && k.px.w+8<=width && u.px.h<=k.px.h+3){ // run together with one not seen before, not the big one leaving the ring: at its own place
                    v.center=std::clamp(k.center+k.speed,left+k.px.w,right-k.px.w);v.px=placed(k.px,v.center,foot);}
                now.push_back({v.center,std::abs(shift)>5?shift:0,k.px,fresh});out.push_back(std::move(v));
            }
        }
        exact=ring_exact?exact+1:0;
        s.units=std::move(out);known=std::move(now);strip=std::move(s);
    }
    void frame(){
        Canvas& c=canvas;
        c.rect(-1,0,in_w+3,in_h+3,c_shadow);
        c.rect(-2,0,in_w+3,in_h+2,c_outer);
        c.rect(-1,0,in_w+2,in_h+1,c_rim);
        c.rect(0,0,in_w,in_h,c_fill);
        c.erase(-2,in_h+1);c.erase(-1,in_h+2);c.erase(-2,in_h+2);c.erase(in_w+1,in_h+2); // rounded lower corners
    }
    void body(int extra){
        Canvas& c=canvas;
        const bool resting=!moving;
        for(int i=0;i<5;++i){ // the lit floor under the unit in the ring
            constexpr int half[5]={7,11,12,11,7};
            constexpr uint32_t tone[5]={0xfbe300,0xeba210,0xeba210,0xeba210,0xeb8a00};
            c.rect(ring_x-half[i],foot_y-3+i,2*half[i]+1,1,tone[i]);
        }
        draw_marks(c,strip.marks);
        // Figures on their way pass behind the name and the number, so both stay readable; the ring's is in front.
        // One that comes into the ring from the right, or leaves it that way, is behind them until it stands in it.
        figures(resting,false);
        draw_tab(c,strip.tab,tab_y+extra);
        c.bits(strip.number,ring_x+badge_gap+18,foot_y-8);
        figures(resting,true);
        c.bits(strip.badge_l,ring_x-badge_gap-viewer_strip::badge_w,foot_y-10);
        c.bits(strip.badge_r,ring_x+badge_gap,foot_y-10);
    }
    void figures(bool resting,bool ring){
        for(const viewer_strip::Unit& u:strip.units){
            if((std::abs(u.center-2*ds_ring)<=28 && (resting || u.center<=2*ds_ring+4))!=ring)continue;
            const Bits& b=u.px;
            // Resting: each figure keeps its own place in its slot, so its breathing does not move it.
            const int slot=resting?settled_slot(u.center):-1;
            int x;
            if(slot>=0){
                const int ds=ds_slot[static_cast<size_t>(slot)],to=card_slot[static_cast<size_t>(slot)];
                x=u.big?to+(b.x-ds)/2:to+b.x-ds;
                // One that stands and is wider than any seen: whole all the same, clear of the edges, the L badge and the name.
                if(!ring && std::abs(u.center-2*ds)<=6 && b.x>0 && b.x+b.w<viewer_strip::screen_w){
                    const int from=slot<4?1:tab_x+tab_w,end=slot<4?ring_x-badge_gap-viewer_strip::badge_w:in_w-1;
                    x=std::max(from,std::min(x,end-b.w));
                }
            }else x=(slot_x(u.center)-b.w)/2;
            const int y=u.big?foot_y-b.h+1+(b.y+2*b.h-174)/2:foot_y+b.y-180;
            canvas.bits(b,x,y);
        }
    }
};

} // namespace viewer_roster
