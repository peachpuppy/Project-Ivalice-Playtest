#ifndef IVALICE_DEV_WINDOW_AUCTION_HPP
#define IVALICE_DEV_WINDOW_AUCTION_HPP
/* Widescreen Auction House (v0.4.0, owner/lead 2026-12-01). One fixed layout for the
 * whole visit: the play view (the DS lower screen: the clerk room with the Auction Menu,
 * the Areas map, the Records page) at full window height, and beside it the house's page
 * (upper screen) re-laid as a tall column of the game's own pixels. The play view keeps
 * its size and place on every Auction House page (owner rule: nothing snaps when a menu
 * opens or closes). Values are exact by definition (they are the game's pixels, the
 * selected-area arrow included).
 *
 * The house page (upper screen, Moorabella, 966-25 captures 21150..23200):
 *   rows 0..22   title band ("Moorabella Auction House", x 72..185)
 *   rows 25..39  "Tokens" (x 10..50) and the three coin counts (x 108..240)
 *   rows 42..55  AREA (x 14..50) and CHAMP (x 140..182) labels; they reach into row 0's band
 *   area rows    every 32 px from row 50 (band 28 rows), the area at the left (arrow at
 *                x 0..10 when selected), the champ at the right (x 145..225); up to 4 rows
 *                above the bottom ornament (row 174). Other houses list other areas.
 * Bidding (in season) is not covered: no save from an auction season (post-v0.4.0). */
#include <algorithm>
#include <array>
#include <cstdint>
#include "dev_window_layout.hpp"

namespace viewer_auction {
using Rect=viewer_layout::Rect;

constexpr int page_w=256;
constexpr int col_w=144;   // column width in DS px
constexpr int max_rows=4;  // area rows that fit above the page's bottom ornament
constexpr int max_pieces=5+2*max_rows;

// A part of the upper screen and where it goes in the column (DS px, column origin).
struct Piece {Rect src;int x=0,y=0;};
struct Column {std::array<Piece,max_pieces> p{};int n=0;int h=0;};

inline uint32_t px(const uint32_t* s,int x,int y){return s[y*page_w+x]&0xffffffu;}
inline bool same(uint32_t a,uint32_t b,int tol=2){ // band 0x8a4159 vs ground 0x924959: 8 apart
    for(int k=0;k<24;k+=8){const int d=static_cast<int>((a>>k)&255u)-static_cast<int>((b>>k)&255u);if(d>tol || d<-tol)return false;}
    return true;
}
// The house page while the screens fade (no snap at the door): the game's fade scales every
// colour by one factor (966-26 capture, frame 20600: 0.30-0.33 on all eleven probes and all
// channels), so the page is recognised from its probes at a common brightness `k`, taken from
// the title band's ground (80,0). Same probes as viewer_hud::auction_page. Below k ~ 0.1 the
// page is not claimed (a nearly black screen must not count). Returns true for the full page too.
inline bool page_dim(const uint32_t* upper){
    if(!upper)return false;
    constexpr int probes[11][3]={{9,0,0x594979},{80,0,0x924959},{160,0,0xb26971},{246,0,0x594979},{44,5,0xb26971},{100,20,0x924959},
                                 {182,18,0x924959},{1,60,0x924959},{100,44,0x924959},{1,150,0x924959},{254,150,0x924959}};
    const int r0=static_cast<int>((px(upper,80,0)>>16)&255u);
    if(r0<15)return false;                 // 0x92 x 0.1
    const int k1024=r0*1024/0x92;          // brightness x1024
    if(k1024>1100)return false;            // brighter than the page: not it
    for(const auto& q:probes){
        const uint32_t got=px(upper,q[0],q[1]);
        for(int sh=0;sh<24;sh+=8){
            const int want=((q[2]>>sh)&255)*k1024/1024,have=static_cast<int>((got>>sh)&255u);
            if(have-want>9 || want-have>9)return false;
        }
    }
    return true;
}
// The page's plain ground (an empty line between the Tokens row and the labels).
inline uint32_t ground(const uint32_t* upper){return px(upper,128,42);}
// Area rows the house lists: a row's band covers its right end (x 240) at its middle row.
inline int rows(const uint32_t* upper){
    if(!upper)return 3;
    const uint32_t g=ground(upper);int n=0;
    while(n<max_rows && !same(px(upper,240,62+32*n),g))++n;
    return std::max(1,n);
}
// The column: title, Tokens, coin counts, the AREA / CHAMP labels, then each area row
// with its champ under it (indented, as the CHAMP label is).
inline Column column(int area_rows){
    Column c;int y=4;
    auto put=[&](Rect s,int x){if(c.n<max_pieces)c.p[static_cast<size_t>(c.n++)]={s,x,y};};
    put({56,0,144,23},0);y+=23+4;
    put({6,25,60,15},4);y+=15+2;
    put({104,25,136,15},4);y+=15+4;
    put({12,42,40,14},4);put({136,42,52,14},70);y+=14+4;
    const int n=std::clamp(area_rows,1,max_rows);
    for(int r=0;r<n;++r){
        put({0,55+32*r,136,25},0);y+=25;
        put({136,55+32*r,120,25},22);y+=25+6;
    }
    c.h=y-6+4;
    return c;
}
// The page's bottom border (rows 174..191: the curled ornament and the frame line), its
// middle 144 columns: pinned to the bottom of the column (owner: the column fills the full
// window height, in the page's own style; the plain ground between is the page's own).
constexpr Rect bottom_src{56,174,144,18};
// Window layout: the play view (4:3) at full height, the column beside it; the pair centred. The
// column spans the whole window height; `col_h`: its content height in DS px (the bottom border
// comes on top of it).
// v0.4.1 (owner: "we should keep it all relative"): the column's scale is a fixed share of the
// play view's (window height / 360 screen px per page px: 2x at 720, 3x at 1080 as before), not a
// whole number, so it keeps its size next to the game at every window size. `s1000` = scale x1000.
struct Layout {Rect play,col;int s1000=1000;int px(int v) const{return static_cast<int>(static_cast<int64_t>(v)*s1000/1000);}};
inline Layout layout(int w,int h,int col_h,int gap){
    Layout L;
    w=std::max(0,w);h=std::max(0,h);col_h=std::max(1,col_h);
    int play_h=h,play_w=h*4/3;
    int s=std::min(static_cast<int>(static_cast<int64_t>(play_h)*1000/360),static_cast<int>(static_cast<int64_t>(w-play_w-2*gap)*1000/col_w));
    if(s<1000){s=1000;play_w=std::max(0,w-col_w-3*gap);play_h=play_w*3/4;}
    s=std::max(1000,std::min(s,static_cast<int>(static_cast<int64_t>(h)*1000/(col_h+bottom_src.h))));
    L.s1000=s;
    const int cw=L.px(col_w),total=play_w+gap+cw,x0=std::max(0,(w-total)/2);
    L.play={x0,(h-play_h)/2,play_w,play_h};
    L.col={x0+play_w+gap,0,cw,h};
    return L;
}
} // namespace viewer_auction
#endif
