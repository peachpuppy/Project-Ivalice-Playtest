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
#include <cstdint>

namespace dev_ui {

// pointer: the battle tile pointer (set by the caller from the polygon's shape and
// texture). It is drawn at HUD depth over its tile, never joins a group and never
// moves: when it touched the height readout it was moved left with it by one side
// width (961-60 report, Pearls Move frame 10720; polygon dump on 961-72).
// tex: the polygon's texture identity (0 = untextured or unknown), set by the caller;
// slices of one bar share it.
struct Card {int x0,y0,x1,y1;bool pointer=false;uint32_t tex=0;};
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
// v0.4.3 (owner: "dialogue boxes sliding in overshoot their place, then settle"). A portrait
// dialogue box opens by sliding in from an edge while it widens. For the frame (or two) where its
// middle slice is >= 192 px wide and still runs past the old edge, bar_core() took it for a banner:
// it stayed at its DS place while the frames before and after moved it by the side width, so it
// jumped 43 px too far and snapped back (bazaar tutorial, v043-fixes-02 dump: 6416 box 159..298
// moved +43, 6420 box 64..288 a "bar", 6424 box 30..254 moved +44). The Klesta intro's law banner
// does the same while it slides in from the right (dump 24030: core 115..298, 184 px, a card moved
// +43; 24031: core 106..298, 193 px, a bar at its DS place: a 43 px jump mid-slide).
// Rule, decided from the previous frame (the caller remembers it): a wide slice that continues a
// card the previous frame moved (same texture identity, overlapping place) is still that card, not
// a bar. Its group's shift then changes by at most ease_step px per frame (ease_moves), so a group
// whose edge rule flips while it slides (the banner reaching its rest across both edges) glides into
// place instead of jumping. Once its shift is 0 it is not remembered and the bar rule takes over.
struct Moved {int x0=0,y0=0,x1=-1,y1=-1;uint32_t tex=0;int dx=0;};
constexpr int max_moved=64;
constexpr int ease_step=8; // DS px per frame: the side width (43) in about six frames
// The remembered card `c` continues (index into moved), or -1.
inline int continued(const Card& c,const Moved* moved,int moved_n){
    if(!c.tex || !moved)return -1;
    for(int k=0;k<moved_n;++k){
        const Moved& m=moved[k];
        if(m.tex==c.tex && c.x0<=m.x1 && m.x0<=c.x1 && c.y0<=m.y1 && m.y0<=c.y1)return k;
    }
    return -1;
}
inline bool continues_moved(const Card& c,const Moved* moved,int moved_n){return continued(c,moved,moved_n)>=0;}
// `cards[0..n)`; `extra` = side width in DS px; `moved[0..moved_n)`: the textured cards the
// previous frame moved (remember_moved), or none.
inline void plan(const Card* cards,int n,int extra,Result& r,const Moved* moved=nullptr,int moved_n=0){
    n=std::min(n,max_cards);
    std::array<int,max_cards> parent{};
    auto find=[&](int k){while(parent[static_cast<size_t>(k)]!=k)k=parent[static_cast<size_t>(k)]=parent[static_cast<size_t>(parent[static_cast<size_t>(k)])];return k;};
    auto join=[&](int a,int b){const int ra=find(a),rb=find(b);if(ra!=rb)parent[static_cast<size_t>(std::max(ra,rb))]=std::min(ra,rb);};
    for(int k=0;k<n;++k){parent[static_cast<size_t>(k)]=k;r.bar[static_cast<size_t>(k)]=false;r.dx[static_cast<size_t>(k)]=0;}
    // 1. Bars: wide middle slices joined with their neighbours that lie inside
    //    the bar's rows (rows stacked into one band, caps, text on the bar).
    std::array<Card,32> band{};std::array<uint32_t,32> band_tex{};int bands=0;
    for(int k=0;k<n && bands<static_cast<int>(band.size());++k){
        const Card& c=cards[k];
        if(c.pointer || !bar_core(c) || continues_moved(c,moved,moved_n))continue;
        bool merged=false;
        for(int b=0;b<bands && !merged;++b)if(near(band[static_cast<size_t>(b)],c)){
            Card& o=band[static_cast<size_t>(b)];
            o={std::min(o.x0,c.x0),std::min(o.y0,c.y0),std::max(o.x1,c.x1),std::max(o.y1,c.y1)};merged=true;
        }
        if(!merged){band_tex[static_cast<size_t>(bands)]=c.tex;band[static_cast<size_t>(bands++)]=c;}
    }
    // v0.4: slices that continue a bar inside its rows with the bar's own texture belong to
    // it, step by step (the intro law banner's left end: slices 28..43 and -4..27 beside
    // the core 44..282, 966-79 dump frame 20440). A different picture beside a bar (the
    // area map preview plate) has its own texture and stays a card.
    std::array<bool,max_cards> grown{};
    for(bool changed=true;changed;){
        changed=false;
        for(int k=0;k<n;++k){
            const Card& c=cards[k];
            if(grown[static_cast<size_t>(k)] || c.pointer || !c.tex || bar_core(c))continue;
            for(int b=0;b<bands;++b){
                Card& o=band[static_cast<size_t>(b)];
                if(band_tex[static_cast<size_t>(b)]!=c.tex || c.y0<o.y0 || c.y1>o.y1 || c.x0>o.x1+2 || o.x0>c.x1+2)continue;
                grown[static_cast<size_t>(k)]=true;changed=true;
                o.x0=std::min(o.x0,c.x0);o.x1=std::max(o.x1,c.x1);break;
            }
        }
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
            // bar's page; moved alone it split the notice. Overlap >= 32 px across and
            // shared rows; Back over the Attack header's end overlaps 26 px and still moves.
            // v0.4 (owner, Pearls in the Deep law banner jitter): the Judge medallion pulses
            // 39..61 px wide over the bar's left end (966-59 dumps, frames 9006-9118, every ~30
            // frames); with >= 40 its 39-px frames left the bar, joined the law box and moved
            // 43 px, so the whole composition jumped back and forth.
            const int ox=std::min(c.x1,o.x1)-std::max(c.x0,o.x0)+1;
            if(c.y0<=o.y1 && o.y0<=c.y1 && ox>=32){r.bar[static_cast<size_t>(k)]=true;break;}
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
        // v0.4 (owner backlog 2): the DS leaves its last column (255) uncovered, so a group
        // ending at 254 moved by the side width stopped one pixel short of the widened edge
        // and the scenery showed beside a dialogue box's top and bottom right corners
        // (966-80 Graszton inn, column 341). Such a group moves one pixel further; nothing
        // is stretched. The left edge has no such column.
        if(left!=right)r.dx[static_cast<size_t>(k)]=left?-extra:extra+(g.x1==254?1:0);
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
// After plan(): a group that continues cards the previous frame moved changes its shift by at most
// `step` px toward this frame's target (all its cards together); new groups take the target at once.
inline void ease_moves(const Card* cards,int n,Result& r,const Moved* moved,int moved_n,int step=ease_step){
    n=std::min(n,max_cards);
    std::array<int,max_cards> prev{};std::array<bool,max_cards> has{};
    for(int k=0;k<n;++k){
        const size_t u=static_cast<size_t>(k);
        if(r.bar[u] || cards[k].pointer)continue;
        const int m=continued(cards[k],moved,moved_n);
        const size_t g=static_cast<size_t>(r.root[u]);
        if(m>=0 && !has[g]){has[g]=true;prev[g]=moved[m].dx;}
    }
    for(int k=0;k<n;++k){
        const size_t u=static_cast<size_t>(k);
        if(r.bar[u] || cards[k].pointer)continue;
        const size_t g=static_cast<size_t>(r.root[u]);
        if(!has[g])continue;
        r.dx[u]=prev[g]+std::clamp(r.dx[u]-prev[g],-step,step);
    }
}
// v0.4.3 (owner, Dec 12: "luso portrait and hp card needs to be moved left to edge"): the Change Jobs accept card
// moves only the groups that touch the left edge (the unit's portrait and its HP card), by `amount` px (the card
// places the frame itself; 12 px puts the portrait where the Jobs card draws it). Groups on the right stay at their DS
// places: the JOBS list slides back in from the right while the Jobs card reads it there. After plan().
inline void keep_left_only(Result& r,int n,int amount){
    n=std::min(n,max_cards);
    for(int k=0;k<n;++k){
        const size_t u=static_cast<size_t>(k);
        r.dx[u]=r.dx[u]<0?-amount:0;
        r.follow[u]&=~2; // a bar's right end no longer follows a card moved right
    }
}
// The textured cards this frame moved (DS places before the move, applied shift), for the next frame.
inline int remember_moved(const Card* cards,int n,const Result& r,Moved* out){
    int m=0;
    for(int k=0;k<n && k<max_cards && m<max_moved;++k){
        const Card& c=cards[k];const size_t u=static_cast<size_t>(k);
        if(!r.bar[u] && r.dx[u] && c.tex)out[m++]={c.x0,c.y0,c.x1,c.y1,c.tex,r.dx[u]};
    }
    return m;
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
// A wide slice kept as a moving card (not a bar) still reaches the widened edge like a bar's end
// once its shift no longer carries it there: the extra px for its last column (0 = none).
inline int card_end_right(const Card& c,int dx,int extra){
    return c.x1>255?std::max(0,bar_end_right(c.x1,extra)-(c.x1+dx)):0;
}
inline int card_end_left(const Card& c,int dx,int extra){
    return c.x0<0?std::min(0,bar_end_left(c.x0,extra)-(c.x0+dx)):0;
}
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
// The area frame disappears one picture before the overworld reaches 1:1.
// Even then the flat backing spans the old screen and uses a sliver near the
// right edge of the 512-wide map texture. Coordinates u are in sixteenths.
inline bool world_map_fill(const Card& c,int32_t z,uint32_t tex,int u0,int u1,int extra){
    return z==8384000 && ((tex>>26)&7u)==3u && ((tex>>20)&7u)==6u &&
           u0==504*16 && u1>u0 && u1<=512*16 && menu_fill(c,(u1-u0+15)/16,extra);
}
// During load and skyferry travel there is no area frame. The full-width
// backing samples the last eight columns of the same texture as the map.
// Unlike world_map_fill this only identifies a scene. It moves no vertices.
struct WorldMapLayers {
    int32_t backing=0,art=0;
    uint32_t backing_palette=0,art_palette=0;
    bool paired() const {return art && backing-art==16384 && backing_palette==art_palette;}
    bool observe(const Card& c,int32_t z,uint32_t palette,int u0,int u1,int extra){
        if(extra<=0 || c.y0>0 || c.y1<191 || c.x0>0 || c.x1<255)return false;
        if((z==8384000 || z==8373760) && c.x0<=-extra && c.x1>=255+extra &&
           u0>=504*16 && u1>u0 && u1<=512*16){
            backing=z;backing_palette=palette;
        }else if((z==8367616 || z==8357376) && u1-u0>=250*16){
            art=z;art_palette=palette;
        }
        return paired();
    }
};
// New x for a frame vertex at old x (vertex units: exclusive right edge).
inline int frame_vertex_x(FramePiece k,int x,int left_end,int right_end,int extra){
    switch(k){
    case FramePiece::left: return x-extra;
    case FramePiece::right: return x+extra;
    case FramePiece::bar: return x==left_end?x-extra:x==right_end?x+extra:x;
    default: return x;
    }
}
// ---- area map badge and location panel (v0.4, owner brief 2026-11-30) ----
// Region badge: the round region picture and the region name at the top left are
// drawn at depth ~4.0-4.1M (Nazan 966-93 frame 4000, Galerria frame 6300): two
// backing discs (one already runs past the old left edge, to x -27), the picture,
// and the name's letters. In 16:9 the frame's corner moves to the new edge, so the
// badge moves with it by the same amount: corner, disc and name keep the DS's own
// proportions and only one badge is ever drawn. Map drawings and destination
// markers are at other depths (3.2-3.8M, >= 4.12M) or lower on the screen.
constexpr int32_t badge_depth_min=4000000,badge_depth_max=4100000;
// Owner (v0.4): the ring whole, 2 px inside the 16:9 edge; the region name beside it
// (gap after the ring) and below the frame's 6-px top bar (drop).
constexpr int badge_inset=2,badge_name_gap=3,badge_name_drop=4;
inline bool region_badge(const Card& c,int32_t z){
    return z>=badge_depth_min && z<badge_depth_max && c.y1<=47 && c.x0<=80;
}
// Owner, Dec 12 (Codex Dec 10 review: a dark second dial at Targ Wood): the depth window misses badge layers drawn
// a little further back on some maps (Targ Wood: the back ring layer at 4,105,728 and the dark face disc at
// 4,109,824). Any other piece at badge depth or behind that lies wholly inside the box of the badge pieces already
// found is part of the badge too, so the whole badge moves as one and nothing of it stays at the DS place. Map
// drawings start right of the badge (x 60+), so they never fit inside its box.
// Depth: badge layers only, never the map drawing (Nazan's starts at 4,120,064) or the far frame art (8.3M).
constexpr int32_t badge_layer_depth_max=4120000;
inline bool inside_badge(const Card& c,int32_t z,const Card& box){
    return z>=badge_depth_min && z<badge_layer_depth_max &&
           c.x0>=box.x0 && c.x1<=box.x1 && c.y0>=box.y0 && c.y1<=box.y1;
}
// A letter of the region name (top row, badge depth), at any x.
inline bool region_name_letter(const Card& c,int32_t z){
    return z>=badge_depth_min && z<badge_depth_max && c.y0<=1 && c.y1<=16;
}
// World map dial (owner, Dec 12: "the top left thing is cut off"). The zoomed-out world map (region overworld) keeps
// the area map's dial without its region picture, name, backing discs or frame: only the branch ring (box -2,0..39,43,
// depth 4,111,872, the area map's ring texture) and its dark face (7,15..32,40, 4,115,968), drawn a little further
// back than the area map's badge window (main PC build 50, world map dump frame 4700; nothing else on that screen lies
// between the edge cards at < 3M and the map scene at >= 7M). The ring's texture is the right part of the ornament: its
// branches end in a straight cut at its left column, which the game places 2 px past the DS screen's left edge, so on
// the DS the screen edge hides the cut. In 16:9 nothing moved these pieces (behind the edge cards, and the area map's
// badge move runs only with the area map's frame), so the cut stood 43 px inside the wider view with the map beside it.
// World map: the dial's pieces are the ones at badge depth (up to badge_layer_depth_max) in the badge's corner.
inline bool world_dial(const Card& c,int32_t z){
    return z>=badge_depth_min && z<badge_layer_depth_max && c.y1<=47 && c.x0<=80;
}
// A piece that moves with the world map dial. `letter`: a character cell (2-bit, 16-texel-wide strip). On the one frame
// the area map's frame is already gone but its region name is still drawn (build 80 first try, frame 4433: "The Rupie
// Mountaie Mountains") the name must move whole, every letter at badge depth in the top row at any x, never only
// the letters inside the dial's corner; a letter is never taken as dial art.
inline bool world_dial_piece(const Card& c,int32_t z,bool letter){
    return letter?region_name_letter(c,z):world_dial(c,z);
}
// It moves with the 16:9 edge by the whole extra width, so the window edge cuts it at the very column the DS screen
// edge does: the dial looks exactly as on the DS. (The area map's badge is placed by its ring instead, 2 px inside the
// edge, because its backing discs fill the space left of the ring; the world map has no backing, so that placement
// would show a 2-px strip of map beside the cut.)
inline int world_dial_dx(int extra){return -extra;}
// Location panel (bottom): the game draws a picture at the left (32x48), a
// parchment panel from row 137 to the bottom, and above it a separate dark strip
// with the location name centred; the description is drawn one 16x16 cell per
// character (spaces too) in rows 13 px apart. In 16:9 (owner): the picture at the
// bottom left, the name above the description right of it, no separate strip;
// the description rewraps across the wider panel at the game's own spacing; the
// panel keeps the DS height while the text fits (3 text rows: name + 2 lines; the
// picture needs that height) and grows upward one row at a time for longer text.
constexpr int panel_line_pitch=13,panel_rows_ds=3,panel_cell=16;
// The panel grows at most this many rows (its pieces are split at row panel_split; the
// rows repeated below the split are the plain parchment of the panel's middle, texture rows
// panel_plain_from .. panel_split). v0.4 next: up to 6 rows (the top then stays at DS row 59,
// under the map's top frame); before, 2 (one copy), and longer text ran off the bottom.
constexpr int panel_grow_max=6,panel_split=40,panel_plain_from=14;
// How the grown panel is drawn without stretching: the original keeps texture rows 0..split at
// the new top; copies fill the rest. `height`: the DS panel's rows (top to bottom), `grow`: the
// added rows in px. Each copy: `y` rows below the new top, texture from row `tex`, `h` rows.
// The last copy always ends with the panel's own bottom rows; the copies before it repeat the
// plain middle. Up to 26 px (2 rows) this is the single copy of v0.4.0. Returns the count.
struct PanelCopy {int y=0,tex=0,h=0;};
constexpr int panel_copies_max=4;
inline int panel_copies(int height,int grow,PanelCopy* out){
    if(grow<=0 || height<=panel_split)return 0;
    const int plain=panel_split-panel_plain_from;
    const int last_tex=grow<=plain?panel_split-grow:panel_plain_from;
    const int last_y=grow+last_tex;                       // its rows end at height+grow
    int n=0,y=panel_split;
    while(y<last_y && n<panel_copies_max-1){const int h=std::min(plain,last_y-y);out[n++]={y,panel_plain_from,h};y+=h;}
    if(y<last_y)return 0;                                 // too tall: the caller keeps the DS panel
    out[n++]={last_y,last_tex,height-last_tex};
    return n;
}
// `adv`: the glyph's advance when it ends a line (from its ink; 0 = unknown).
// `mark`: a narrow line-ending mark (ink at most 3 columns with its shadow: . ! , ' etc.); a quest title never ends with one.
struct PanelGlyph {int x=0,y=0;bool space=false;int adv=0;bool mark=false;};
// A character cell's DS origin from its box in the 16:9 picture (middle-256 x, x1 inclusive).
// The 16:9 renderer puts every edge right of the screen centre (DS x > 128) one pixel left
// of its DS place; edges at or left of 128 are exact (966-64 dumps, frame 4100, Rupie
// Mountains: all 107 panel cells, both runs). So a cell crossing the centre arrives 15 px
// wide, and a narrow letter after it ("i", "l") was hidden under its neighbour's outline
// once the panel was re-laid ("Galerria Hghroad", "without re'ent", v0.4.0 rc checks).
// DS cells are panel_cell (16) wide: a box starting at 128 is the DS 128 cell when 15 wide, else DS 129.
inline int ds_cell_left(int x0,int x1){
    return x0<128 || (x0==128 && x1-x0+1<panel_cell)?x0:x0+1;
}
// Text rows used; rows the panel grows by (x panel_line_pitch px); the separator dot
// between the location and a quest title on one line (sep: its x and its row's cell top).
struct PanelFlow {int rows=0,grow=0;bool sep=false;int sep_x=0,sep_y=0;};
constexpr int panel_sep_w=2,panel_sep_dy=7; // the separator dot's size and its row below the cell top
// `name` / `desc`: cell origins in the game's order (middle-256 coordinates). The
// game breaks lines itself; a break is kept (a title line such as "Pearls in the
// Deep") when the next word would still have fitted on the DS line. `origin_x` /
// `right_x`: the new text area (cells start at origin_x, ink stays left of right_x).
// `top`: the panel's top row on the DS. Writes the new cell origins.
template<size_t N>
inline PanelFlow flow_panel(const PanelGlyph* name,int name_n,const PanelGlyph* desc,int desc_n,int origin_x,int right_x,int top,
                            std::array<std::array<int,2>,N>& name_out,std::array<std::array<int,2>,N>& desc_out){
    PanelFlow f;
    constexpr int last_advance=5; // a glyph's advance when the next one is not on its line
    auto advance=[&](const PanelGlyph* g,int n,int i){return i+1<n && g[i+1].y==g[i].y?g[i+1].x-g[i].x:g[i].adv>0?g[i].adv:last_advance;};
    // The DS line width: the furthest any description line reaches.
    int ds_right=0;for(int i=0;i<desc_n;++i)if(!desc[i].space)ds_right=std::max(ds_right,desc[i].x+advance(desc,desc_n,i));
    // Words (runs of non-space glyphs) with a hard break before them or not.
    struct Word {int first=0,last=0;bool hard=false;};
    std::array<Word,N> words{};int wn=0;int space_adv=4;
    for(int i=0;i<desc_n;){
        if(desc[i].space){space_adv=advance(desc,desc_n,i);++i;continue;}
        int j=i;while(j+1<desc_n && !desc[j+1].space && desc[j+1].y==desc[i].y)++j;
        if(wn<static_cast<int>(N))words[static_cast<size_t>(wn++)]={i,j,false};
        i=j+1;
    }
    auto width=[&](const Word& w){return desc[w.last].x-desc[w.first].x+advance(desc,desc_n,w.last);};
    for(int k=1;k<wn;++k){
        const Word& prev=words[static_cast<size_t>(k-1)];Word& w=words[static_cast<size_t>(k)];
        if(desc[w.first].y==desc[prev.last].y)continue;
        const int end=desc[prev.last].x+advance(desc,desc_n,prev.last);
        w.hard=end+space_adv+width(w)<=ds_right; // the game broke a line that still had room
    }
    // A quest title: the game's first line, ended by a hard break (e.g. "Pearls in the
    // Deep"). It joins the location on row 0 after a separator when it fits there
    // (owner: "Larva Den · Pearls in the Deep").
    int title_words=0;
    if(name_n>0)for(int k=1;k<wn;++k){
        if(desc[words[static_cast<size_t>(k)].first].y!=desc[words[0].first].y){
            if(words[static_cast<size_t>(k)].hard && !desc[words[static_cast<size_t>(k-1)].last].mark)title_words=k;break;}
    }
    int name_end=origin_x;
    if(name_n>0)name_end=origin_x+name[name_n-1].x-name[0].x+advance(name,name_n,name_n-1);
    int title_w=0;
    if(title_words)title_w=desc[words[static_cast<size_t>(title_words-1)].last].x-desc[words[0].first].x+advance(desc,desc_n,words[static_cast<size_t>(title_words-1)].last);
    const int title_x=name_end+space_adv+panel_sep_w+space_adv;
    const bool title_on_name=title_words>0 && title_x+title_w<=right_x;
    // Place: row 0 is the name (and the title when it fits), description rows follow.
    int row=name_n>0?1:0,x=origin_x;
    if(title_on_name){row=0;x=title_x;f.sep=true;f.sep_x=name_end+space_adv;}
    for(int k=0;k<wn;++k){
        const Word& w=words[static_cast<size_t>(k)];
        const int ww=width(w);
        const bool start=x==origin_x;
        if(title_on_name && k==title_words){++row;x=origin_x;}
        else if(!start && (w.hard || x+ww>right_x)){++row;x=origin_x;}
        for(int i=w.first;i<=w.last;++i)
            if(i<static_cast<int>(N))desc_out[static_cast<size_t>(i)]={x+desc[i].x-desc[w.first].x,row};
        x+=ww+space_adv;
    }
    // Spaces: parked on their word's row at its end (they draw nothing).
    for(int i=0;i<desc_n && i<static_cast<int>(N);++i)if(desc[i].space){
        int r=row,px=x;
        for(int j=i-1;j>=0;--j)if(!desc[j].space){r=desc_out[static_cast<size_t>(j)][1];px=desc_out[static_cast<size_t>(j)][0]+advance(desc,desc_n,j);break;}
        desc_out[static_cast<size_t>(i)]={px,r};
    }
    f.rows=wn>0?row+1:(name_n>0?1:0);
    f.grow=std::min(panel_grow_max,std::max(0,f.rows-panel_rows_ds));
    const int new_top=top-f.grow*panel_line_pitch;
    auto y_of=[&](int r){return new_top+1+r*panel_line_pitch;};
    for(int i=0;i<desc_n && i<static_cast<int>(N);++i)desc_out[static_cast<size_t>(i)][1]=y_of(desc_out[static_cast<size_t>(i)][1]);
    for(int i=0;i<name_n && i<static_cast<int>(N);++i)name_out[static_cast<size_t>(i)]={origin_x+name[i].x-name[0].x,y_of(0)};
    f.sep_y=y_of(0);
    return f;
}

// ---- region overworld: 16:9 camera limit (v0.4, owner/lead 2026-11-30) ----
// The zoomed-out map is one textured quad at 1 texel per pixel whose texture column 0
// is the art's west edge (966-61 dumps, frames 5700/6560/6600). The game's camera stops
// with that edge on the old 4:3 left edge, so 16:9 showed a flat strip there. While the
// edge is inside the 16:9 view the whole map scene (map, ribbon, highlights, player,
// markers, labels) moves left by that much, at most `extra`; as the game's camera scrolls
// east the edge leaves the view and the shift falls to 0 continuously (nothing jumps).
// `art_left`: the art's west edge in middle-256 coordinates (vertex x minus u/16).
inline int overworld_shift(int art_left,int extra){
    return art_left>-extra?-std::min(extra,art_left+extra):0;
}
// The bottom ribbon is drawn in 104-px segments, each from its own texture block (rows
// start 0, 44, 104, 148; u 408..512): the block after a given one (-1 = none known).
constexpr int ribbon_block_rows[4]={0,44,104,148};
inline int ribbon_next_block(int t_start){
    for(int k=0;k+1<4;++k)if(ribbon_block_rows[k]==t_start)return ribbon_block_rows[k+1];
    return -1;
}
// Runtime-to-window group tag: a scene group (taps pass through, mapped back by dx).
constexpr int scene_group_tag=1<<16;

// Group box of card k's group (for the click map).
inline Card group_box(const Card* cards,int n,const Result& r,int root){
    Card g{INT_MAX,INT_MAX,INT_MIN,INT_MIN};
    for(int k=0;k<n;++k)if(!r.bar[static_cast<size_t>(k)] && r.root[static_cast<size_t>(k)]==root){
        const Card& c=cards[k];g={std::min(g.x0,c.x0),std::min(g.y0,c.y0),std::max(g.x1,c.x1),std::max(g.y1,c.y1)};
    }
    return g;
}

// v0.4.3 roster-only frames (owner, Dec 12: units hidden behind painted floor; off by default). The game draws its own
// Unit Info windows (JOBS list, UNIT MENU, the HP card, Help/Item List bars, the Proceed? box) as UI pieces on top of the
// roster, so a widescreen card that replaces them paints floor to hide them. Instead the frame can leave out exactly the
// pieces a card replaces: a UI piece is hidden when its box lies inside one of the replaced rectangles (middle-256
// coordinates, the DS screen's; a rectangle may run past the screen's edges) and it is not portrait art. The unit's
// portrait is drawn in 256-colour tiles (texture format 4; main PC build 67 dump 21306: palette 0x265, 32x8..32x32
// tiles), while windows, glyphs and the nameplate use formats 1-3. World geometry (units, plinths, floor) is never a UI
// piece (depth >= 3M), so it never reaches this test.
struct HideRect {int x0,y0,x1,y1;};
constexpr uint32_t texture_format_256=4;
inline bool portrait_art(uint32_t tex_param){return ((tex_param>>26)&7u)==texture_format_256;}
inline bool hide_piece(const Card& c,uint32_t tex_param,const HideRect* rects,int n){
    if(portrait_art(tex_param))return false;
    for(int i=0;i<n;++i){
        const HideRect& r=rects[i];
        if(c.x0>=r.x0 && c.x1<=r.x1 && c.y0>=r.y0 && c.y1<=r.y1)return true;
    }
    return false;
}
// QA roster-only frames: every UI piece but portrait art, the DS screen and both 16:9 margins.
constexpr HideRect every_ui_piece{-256,-256,511,447};
// v0.4.3 B + rework: the roster-only PRESENTATION while a Unit Info card is up (dev_geometry render_presentation). The
// card replaces every game window; it shows the game's own portrait and HP card at the left edge, so those stay: portrait
// art, and every piece wholly inside the HP card's place (DS -2..125 x 144..190 on the Change Jobs screen, build 67 dump
// 21306; a few pixels of margin). Everything else that is a UI piece is left out of the 16:9 picture only.
constexpr HideRect presented_hud_keep{-8,140,131,195};
// The selection crystal over the chosen unit: one 12x23 piece cut from a 16x32 texture (main PC build 67 dump, party
// roster frame 3740: DS 161-173 x 16-39, format 3), the same shape as the battle tile pointer (Card::pointer).
inline bool pointer_piece(const Card& c,uint32_t tex_param){
    return c.x1-c.x0+1==12 && c.y1-c.y0+1==23 && ((tex_param>>20)&7u)==1u && ((tex_param>>23)&7u)==2u;
}
// The game's HUD the reworked cards show at the 16:9 left edge: the portrait (256-colour art in the bottom-left) and the
// HP card (every piece wholly inside presented_hud_keep). Moved left by the side width in the presentation only.
inline bool presented_hud(const Card& c,uint32_t tex_param){
    const HideRect& k=presented_hud_keep;
    // Move the full stack of portrait tiles. Tall ears extend above the HP
    // card and can start well above row 88 (Karie on the party roster).
    if(portrait_art(tex_param) && c.x0<k.x1)return true;
    return c.x0>=k.x0 && c.x1<=k.x1 && c.y0>=k.y0 && c.y1<=k.y1;
}
inline bool presented_leave_out(const Card& c,uint32_t tex_param){
    if(portrait_art(tex_param) || pointer_piece(c,tex_param))return false;
    const HideRect& k=presented_hud_keep;
    return !(c.x0>=k.x0 && c.x1<=k.x1 && c.y0>=k.y0 && c.y1<=k.y1);
}

} // namespace dev_ui
