#pragma once
// v0.4.3 (owner, Dec 12: "You redesign it"): the Auction House card in widescreen.
//
// Before: the v0.4.0 column (viewer_auction::column/layout, removed): the DS lower screen shrunk to a 4:3
// play view at full window height and, beside it, a 144-px column built from pieces of the DS upper screen.
// The champ bands ran off the window's right edge (on the DS they reach the screen edge), so "Camoa Braves"
// and the highlighted "Ragnarok" looked cut, and it was the last use of the old side column.
//
// Now one 16:9 card (384 x 216, the grid of every card) for the whole visit: Auction Menu, Areas, Records.
// It is the frame the auction itself already uses (viewer_auction_bidding: the lot preview and the
// bidding), so going from the lobby to a round nothing moves:
//   - the arena: the DS lower screen at its native size at (4,19), exactly where the lot preview and the
//     bidding show theirs. The game's dialogue, Auction Menu, Entry Fee / CP boxes, the Areas map and the
//     Records page stay whole and uncovered, and stylus taps on the arena reach the game;
//   - the title band above the arena: the house's own name;
//   - the house panel at the right, drawn new in the page's own purple style: the Tokens bar with the
//     three token coins and counts, the AREA / CHAMP labels (PRIZE / CLAN after a season), then each row
//     the house lists (up to 4): the area band with its marks (crown, the Areas page's arrow) and the area
//     name (or the prize's icon and name), and under it the champ's pill (the player's own champ keeps the
//     game's orange highlight).
// Panels and bands are drawn new; the text, coins, crown, arrow and item icons are the game's own pixels,
// copied by colour (no background) from the DS upper screen at full brightness and placed in the panel.
// Every source rectangle and its place are fixed so nothing can be cut; a name longer than its place
// drops blank columns first (the Bazaar card's rule) instead of losing letters.
//
// Fades: the game fades both screens together, so the panel is read from the house page at its current brightness
// (nearest faded colour; the card's own paper and bands fade with it). When the upper screen shows something else for
// a moment, the last panel stays; on a black lower screen it goes black.
// Pure logic (no Win32/SDL): tests/dev_window_auction_test.cpp.
#include "dev_auction_bidding.hpp"
#include "dev_picture_limits.hpp"
#include "dev_window_auction.hpp"
#include <array>
#include <vector>

namespace viewer_auction_house {
using viewer_clan::Rect;
using Canvas=std::vector<uint32_t>;
using Screen=const uint32_t*;
constexpr int width=viewer_clan::width,height=viewer_clan::height;
constexpr int arena_x=4,arena_y=19;                 // = the bidding card's arena (dev_auction_bidding.hpp)
constexpr Rect title_band{6,2,253,16};
constexpr Rect panel{261,1,115,213};
// Last column any copied ink may use. The panel's gold edge is column 375 (ground to 374), the Tokens bar and the bands
// end at 373: ink stops at 371, so every piece keeps 2 px of its bar or band and 3 px of panel before the border (lead's
// check, Dec 12: the third coin count ended at 373, 1 px from the edge).
constexpr int panel_right=371;
constexpr int row_top=50,row_step=40;               // panel rows (canvas)
constexpr int page_row=55,page_step=32;             // the DS page's rows (upper screen)

// The page's palette (DS upper screen, 966-25 / run-282 / run-63 captures).
constexpr uint32_t ground=0x924959,band=0x692849,band_shadow=0x200810,bar=0x612841,champ_pill=0x8a4159,
                   own_pill=0xa24951,own_edge=0xf3a259,title_ground=0xb26971,gold=0xc38220;
inline uint32_t px(Screen s,int x,int y){return picture_limits::ds_pixel(s,x,y);}
// The page's white text (outline, fill). The Areas page draws the same text in a second palette (main PC build 53,
// route au2 frame 4190: title, Tokens and champ names were missing): 0x382018 / 0xe3dbd3.
inline bool text_ink(uint32_t p){return p==0x381818 || p==0xdbd3cb || p==0x382018 || p==0xe3dbd3;}
inline bool label_ink(uint32_t p){return p==0xf38a10 || p==0x511828;}
// Plain page colours: everything else in a mark, coin or icon area is the mark itself.
inline bool page_colour(uint32_t p){
    switch(p){
        case 0x924959:case 0x692849:case 0x612841:case 0x8a4159:case 0xa24951:case 0xf3a259:case 0xb26971:
        case 0x713849:case 0x512030:case 0x592038:case 0x793849:case 0x713049:case 0x200810:case 0x8a4949:
        case 0xd38259:case 0xe38249:case 0xb26151:case 0xcb6951:case 0x823851:case 0xa25169:case 0xaa6169:
            return true;
        default:return false;
    }
}

// The game's fade of the house page (both screens fade together at the door and between pages). Fitted on main-PC
// frames (build 53, route au2, frames 3790 vs 3800): per 6-bit channel q -> (q*k)>>4 matches 90 % of the pixels,
// the rest are one step off, so a faded page is read by nearest colour, never by exact colour. k = 16: full.
inline uint32_t fade(uint32_t rgb,int k){
    if(k>=16)return rgb&0xffffffu;
    uint32_t out=0;
    for(int sh:{0,8,16}){const uint32_t q=(((rgb>>sh)&255u)>>2)*static_cast<uint32_t>(std::max(k,0))>>4;out|=((q<<2)|(q>>4))<<sh;}
    return out;
}
inline int distance(uint32_t a,uint32_t b){
    int d=0;
    for(int sh:{0,8,16})d=std::max(d,std::abs(static_cast<int>((a>>sh)&255u)-static_cast<int>((b>>sh)&255u)));
    return d;
}
// The page's brightness 1..16, from its fixed probe colours (viewer_hud::auction_page's points); 0 = not the page.
inline int page_level(Screen upper){
    if(!upper)return 0;
    if(viewer_hud::auction_page(upper))return 16;
    if(!viewer_auction::page_dim(upper))return 0;
    constexpr int probes[11][3]={{9,0,0x594979},{80,0,0x924959},{160,0,0xb26971},{246,0,0x594979},{44,5,0xb26971},{100,20,0x924959},
                                 {182,18,0x924959},{1,60,0x924959},{100,44,0x924959},{1,150,0x924959},{254,44,0x924959}};
    int best=1,err=1<<30;
    for(int k=1;k<=16;++k){
        int e=0;for(const auto& q:probes)e+=distance(fade(static_cast<uint32_t>(q[2]),k),px(upper,q[0],q[1]));
        if(e<err){err=e;best=k;}
    }
    return best;
}
// What a pixel of the page is, at brightness k: exact colours at full brightness, the nearest faded colour otherwise.
struct Ink {
    int k=16;
    std::array<int,3> f{1024,1024,1024}; // the frame's own fade per channel (blue, green, red), x1024
    enum Kind {page,text,label,other};
    // Plain page colours and the page's ornament colours (the gold curls at the title band's ends).
    static constexpr uint32_t pages[]={0x924959,0x692849,0x612841,0x8a4159,0xa24951,0xf3a259,0xb26971,0x713849,0x512030,
                                       0x592038,0x793849,0x713049,0x200810,0x8a4949,0xd38259,0xe38249,0xb26151,0xcb6951,
                                       0x823851,0xa25169,0xaa6169,0xfbb200,0xeba210,0xc38220,0x925930,0xa27141,0x594979,
                                       0x201038,0x715971,0x9a9ab2};
    explicit Ink(int level=16):k(level){
        const uint32_t g=fade(ground,level);
        for(int c=0;c<3;++c)f[static_cast<size_t>(c)]=static_cast<int>((g>>(8*c))&255u)*1024/std::max(1,static_cast<int>((ground>>(8*c))&255u));
    }
    // The fade measured on this frame: the page's plain ground (128,42) against its full colour, per channel. The game's
    // fade falls between whole levels and differs per channel (door fade-in, frame 3801: ground 0x82414d; level 14 of
    // the (q*k)>>4 model gives 0x7c3c4c), so a single level misreads colours by up to ~10.
    static Ink at(Screen upper,int level){
        Ink ink(level);
        if(level>=16 || !upper)return ink;
        const uint32_t g=px(upper,128,42);
        for(int c=0;c<3;++c)ink.f[static_cast<size_t>(c)]=static_cast<int>((g>>(8*c))&255u)*1024/std::max(1,static_cast<int>((ground>>(8*c))&255u));
        return ink;
    }
    uint32_t expect(uint32_t rgb) const{
        uint32_t out=0;
        for(int c=0;c<3;++c){
            const int v=(static_cast<int>((rgb>>(8*c))&255u)*f[static_cast<size_t>(c)]+512)/1024;
            out|=static_cast<uint32_t>(std::clamp(v,0,255))<<(8*c);
        }
        return out;
    }
    // Tolerance for "the same colour": one 6-bit step plus the fade's spread (5 + 5 x brightness; at 3/16 the labels'
    // orange sat 5 from its expected colour, frame 3790).
    int tolerance() const{return 5+5*f[2]/1024;}
    Kind kind(uint32_t p) const{
        if(k>=16)return text_ink(p)?text:label_ink(p)?label:page_colour(p)?page:other;
        // Text and label colours first, so that a tie goes to them (frame 3790, brightness 3/16: the labels' orange and
        // the ornament gold 0xeba210 fade to the same distance; neither page colour occurs inside a label or a name).
        int best=1<<30;Kind found=other;
        auto try_=[&](uint32_t c,Kind what){const int d=distance(expect(c),p);if(d<best){best=d;found=what;}};
        for(uint32_t c:{0x381818u,0xdbd3cbu,0x382018u,0xe3dbd3u})try_(c,text);
        try_(0xf38a10,label);try_(0x511828,label);
        for(uint32_t c:pages)try_(c,page);
        return best<=tolerance()?found:other;
    }
    bool is_text(uint32_t p) const{return kind(p)==text;}
    bool is_label(uint32_t p) const{return kind(p)==label;}
    // Marks (coins, crown, arrow, item icons) have colours of their own: anything farther than 4 + 2 x brightness from
    // every page colour that occurs where marks are read (the crown / arrow slot, area names, the Tokens bar), as faded
    // on this frame. The champ pills' colours and the ornament are left out: at 3/16 the crown's 0xf38a69 fades to one
    // step from the pill edge 0xd38259 and its outline 0x200830 to the ornament's 0x201038 (frame 3790).
    static constexpr uint32_t mark_pages[]={0x924959,0x692849,0x612841,0xb26971,0x713849,0x512030,0x592038,0x793849,
                                            0x713049,0x200810,0xa25169,0xaa6169};
    bool is_mark(uint32_t p) const{
        if(k>=16)return !page_colour(p);
        const int t=4+2*f[2]/1024;
        for(uint32_t c:mark_pages)if(distance(expect(c),p)<=t)return false;
        return true;
    }
    uint32_t col(uint32_t rgb) const{return fade(rgb,k);}
};

// Columns of `src` holding ink, as offsets from src.x (in order).
template<class F> inline int ink_columns(Screen s,Rect src,F ink,std::array<bool,256>& has){
    int last=-1;
    for(int i=0;i<src.w;++i){
        has[static_cast<size_t>(i)]=false;
        for(int j=0;j<src.h;++j)if(ink(px(s,src.x+i,src.y+j))){has[static_cast<size_t>(i)]=true;last=i;break;}
    }
    return last;
}
// Copy the ink of `src` so that its column `src.x` lands at canvas x `x` (row src.y at `y`), up to
// canvas column `right`. When the ink would pass `right`, blank columns are dropped (double gaps first,
// then single ones) so no letter is lost. Returns the last canvas column written (x-1 if none).
template<class F> inline int place(Canvas& c,Screen s,Rect src,int x,int y,int right,F ink){
    std::array<bool,256> has{};
    const int last=ink_columns(s,src,ink,has);
    if(last<0)return x-1;
    int excess=std::max(0,x+last-right);
    std::array<bool,256> keep{};
    for(int i=0;i<=last;++i)keep[static_cast<size_t>(i)]=true;
    for(int pass=0;pass<2 && excess>0;++pass)
        for(int i=1;i<=last && excess>0;++i){
            if(has[static_cast<size_t>(i)] || !keep[static_cast<size_t>(i)])continue;
            if(pass==0 && has[static_cast<size_t>(i-1)])continue; // first pass: keep one blank per gap
            keep[static_cast<size_t>(i)]=false;--excess;
        }
    int out=x;
    for(int i=0;i<=last;++i){
        if(!keep[static_cast<size_t>(i)])continue;
        if(out>right || out>=width)break;
        if(out>=0)for(int j=0;j<src.h;++j){
            const int yy=y+j;if(yy<0 || yy>=height)continue;
            const uint32_t p=px(s,src.x+i,src.y+j);
            if(ink(p))c[static_cast<size_t>(yy*width+out)]=p;
        }
        ++out;
    }
    return out-1;
}
// The ink's first column in `src` (-1 if none).
template<class F> inline int first_ink(Screen s,Rect src,F ink){
    for(int i=0;i<src.w;++i)for(int j=0;j<src.h;++j)if(ink(px(s,src.x+i,src.y+j)))return src.x+i;
    return -1;
}
template<class F> inline int last_ink(Screen s,Rect src,F ink){
    for(int i=src.w-1;i>=0;--i)for(int j=0;j<src.h;++j)if(ink(px(s,src.x+i,src.y+j)))return src.x+i;
    return -1;
}

// Rows the house lists, on a faded page (viewer_auction::rows at full brightness). viewer_auction::rows reads the champ
// pill (0x8a4159), which a fade makes equal to the ground (0x924959: real frame 3790 read 1 row of 3); the area band's
// top edge above the pill (0x692849, row 50 + 32 n + 2) stays apart from the ground down to brightness 2.
inline int rows_at(Screen upper){
    const uint32_t g=px(upper,128,42);int n=0;
    // > 2: at brightness 2/16 the band (12,4,8) and the ground (16,8,8) are only 4 apart (review, Dec 12).
    while(n<viewer_auction::max_rows && distance(px(upper,240,52+32*n),g)>2)++n;
    return std::max(1,n);
}
// Where each part of the page goes (canvas), for tests and the window's diagnostics.
inline Rect area_band(int r){return {263,row_top+row_step*r,111,18};}
constexpr int bubble_x=278; // the bubble left of the area name (the name's ink starts at 280)
inline Rect champ_band(int r){return {270,row_top+row_step*r+20,104,17};}

// The card without the arena, from a full-brightness house page.
// `rows_hint`: the rows of this visit's last full-brightness page (0: none yet). A faded page keeps that count, so rows
// never pop in or out while the screens fade (owner, Dec 12: "i think we shouldn't have much snapping").
inline void paint_panel(Canvas& c,Screen upper,int level=16,int rows_hint=0){
    using viewer_clan::rounded;
    const Ink ink=Ink::at(upper,level);
    const auto text_ink=[&](uint32_t p){return ink.is_text(p);};
    const auto label_ink=[&](uint32_t p){return ink.is_label(p);};
    const auto mark_ink=[&](uint32_t p){return ink.is_mark(p);};
    const auto col=[&](uint32_t rgb){return ink.col(rgb);};
    viewer_clan::system_paper(nullptr,c);
    viewer_clan::card(c,3,1,376,214);
    if(level<16)for(auto& v:c)v=col(v); // the card fades with the game
    // Title band over the arena, the house's name where the DS centres it (DS x + 4 = arena x).
    rounded(c,title_band.x,title_band.y,title_band.w,title_band.h,4,col(gold));
    rounded(c,title_band.x+1,title_band.y+1,title_band.w-2,title_band.h-2,3,col(title_ground));
    place(c,upper,{40,1,176,16},44,2,title_band.x+title_band.w-3,text_ink);
    // The panel: the page's purple ground in a thin gold edge (the page's ornament colour).
    rounded(c,panel.x,panel.y,panel.w,panel.h,5,col(gold));
    rounded(c,panel.x+1,panel.y+1,panel.w-2,panel.h-2,4,col(ground));
    // Tokens: the dark bar with the label, then the three coins with their counts, 37 px apart (the game's 48 do not fit;
    // a coin with its 2-digit count is 33 px wide: 265..297, 302..334, 339..371).
    rounded(c,263,3,111,32,5,col(bar));
    place(c,upper,{14,25,36,13},266,4,panel_right,text_ink);
    for(int k=0;k<3;++k){
        const Rect src{100+48*k,25,46,13};
        const int x0=first_ink(upper,src,mark_ink);
        if(x0<0)continue;
        place(c,upper,{x0,src.y,src.x+src.w-x0,src.h},265+37*k,20,std::min(panel_right,265+37*k+34),mark_ink);
    }
    // AREA (or PRIZE) at the left, CHAMP (or CLAN) at the right.
    place(c,upper,{14,45,40,12},265-(first_ink(upper,{14,45,40,12},label_ink)-14),37,panel_right,label_ink);
    {
        const Rect src{136,45,68,12}; // the widest is French "CLAN DOMINANT", columns 136-197
        const int a=first_ink(upper,src,label_ink),b=last_ink(upper,src,label_ink);
        if(a>=0)place(c,upper,{a,src.y,b-a+1,src.h},panel_right-(b-a),37,panel_right,label_ink);
    }
    const int n=level>=16?viewer_auction::rows(upper):rows_hint>0?rows_hint:rows_at(upper);
    for(int r=0;r<n;++r){
        const int sy=page_row+page_step*r;
        const Rect a=area_band(r),h=champ_band(r);
        rounded(c,a.x,a.y+1,a.w,a.h,4,col(band_shadow));
        rounded(c,a.x,a.y,a.w,a.h,4,col(band));
        // The page's dark round bubble behind the name's first letter (DS: x 20..39, rows sy-4..sy+17, edge 0x592038,
        // core 0x512030), drawn new at the band's height: centred 6 px right of where the name starts, as on the DS.
        rounded(c,bubble_x,a.y+1,16,16,8,col(0x592038));
        rounded(c,bubble_x+1,a.y+2,14,14,7,col(0x512030));
        // Marks (crown; the Areas page's arrow): DS x 0..17, rows sy..sy+21. The arrow spans x 2..12, rows sy..sy+16
        // (main PC build 53 frame 4300, row 0: 55..71); the crown x 5..15, rows sy+3..sy+10.
        place(c,upper,{0,sy,18,22},262,a.y-1,277,mark_ink);
        // Area name, or a prize's icon and name: DS x 22..139 (text from 24, icons too; the champ starts at 145).
        place(c,upper,{22,sy+2,118,16},278,a.y+1,panel_right,mark_ink);
        // The player's own champ: the game draws that pill in orange (fill 0xa24951, edge 0xf3a259), read on the pill's
        // top edge (row sy+1), where no name reaches (a long name can reach x 240 at the text rows).
        // On a faded page: the nearest of the colours this spot can have, as faded on this frame (at 1/16 the orange edge
        // and the plain band are only 4 apart, so a fixed tolerance marked every row as the player's).
        const uint32_t e=px(upper,240,sy+1);
        const bool own=level>=16?e==own_edge:
            distance(e,ink.expect(own_edge))<std::min({distance(e,ink.expect(band)),distance(e,ink.expect(ground)),distance(e,ink.expect(champ_pill))});
        if(own){
            rounded(c,h.x,h.y,h.w,h.h,6,col(own_edge));
            rounded(c,h.x+1,h.y+1,h.w-2,h.h-2,5,col(own_pill));
        }else{
            rounded(c,h.x,h.y+1,h.w,h.h,6,col(band_shadow));
            rounded(c,h.x,h.y,h.w,h.h,6,col(champ_pill));
        }
        place(c,upper,{145,sy+2,111,16},272,h.y,panel_right,text_ink);
    }
}

inline bool page_structure(Screen upper){return upper && px(upper,9,0)!=px(upper,80,0);}
// The house page at 1/16 brightness, the last step of a fade before black (main PC build 55: frames 4300 and 5162, mean
// luminance 3.6/255): below page_dim's floor. Accepted only to keep a card that is already up, so it fades out to the
// end with the game instead of the game's picture showing for that one frame: every probe within 6 of its colour at
// 1/16, and the page's structure.
inline bool faint_page(Screen upper){
    if(!page_structure(upper))return false;
    constexpr int probes[11][3]={{9,0,0x594979},{80,0,0x924959},{160,0,0xb26971},{246,0,0x594979},{44,5,0xb26971},{100,20,0x924959},
                                 {182,18,0x924959},{1,60,0x924959},{100,44,0x924959},{1,150,0x924959},{254,44,0x924959}};
    for(const auto& q:probes)if(distance(fade(static_cast<uint32_t>(q[2]),1),px(upper,q[0],q[1]))>6)return false;
    return true;
}

struct Card {
    Canvas canvas;
    viewer_clan::Layout hits;
    bool visible=false;
    int level=16;        // brightness of the shown panel (16 = full, 0 = black)
    int rows=0;          // rows on the page last read
    int full_rows=0;     // rows on the last full-brightness page (kept while it fades out; 0: none since black)
    void reset(){visible=false;canvas.clear();hits.pieces.clear();level=16;rows=0;full_rows=0;}
    // Once per game frame while the window shows the Auction House. The panel is read from the house page at its
    // current brightness; while the upper screen shows something else, the last panel stays (black when the lower
    // screen is black). Nothing is shown before the page was read once.
    void update(Screen upper,Screen lower){
        if(!upper || !lower){reset();return;}
        int k=page_level(upper);
        if(k==0 && visible && full_rows>0 && faint_page(upper))k=1; // the fade's last step (see faint_page)
        if(k>0){
            if(k>=16)full_rows=viewer_auction::rows(upper);
            paint_panel(canvas,upper,k,full_rows);level=k;
            rows=k>=16?full_rows:full_rows>0?full_rows:rows_at(upper);
        }else if(canvas.empty()){visible=false;hits.pieces.clear();return;}
        else if(viewer_hud::faded_out(lower) && level!=0){
            std::fill(canvas.begin(),canvas.end(),0u);
            level=0;
            full_rows=0; // the page that comes out of the black may list another number of rows
        }
        for(int y=0;y<192;++y)std::copy_n(lower+y*256,256,canvas.begin()+(arena_y+y)*width+arena_x);
        hits.pieces.clear();
        if(level==16)hits.map({0,0,256,192},arena_x,arena_y);
        visible=true;
    }
};

// Whether the window shows the card this frame. `memory_auction`: the window's page is the Auction House (game
// memory: Auction Menu, Records, or the Areas map it opened). Between those pages the game empties its widget list
// for a few frames (main PC build 53: 4083-4111 while the Areas map fades in) and at the door the house page fades
// in before the Auction Menu exists (3786-3832); leaving the Areas map the scene word reads 0 for ~120 frames
// (4348-4470). The upper screen keeps the house page throughout. So the card also starts and stays on the house page
// itself, at any brightness, so that it fades in and out with the game instead of popping in (owner, Dec 12: "i think
// we shouldn't have much snapping"). A faint uniform screen passes the page's probes (the Klesta camera cut's brown fade
// 0x100c08 at brightness ~1/9), so the page must also show its structure: the purple corner (9,0) and the title ground
// (80,0) differ at every brightness >= 1/16 and are equal on a uniform screen. That test also ends the card on a dark
// uniform screen after leaving (review finding 4). Without game memory: the page alone (`memory_auction`).
// In a battle the colours are not asked: there is no house to visit, and a scene may have any colours. The dark start of
// Gaia's Wrath passed for a faded house page, and the card stood over the battle for two pictures.
inline bool shows(bool memory_auction,const viewer_hud::Tracker::MemoryPage& memory,Screen upper,bool card_up=false){
    if(memory_auction)return true;
    if(!memory.outside_battle)return false;
    return (page_level(upper)>0 && page_structure(upper)) || (card_up && faint_page(upper));
}

} // namespace viewer_auction_house
