#ifndef IVALICE_DEV_WINDOW_AUCTION_HPP
#define IVALICE_DEV_WINDOW_AUCTION_HPP
/* Auction House page readers (v0.4.0, owner/lead 2026-12-01). The house's page is the DS upper
 * screen during the whole visit (Auction Menu, Areas, Records): title, Tokens, AREA / CHAMP and the
 * area rows on a purple ground. The window tracker uses these to follow the page while it fades and
 * to count its rows; the widescreen card that shows it is viewer_auction_house (dev_auction_house.hpp).
 * v0.4.3 (owner, Dec 12: "You must remove those not just patch over"): the v0.4.0 column (the play view
 * shrunk to 4:3 beside a column of the page's pieces: column(), layout(), bottom_src) is removed.
 *
 * The house page (upper screen, Moorabella, 966-25 captures 21150..23200):
 *   rows 0..22   title band ("Moorabella Auction House", x 72..185)
 *   rows 25..39  the Tokens bar: "Tokens" ink x 16..46 rows 27..36, the three coins with counts x 109..237 rows 26..35
 *   rows 42..55  AREA / PRIZE ink x 16..51 and CHAMP / CLAN ink x 140..180, rows 46..54; they reach into row 0's band
 *                (ink extents measured on 9 real pages, Camoa and Fluorgis, Dec 12)
 *   area rows    every 32 px from row 50 (band 28 rows), the area at the left (arrow at
 *                x 0..10 when selected), the champ at the right (x 145..225); up to 4 rows
 *                above the bottom ornament (row 174). Other houses list other areas. */
#include <algorithm>
#include <cstdint>

namespace viewer_auction {

constexpr int page_w=256;
constexpr int max_rows=4;  // area rows that fit above the page's bottom ornament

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
                                 {182,18,0x924959},{1,60,0x924959},{100,44,0x924959},{1,150,0x924959},{254,44,0x924959}};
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
} // namespace viewer_auction
#endif
