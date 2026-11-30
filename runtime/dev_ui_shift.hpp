#pragma once
/* Widescreen battle HUD: which screen-space 3D cards move to the widened edges.
 * Pure function (no melonDS types), so the grouping can be unit-tested with
 * polygon boxes measured from IVALICE_DEV_POLY_DUMP. Presentation only.
 *
 * Cards are boxes in middle-256 DS pixels (inclusive). Cards within 2 px of
 * each other form a group; a group touching only the left edge moves left,
 * only the right edge moves right, both or neither stays.
 *
 * Pass 5: full-width bars (the Action/Attack header, banners, fades) are built
 * from a wide middle slice plus thin end caps, and everything drawn inside
 * them (the "Attack" text). They are taken out first and stay where the game
 * puts them, so they no longer glue the height readout (upper left) or Back
 * (upper right) into one group touching both edges (961-27 playtest: the
 * height card jumped 43 DS px right when the header appeared, and Back stayed
 * inward against the Judge helm). */
#include <algorithm>
#include <array>
#include <climits>

namespace dev_ui {

// pointer: the battle tile pointer (set by the caller from the polygon's shape and
// texture). It is drawn at HUD depth over its tile, never joins a group and never
// moves: when it touched the height readout it was moved left with it by one side
// width (961-60 report, Pearls Move frame 10720; polygon dump on 961-72).
struct Card {int x0,y0,x1,y1;bool pointer=false;};
constexpr int max_cards=256;
constexpr int bar_core_width=192; // one polygon this wide is a bar's middle slice (cards are <= ~130)

inline bool near(const Card& p,const Card& q){
    return p.x0<=q.x1+2 && q.x0<=p.x1+2 && p.y0<=q.y1+2 && q.y0<=p.y1+2;
}

struct Result {
    std::array<int,max_cards> dx{};    // per card: -extra, 0 or +extra
    std::array<bool,max_cards> bar{};  // per card: part of a full-width bar (stays)
    std::array<int,max_cards> root{};  // per card: group id (index of its first card)
    std::array<int,max_cards> follow{}; // per bar middle slice: 1 = left end follows a card moved left, 2 = right end follows a card moved right
};

// A bar's middle slice: wide AND spanning the screen (both old edges within 8 px,
// e.g. the Attack header 6..248 and Commence) or already running past an old
// edge (objective banner 44..282). ws6: a wide dialogue box that only touches one
// edge (Wood Village tavern, 36..254) is a card, not a bar, so it moves with its
// portrait (961-81 left the box at the old edge and moved only the portrait's
// top piece, which showed as a cropped copy in the corner).
inline bool bar_core(const Card& c){
    return c.x1-c.x0+1>=bar_core_width && ((c.x0<=8 && c.x1>=247) || c.x0<0 || c.x1>255);
}
// `cards[0..n)`; `extra` = side width in DS px.
inline void plan(const Card* cards,int n,int extra,Result& r){
    n=std::min(n,max_cards);
    std::array<int,max_cards> parent{};
    auto find=[&](int k){while(parent[static_cast<size_t>(k)]!=k)k=parent[static_cast<size_t>(k)]=parent[static_cast<size_t>(parent[static_cast<size_t>(k)])];return k;};
    auto join=[&](int a,int b){const int ra=find(a),rb=find(b);if(ra!=rb)parent[static_cast<size_t>(std::max(ra,rb))]=std::min(ra,rb);};
    for(int k=0;k<n;++k){parent[static_cast<size_t>(k)]=k;r.bar[static_cast<size_t>(k)]=false;r.dx[static_cast<size_t>(k)]=0;}
    // 1. Bars: wide middle slices joined with their neighbours that lie inside
    //    the bar's rows (rows stacked into one band, caps, text on the bar).
    std::array<Card,32> band{};int bands=0;
    for(int k=0;k<n && bands<static_cast<int>(band.size());++k){
        const Card& c=cards[k];
        if(c.pointer || !bar_core(c))continue;
        bool merged=false;
        for(int b=0;b<bands && !merged;++b)if(near(band[static_cast<size_t>(b)],c)){
            Card& o=band[static_cast<size_t>(b)];
            o={std::min(o.x0,c.x0),std::min(o.y0,c.y0),std::max(o.x1,c.x1),std::max(o.y1,c.y1)};merged=true;
        }
        if(!merged)band[static_cast<size_t>(bands++)]=c;
    }
    for(int k=0;k<n;++k){
        const Card& c=cards[k];
        if(c.pointer)continue;
        for(int b=0;b<bands;++b){
            const Card& o=band[static_cast<size_t>(b)];
            if(c.y0>=o.y0 && c.y1<=o.y1 && c.x0<=o.x1+2 && o.x0<=c.x1+2){
                // Outside the band's own span only end caps on an old edge belong to it (ws6:
                // the area map preview plate beside the info strip is a card, not a cap).
                const bool inside=c.x0>=o.x0 && c.x1<=o.x1,cap=c.x0<=3 || c.x1>=252;
                if(inside || cap){r.bar[static_cast<size_t>(k)]=true;break;}
            }
            // v0.3: a tab the bar runs through (Pub quest notice, 966-73 dump frame 16900:
            // "Available" tab 0..87 x 0..14 over the header 7..247 x 7..12) belongs to the
            // bar's page; moved alone it split the notice. Overlap >= 40 px across and
            // shared rows; Back over the Attack header's end overlaps 26 px and still moves.
            const int ox=std::min(c.x1,o.x1)-std::max(c.x0,o.x0)+1;
            if(c.y0<=o.y1 && o.y0<=c.y1 && ox>=40){r.bar[static_cast<size_t>(k)]=true;break;}
        }
    }
    // 2. Everything else: groups of touching cards.
    for(int a=0;a<n;++a)if(!r.bar[static_cast<size_t>(a)])
        for(int b=a+1;b<n;++b)if(!r.bar[static_cast<size_t>(b)] && !cards[a].pointer && !cards[b].pointer && near(cards[a],cards[b]))join(a,b);
    std::array<Card,max_cards> box{};
    for(int k=0;k<n;++k)box[static_cast<size_t>(k)]={INT_MAX,INT_MAX,INT_MIN,INT_MIN};
    for(int k=0;k<n;++k){
        r.root[static_cast<size_t>(k)]=find(k);
        Card& g=box[static_cast<size_t>(r.root[static_cast<size_t>(k)])];const Card& c=cards[k];
        g={std::min(g.x0,c.x0),std::min(g.y0,c.y0),std::max(g.x1,c.x1),std::max(g.y1,c.y1)};
    }
    for(int k=0;k<n;++k){
        if(r.bar[static_cast<size_t>(k)] || cards[k].pointer)continue;
        const Card& g=box[static_cast<size_t>(r.root[static_cast<size_t>(k)])];
        const bool left=g.x0<=3,right=g.x1>=252;
        // Full width or not at an edge (cursor, preview) stays. Outward by the
        // side width: the game's own inset to the (widened) edge is kept.
        if(left!=right)r.dx[static_cast<size_t>(k)]=left?-extra:extra;
    }
    // ws6: a bar's end that touches a card moving outward follows it (area map info
    // strip beside the moved preview picture; 961-84 left a gap between them).
    for(int k=0;k<n;++k){
        r.follow[static_cast<size_t>(k)]=0;
        if(!r.bar[static_cast<size_t>(k)] || !bar_core(cards[k]))continue;
        const Card& b=cards[k];
        for(int j=0;j<n;++j){
            if(r.bar[static_cast<size_t>(j)] || !r.dx[static_cast<size_t>(j)])continue;
            const Card& c=cards[j];
            if(c.y0>b.y1+2 || b.y0>c.y1+2)continue;
            if(r.dx[static_cast<size_t>(j)]<0 && c.x1>=b.x0-3 && c.x1<=b.x0+2)r.follow[static_cast<size_t>(k)]|=1;
            if(r.dx[static_cast<size_t>(j)]>0 && c.x0<=b.x1+3 && c.x0>=b.x1-2)r.follow[static_cast<size_t>(k)]|=2;
        }
    }
}
// ws6 (2026-11-28): a bar's middle slice that already ran past an old 4:3 edge
// (so its end was never visible on the DS) would show a blunt end inside the
// 16:9 view (Larva Den objective banner: end at DS 282, view edge 298). Its end
// is pushed out by the overshoot, at most to the widened edge: continuous, so a
// sliding banner never jumps; bars ending inside the old edge (the Attack
// header) or already past the widened edge (Commence) are unchanged.
// `x1` = last covered DS column (inclusive, middle-256 coordinates). Returns the
// new last column; the left end mirrors it via bar_end_left.
inline int bar_end_right(int x1,int extra){
    if(x1<=255 || x1>=255+extra)return x1;
    return std::min(255+extra,255+2*(x1-255));
}
inline int bar_end_left(int x0,int extra){return 255-bar_end_right(255-x0,extra);}
// ---- menu frame (ws6, owner: area map "extend its parchment") ----
// The area map draws a 4:3 frame from one texture (depth ~8.3M, behind the
// screen cards): 6 px side borders on the old edges, corner pieces, and thin
// top/bottom bars between the corners (961-82 dump, frame 6299). In 16:9 the
// side and corner pieces move to the new edges and the bars are lengthened to
// meet them; the map's own parchment and base already reach the edges.
// Middle-256 coordinates, inclusive, as Card.
enum class FramePiece {none,left,right,bar};
inline FramePiece frame_piece(const Card& c){
    const int w=c.x1-c.x0+1,h=c.y1-c.y0+1;
    if(h<=8 && w>8 && c.x0<=48 && c.x1>=247)return FramePiece::bar;   // top/bottom bar between the corners
    if(c.x0==0 && w<=48)return FramePiece::left;                       // left border / corner pieces
    if(c.x1==254 && w<=8)return FramePiece::right;                     // right border / corner pieces (DS last column uncovered)
    return FramePiece::none;
}
// The frame is present when both 6 px side borders (>= 100 rows) are there.
inline bool frame_border(const Card& c,bool right){
    return c.x1-c.x0+1==6 && c.y1-c.y0+1>=100 && (right?c.x1==254:c.x0==0);
}
// Area-map parchment fill (v0.3 widescreen, Nazan Mines dump 966-71 frame 4400):
// behind the map drawing the game lays one full-height quad of a flat parchment
// colour (a 2-3 texel sliver of its texture spread over ~300 px). On maps at the
// world map's east or west edge the drawing stops at the old edge and that fill
// ends a few pixels into one strip, so the 16:9 view showed black past it and
// the width gate kept the map 4:3. Such a fill may be extended to the 16:9 edges:
// it is one colour, nothing is stretched or cropped. `texels` = horizontal
// texture span in texels. A drawing (about one texel per 2 px) never matches.
inline bool menu_fill(const Card& c,int texels,int extra){
    const int w=c.x1-c.x0+1;
    return c.y0<=0 && c.y1>=191 && c.x0<=0 && c.x1>=255 && (c.x0>-extra || c.x1<255+extra) && texels*16<=w;
}
// New x for a frame vertex at old x (vertex units: exclusive right edge).
inline int frame_vertex_x(FramePiece k,int x,int left_end,int right_end,int extra){
    switch(k){
    case FramePiece::left: return x-extra;
    case FramePiece::right: return x+extra;
    case FramePiece::bar: return x==left_end?x-extra:x==right_end?x+extra:x;
    default: return x;
    }
}
// Group box of card k's group (for the click map).
inline Card group_box(const Card* cards,int n,const Result& r,int root){
    Card g{INT_MAX,INT_MAX,INT_MIN,INT_MIN};
    for(int k=0;k<n;++k)if(!r.bar[static_cast<size_t>(k)] && r.root[static_cast<size_t>(k)]==root){
        const Card& c=cards[k];g={std::min(g.x0,c.x0),std::min(g.y0,c.y0),std::max(g.x1,c.x1),std::max(g.y1,c.y1)};
    }
    return g;
}

} // namespace dev_ui
