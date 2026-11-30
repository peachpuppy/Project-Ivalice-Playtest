#pragma once
/* Original, portable battle HUD for the single-screen viewer (pass 2).
 * Pure functions only. Presentation only: it reads the two screens the game
 * already presented (host copies) and never reads or writes guest state, so
 * instructions, RAM, saves and screens stay identical.
 *
 * Owner-approved layout (2026-11-26 mock-ups): the battlefield fills the
 * window height; a compact turn queue sits under the game's height readout;
 * a small Judge-helm plate at the upper right opens objective / law /
 * privilege; Unit Info and item-detail pages open beside the play view.
 *
 *   +h 17.0-+                                   [helm] (B)
 *   | Adelle Antlion Luso Antlion                 objective/law panel
 *   |=^=========  stepped blue lip, gold marker   (open: J / L3 / click,
 *   |                                              and briefly at battle start)
 *   |           battlefield (DS lower screen, 4:3)
 *   | [nameplate: the game's own; inspected unit]
 *
 * Queue source (pass 2, owner-approved for now): the game's own turn-order
 * minis, keyed out of the DS upper screen's turn strip. The strip is a
 * scrollable list: the selected unit is drawn large in a ring, the next units
 * small to its right, earlier ones to its left; a position number under the
 * ring reads "01" for the acting unit, and an "L" badge appears when the
 * selection is not the acting unit. So: "01", no L badge, and the strip
 * unchanged for 3 frames (never mid-scroll) -> take a new snapshot; anything
 * else -> keep the last snapshot, so the queue keeps showing the actor while
 * another unit is inspected.
 * A later pass replaces this with values read (read-only) from game state and
 * newly drawn art.
 *
 * Page signatures and slot positions were measured on 961 captures
 * (battle-start, town-shop, the inspection replay insp3 frame 10900) and the
 * campaign captures zedlei-formation / reload-luso-unitinfo. */
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include "dev_window_layout.hpp"

namespace viewer_hud {

using viewer_layout::Rect;
using viewer_layout::screen_w;
using viewer_layout::screen_h;

enum class Page : uint8_t {other,battle,info,clan,bazaar};

// Host pixels are 0x00RRGGBB. A small tolerance absorbs colour expansion
// differences between capture paths; fades fall outside it (page "other").
inline bool close_to(uint32_t pixel,uint32_t rgb,int tolerance=10){
    for(int shift=0;shift<24;shift+=8){
        const int a=static_cast<int>((pixel>>shift)&0xffu),b=static_cast<int>((rgb>>shift)&0xffu);
        if(std::abs(a-b)>tolerance)return false;
    }
    return true;
}
inline uint32_t at(const uint32_t* screen,int x,int y){return screen[y*screen_w+x]&0xffffffu;}

inline Page classify(const uint32_t* upper){
    if(!upper)return Page::other;
    // Red objective bar over the cream law panel.
    if(close_to(at(upper,60,4),0xb23028) && close_to(at(upper,200,4),0xb23028) &&
       close_to(at(upper,128,20),0xebd38a) && close_to(at(upper,20,40),0x928241))return Page::battle;
    // Blue unit/item page (Unit Info, fitting room, shop item details).
    if(close_to(at(upper,60,4),0x0082a2) && close_to(at(upper,200,4),0x00598a) &&
       close_to(at(upper,128,20),0x002830))return Page::info;
    return Page::other;
}
// Widescreen menus (2026-11-29): the Clan Menu (main menu > Clan Info). The
// lower screen is the game's parchment page with the clan crest (2D layers
// only, so it cannot widen like the 3D scenes); the upper screen is the clan
// page (name, members, quests, talents, CP, gil, date). Both are fixed art:
// these points hold the same colour on four saves (Wood Village, Camoa,
// Tramdine, post-game) and differ on the area map, the main menu, the Unit
// Info menu, the fitting room and the town. The menu card at the left and the
// clan's own values are never probed. The area and world maps show the same
// upper page, so the lower screen is what says the Clan Menu is open.
inline bool clan_menu(const uint32_t* upper,const uint32_t* lower){
    return upper && lower &&
           close_to(at(upper,123,42),0xc3d392) && close_to(at(upper,226,21),0xd3c379) &&
           close_to(at(upper,62,21),0x189279) && close_to(at(upper,164,0),0x283830) &&
           close_to(at(lower,124,0),0xe7ae5d) && close_to(at(lower,208,0),0x9e6d34) &&
           close_to(at(lower,145,20),0xd7964d) && close_to(at(lower,187,21),0xc7863c) &&
           close_to(at(lower,254,36),0x6d3c14);
}
// Widescreen shops (v0.3, 2026-11-29): the Bazaar's recipe page. While trading
// loot, the lower screen is the trade list over the shop room and the upper
// screen shows the materials each recipe needs (three material rows with grades
// A-E over a teal background, a wheel at the lower left, a red band). The teal
// background, the wheel's dark rim and the red band hold the same colour on
// the five recipe frames of the Bazaar route (413/run-36, both list and
// item-selection states) and differ on 850 other upper screens (battle, item
// and unit pages, clan page, book, area/world maps, shop). The rows' own
// materials and grades are never probed.
inline bool bazaar_page(const uint32_t* upper){
    return upper &&
           close_to(at(upper,17,0),0x08718a) && close_to(at(upper,251,0),0x08828a) &&
           close_to(at(upper,0,13),0x08828a) && close_to(at(upper,150,19),0x08718a) &&
           close_to(at(upper,255,26),0x08828a) && close_to(at(upper,19,110),0x089a8a) &&
           close_to(at(upper,173,110),0x08828a) && close_to(at(upper,60,185),0x281828) &&
           close_to(at(upper,120,190),0xb24941) && close_to(at(upper,250,185),0xb24941);
}
// Formation: the lower screen's wide "2/6 Unit(s)" badge (left edge; `stride`
// = row width, so the widened frame can be searched where the badge moved).
inline bool deploying(const uint32_t* lower,int stride=screen_w){
    auto px=[&](int x,int y){return lower[y*stride+x]&0xffffffu;};
    return lower && close_to(px(20,6),0x142c34) && close_to(px(40,10),0x142c34) && close_to(px(60,8),0x142c34);
}
// The Weak/Immune/Absorb box (shown while aiming at or selecting a unit).
inline bool weak_box(const uint32_t* upper){
    return upper && close_to(at(upper,128,70),0xc3a271) && close_to(at(upper,128,80),0xc3a271);
}
// "L" badge left of the ring: the strip's selection is not the acting unit.
inline bool inspecting(const uint32_t* upper){
    return upper && close_to(at(upper,99,170),0xfbfbeb) && close_to(at(upper,104,171),0xfbfbeb) &&
           close_to(at(upper,108,171),0xfbfbeb);
}

// The strip's position number under the ring reads "01" when the selected
// unit is the acting one ("02".. while another unit is selected). Digits are
// drawn in 0xebcb79: a "0" at x 121..126 and a "1" as a bar at x 131..132.
inline bool first_selected(const uint32_t* upper){
    if(!upper)return false;
    constexpr uint32_t d=0xebcb79;
    for(int y=178;y<183;++y)if(!close_to(at(upper,131,y),d) || !close_to(at(upper,132,y),d))return false;
    if(!close_to(at(upper,121,179),d) || !close_to(at(upper,121,181),d) ||
       !close_to(at(upper,126,179),d) || !close_to(at(upper,126,181),d))return false;
    // Not a 2, 3, 7 ...: nothing at the bottom-left/right or top-right of the "1".
    return !close_to(at(upper,129,183),d) && !close_to(at(upper,134,183),d) && !close_to(at(upper,134,177),d);
}

// The game's hit/damage preview on the lower screen ("HIT" logo, dark band,
// yellow arrow head), measured on campaign capture seg2-rumors-adelle-preview-eye.
inline bool hit_preview(const uint32_t* lower){
    return lower && close_to(at(lower,110,120),0xe7a645,16) && close_to(at(lower,116,120),0x343434,16) &&
           close_to(at(lower,140,120),0x343434,16) && close_to(at(lower,164,120),0xd7ef45,16);
}
// The Weak / Half Damage / Immune / Absorb fields of the upper screen's box:
// label start, rows, and where the icons go. A field is shown when its icon
// area holds non-background pixels.
struct Field {int label_x,y0,y1,icon_x0,icon_x1;};
constexpr Field weak_fields[4]={
    {29,70,82,60,130},   // Weak:
    {9,84,96,60,130},    // Half Damage:
    {133,70,82,171,244}, // Immune:
    {133,84,96,171,244}, // Absorb:
};
// Source rectangle (label + icons) of a field with icons, or w==0.
inline Rect field_crop(const uint32_t* upper,const Field& f){
    int last=-1,count=0;
    for(int y=f.y0;y<f.y1;++y)for(int x=f.icon_x0;x<f.icon_x1;++x){
        const uint32_t v=at(upper,x,y);
        if(!close_to(v,0xc3a271,30)){++count;last=std::max(last,x);}
    }
    if(count<6)return {};
    const int x1=std::min(screen_w,last+3);
    return {f.label_x,f.y0,x1-f.label_x,f.y1-f.y0};
}

// Objective, Forbidden, Privilege (upper screen rows 0..63).
constexpr Rect src_header{0,0,256,64};

// ---- turn queue snapshot -------------------------------------------------
constexpr int sprite_max=64;
// A fixed crop window of the strip (not trimmed): the unit moves inside it
// exactly as in the original strip, so its own animation is preserved.
struct Sprite {
    int w=0,h=0;
    int ground=0;                 // row of the window that stands on the lip
    int ox0=0,ox1=-1,oy0=0;       // opaque extent (columns ox0..ox1, first row oy0); ox1<0 = empty
    std::array<uint32_t,sprite_max*sprite_max> px{}; // 0 = transparent, else 0xFF000000|rgb
    uint32_t get(int x,int y) const{return px[static_cast<size_t>(y)*sprite_max+x];}
    bool empty() const{return ox1<0;}
};
struct Queue {
    std::array<Sprite,4> slot{}; // [0] acting unit, then the next three
    int count=0;
    uint64_t key=0;              // hash of the strip rows the snapshot came from
};
struct Box {int x0,y0,x1,y1,ground;};
// Upper-screen windows: the ring (actor) and three slots 30 px apart, with
// the row the unit stands on (its shadow's centre line in the strip).
constexpr Box actor_box{100,114,158,178,170};
constexpr Box mini_box[3]={{164,138,194,184,178},{194,138,224,184,178},{224,138,256,184,178}};
constexpr Box badge_r{144,165,162,180};   // the strip's "R" badge (not sprite)

inline uint64_t strip_key(const uint32_t* upper){
    uint64_t h=1469598103934665603ull;
    for(int y=108;y<186;++y)for(int x=96;x<256;++x){h^=at(upper,x,y);h*=1099511628211ull;}
    return h;
}

// Colours of the strip background (cream, ring orange, ring lines), sampled
// from sprite-free areas of the same frame.
struct Palette {
    std::array<uint32_t,64> c{};int n=0;
    bool has(uint32_t v) const{for(int i=0;i<n;++i)if(c[i]==v)return true;return false;}
    void add(uint32_t v){if(n<64 && !has(v))c[n++]=v;}
};
inline Palette strip_background(const uint32_t* upper){
    Palette p;
    // Left of the ring sprite: cream and the ring's left half (same colours as
    // its right half). Nothing right of x=96 is sampled: a large actor (an
    // Antlion) reaches x=160.
    for(int y=112;y<186;++y)for(int x=0;x<96;++x)p.add(at(upper,x,y));
    return p;
}

inline void cut(const uint32_t* upper,const Palette& bg,Box b,bool actor,Sprite& s){
    std::array<uint32_t,sprite_max*sprite_max> raw{};
    std::array<bool,sprite_max*sprite_max> keyed{};
    const int w=std::min(sprite_max,b.x1-b.x0),h=std::min(sprite_max,b.y1-b.y0);
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){
        const int ux=b.x0+x,uy=b.y0+y;
        uint32_t v=at(upper,ux,uy);
        bool keep=!bg.has(v);
        if(actor){
            if(ux>=badge_r.x0 && ux<badge_r.x1 && uy>=badge_r.y0 && uy<badge_r.y1)keep=false;
            // The Lv/job speech bubble above the ring (cyan for allies, pink for
            // enemies) and its outline/tail right of the head.
            const int r=static_cast<int>(v>>16),g=static_cast<int>((v>>8)&255),bl=static_cast<int>(v&255);
            const bool cyan=g>r+30 && bl>r+30;
            const bool pink_panel=r>170 && g>110 && bl>110 && g<r-20 && bl<r-15;
            if(uy<138 && ux>=124 && (cyan || pink_panel))keep=false;
            const bool navy=std::max({r,g,bl})<0x70 && bl>r+24;
            if(uy<128 && ux>=146)keep=false;
            if(uy<136 && ux>=120 && navy)keep=false;
        }
        raw[static_cast<size_t>(y)*sprite_max+x]=keep?(0xff000000u|v):0u;
        keyed[static_cast<size_t>(y)*sprite_max+x]=!keep && bg.has(v);
    }
    // Refill one-pixel holes: a colour also used by the strip background
    // (e.g. a white hair highlight) inside the sprite.
    for(int y=1;y+1<h;++y)for(int x=1;x+1<w;++x){
        const size_t i=static_cast<size_t>(y)*sprite_max+x;
        if(keyed[i] && raw[i-1] && raw[i+1] && raw[i-sprite_max] && raw[i+sprite_max])
            raw[i]=0xff000000u|at(upper,b.x0+x,b.y0+y);
    }
    // Ground shadow: near-black pixels in the bottom rows with no colour just above.
    auto dark=[](uint32_t v){return v && ((v>>16)&255)<0x30 && ((v>>8)&255)<0x30 && (v&255)<0x30;};
    // Keep at most one dark row (the feet outline) below the last coloured row.
    int last_colour=-1;
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){const uint32_t v=raw[static_cast<size_t>(y)*sprite_max+x];if(v && !dark(v))last_colour=y;}
    for(int y=std::max(0,h-12);y<h;++y)for(int x=0;x<w;++x){
        uint32_t& v=raw[static_cast<size_t>(y)*sprite_max+x];
        if(!dark(v))continue;
        bool colour_above=false;
        for(int k=std::max(0,y-3);k<y;++k){const uint32_t a=raw[static_cast<size_t>(k)*sprite_max+x];if(a && !dark(a))colour_above=true;}
        if(!colour_above || y>last_colour+1)v=0;
    }
    // Keep the whole window (no trimming), so motion inside it is preserved.
    s=Sprite{};
    s.w=w;s.h=h;s.ground=b.ground-b.y0;s.px=raw;
    s.ox0=w;s.oy0=h;
    for(int y=0;y<h;++y)for(int x=0;x<w;++x)if(raw[static_cast<size_t>(y)*sprite_max+x]){
        s.ox0=std::min(s.ox0,x);s.ox1=std::max(s.ox1,x);s.oy0=std::min(s.oy0,y);}
    if(s.ox1<0){s.ox0=0;s.oy0=0;}
}
// Re-extract only when the strip changed. Returns true when the queue changed.
inline bool snapshot(const uint32_t* upper,Queue& q,uint64_t key){
    if(key==q.key)return false;
    const Palette bg=strip_background(upper);
    Queue n;n.key=key;
    cut(upper,bg,actor_box,true,n.slot[0]);
    if(n.slot[0].empty()){q.key=key;return false;} // no ring sprite (transition): keep the old queue
    n.count=1;
    for(const Box& b:mini_box){Sprite& s=n.slot[static_cast<size_t>(n.count)];cut(upper,bg,b,false,s);if(!s.empty() && n.count<4)++n.count;}
    q=n;
    return true;
}

// Page detection with a short hold, so one odd frame (a fade step, a flash)
// does not make things blink. Also: queue snapshot, side panel slide, and
// the law panel shown briefly when a battle page appears.
struct Tracker {
    Page page=Page::other;
    bool deploy=false;
    bool inspect=false;   // the strip shows another unit than the actor
    unsigned hold=0;      // frames left before an unmatched page is dropped
    uint64_t strip=0;     // strip hash of the previous frame
    unsigned still=0;     // frames the strip has stayed unchanged
    unsigned slide=0;     // 0..slide_frames: side panel position
    unsigned law_auto=0;  // frames left of the automatic law panel
    bool preview=false;   // the game's hit/damage preview is on the lower screen
    std::array<Rect,4> chips{}; // weakness fields with icons (source rects), w==0 if none
    uint64_t version=0;   // increments when the queue snapshot changes
    Queue queue;
    bool clan_side=false; // widescreen: the Clan Menu (and the Bazaar) bring their upper page beside the play view
    static constexpr unsigned hold_frames=12,slide_frames=6,law_frames=240;
    // `left`: the widened lower screen when the runtime moved HUD pieces (the
    // formation badge is then at its left edge), `left_stride` its width.
    void update(const uint32_t* upper,const uint32_t* lower=nullptr,const uint32_t* left=nullptr,int left_stride=screen_w){
        Page seen=classify(upper);
        if(seen==Page::other && clan_side){
            if(clan_menu(upper,lower))seen=Page::clan;
            else if(bazaar_page(upper))seen=Page::bazaar;
        }
        if(seen!=Page::other){
            if(seen==Page::battle && page!=Page::battle)law_auto=law_frames; // battle (or formation) begins
            page=seen;hold=hold_frames;
            deploy=seen==Page::battle && (deploying(lower) || (left && deploying(left,left_stride)));
            if(seen==Page::battle){
                // Snapshot only a settled strip (2 identical frames: a scroll changes every frame)
                // whose selection is the acting unit ("01", no L badge).
                const uint64_t key=strip_key(upper);
                if(key==strip)++still;else{strip=key;still=0;}
                inspect=inspecting(upper) || !first_selected(upper);
                if(!deploy && !inspect && still>=1 && snapshot(upper,queue,key))++version;
            }else inspect=false;
            preview=seen==Page::battle && hit_preview(lower) && weak_box(upper);
            for(size_t i=0;i<chips.size();++i)chips[i]=preview?field_crop(upper,weak_fields[i]):Rect{};
        }
        else if(hold>0)--hold;
        else {page=Page::other;deploy=false;inspect=false;preview=false;chips={};queue=Queue{};++version;}
        if(law_auto>0)--law_auto;
        if(page==Page::info || page==Page::clan || page==Page::bazaar){if(slide<slide_frames)++slide;}
        else slide=0;
    }
};

// ---- widescreen HUD (pass 4) ------------------------------------------------
// The game draws its battle interface (height readout, Back, Commands,
// nameplate, Config/Help bars) as screen-space 3D cards in the middle 256 DS
// pixels. While the viewer shows a widescreen battle, the runtime moves the
// pieces anchored to only the left or only the right DS edge outward by the
// side width before the 3D frame is drawn (dev_geometry_set_ui_shift), so they
// keep the game's own insets, sizes and grouping relative to the widened
// battlefield; the battlefield is drawn correctly under their old places.
// The viewer only needs the list of moved pieces, to map clicks back.
constexpr int ui_max_groups=32;
struct UiGroup {int x0=0,y0=0,x1=-1,y1=-1,dx=0;}; // middle DS px, inclusive box
struct UiLayout {
    std::array<UiGroup,ui_max_groups> g{};int n=0;
    int extra=0;                                   // side width in DS px
    bool valid=false;
};
// From the runtime's list (count x {x0,y0,x1,y1,dx}).
inline void set_groups(UiLayout& L,const int* groups,unsigned count,int wide_w){
    L.n=0;L.extra=std::max(0,(wide_w-screen_w)/2);L.valid=L.extra>0;
    for(unsigned k=0;groups && k<count && L.n<ui_max_groups;++k){
        const int* v=groups+5u*k;L.g[static_cast<size_t>(L.n++)]={v[0],v[1],v[2],v[3],v[4]};
    }
}
// ---- layout ---------------------------------------------------------------
struct QueuePlace {int x=0,y=0;}; // top-left of each sprite (screen px)
struct Plan {
    viewer_layout::Plan base;   // main (battlefield) and the I/R3 pop-up
    Rect side;                  // info side panel (w==0 when hidden)
    bool queue=false;           // draw the turn queue
    int ds=0;                   // screen px per DS px, x1000 (battlefield grid)
    int mini=1;                 // queue sprite scale (whole screen px per DS px)
    std::array<QueuePlace,4> place{};
    Rect lip;                   // stepped blue lip (DS grid)
    int lip_x=0,lip_y=0,lip_w=0; // lip in DS units relative to main
    int marker_cx=0;            // marker centre x (screen px)
    Rect queue_area;            // everything the queue covers (not a touch area)
    Rect helm;                  // Judge helm plate (click toggles the law panel)
    Rect law;                   // objective/law panel (w==0 when closed)
    Rect wide;                  // widescreen battle frame (w==0 when not wide); base.main = its middle 256 DS px
    Rect anchor;                // what the queue, helm and law panel attach to (wide frame or main)
    std::array<Rect,4> chip_src{},chip_dst{}; // weakness chips beside the damage preview
};

// Layout constants in DS units (relative to the battlefield's top-left).
constexpr int lip_row=26;      // lip top row (just under the height readout)
constexpr int helm_x=207,helm_y=0,helm_size=13; // right edge 3 DS px left of Back (x 223)

// ws6 (2026-11-28): the widened frame is shown whenever the runtime has one
// (its width gate decides: battle scenes, from the story intro on), not only on
// battle pages, so a battle never opens in 4:3 and jumps to 16:9 later. Not
// while the info page slides in, and not while I/R3 shows the top screen beside
// the play view outside a battle. The runtime moves edge-anchored 3D cards under
// the same rule (dev_window_wide_hud).
inline bool shows_wide(const Tracker& t,bool info,int wide_w){
    return wide_w>screen_w && t.slide==0 && !(info && t.page!=Page::battle);
}

inline int ds_to_px(const Plan& p,int v){return static_cast<int>(static_cast<int64_t>(v)*p.ds/1000);}

// `info` = I/R3 pop-up; `law_open` = helm toggle (J / L3 / click);
// `wide_w` = width of the widened lower screen (IVALICE_DEV_WIDE), 256 = off.
// `ui`: the HUD pieces the runtime moved (widescreen); the helm keeps a fixed
// place just left of Back's settled place, its law panel opening under it.
inline Plan plan(int w,int h,const Tracker& t,bool info,bool law_open,int wide_w=256,const UiLayout* ui=nullptr){
    Plan p;
    w=std::max(0,w);h=std::max(0,h);
    p.base=viewer_layout::plan(w,h,viewer_layout::Arrange::overlay,info);
    // Outside battles, I/R3 opens the top screen beside the play view (not over
    // it: menus keep their Back / Main Menu buttons visible and clickable).
    const bool side_info=info && t.page!=Page::battle && t.slide==0;
    if(t.slide>0 || side_info){
        // Info page (or I/R3 outside battle): the top screen beside the play view,
        // the pair centred. Panel 2x at 1280x800 (40% of the width); 1.5x on
        // windows wider than 16:10 (30%), so the play view stays large at 16:9.
        // While the game's info page is shown, I/R3 adds nothing (same screen).
        const unsigned slide=side_info?Tracker::slide_frames:t.slide;
        const int margin=std::max(0,h/50);
        const bool wide_window=static_cast<int64_t>(w)*10>static_cast<int64_t>(h)*16;
        const Rect full=viewer_layout::fit(0,0,wide_window?w*3/10:w*2/5,h-2*margin);
        const Rect play=viewer_layout::fit(0,0,std::max(0,w-full.w-3*margin),h);
        const int x0=std::max(0,(w-(play.w+margin+full.w))/2);
        const int target=x0+play.w+margin;
        const int x=w-(w-target)*static_cast<int>(slide)/static_cast<int>(Tracker::slide_frames);
        p.side={x,(h-full.h)/2,full.w,full.h};
        p.base.main={x0,play.y,play.w,play.h};
        p.base.info={};p.base.info_on_top=false;
    }
    if(shows_wide(t,info,wide_w)){
        // Widescreen battle: the whole widened frame at the native pixel scale;
        // the middle 256 DS pixels are the guest's screen (touch, preview, chips).
        p.wide=viewer_layout::fit_aspect(0,0,w,h,wide_w,screen_h);
        const int extra=(wide_w-screen_w)/2;
        p.base.main={p.wide.x+static_cast<int>(static_cast<int64_t>(p.wide.w)*extra/wide_w),p.wide.y,
                     static_cast<int>(static_cast<int64_t>(p.wide.w)*screen_w/wide_w),p.wide.h};
        if(info){p.base.info=viewer_layout::plan(w,h,viewer_layout::Arrange::overlay,true).info;p.base.info_on_top=true;}
    }
    const Rect& m=p.base.main;
    p.anchor=p.wide.w>0?p.wide:m;
    const Rect& a=p.anchor;
    p.ds=m.w>0?static_cast<int>(static_cast<int64_t>(m.w)*1000/screen_w):0;
    if(t.page!=Page::battle || m.w<=0)return p;
    // Judge helm plate (also during formation).
    p.helm={a.x+a.w-ds_to_px(p,screen_w-helm_x),a.y+ds_to_px(p,helm_y),ds_to_px(p,helm_size),ds_to_px(p,helm_size)};
    // Pass 5: a fixed place, 3 DS px left of where the game settles Back (DS x 223,
    // moved with the right edge in 16:9), never following Back's slide-in, so
    // the two stay apart and separately clickable at every step.
    (void)ui;
    if((law_open || t.law_auto>0) && !info){ // hidden while the whole top screen is shown
        const int lw=std::min(m.w-ds_to_px(p,8),static_cast<int>(static_cast<int64_t>(screen_w)*p.ds*2/5000));
        const int lh=lw*src_header.h/screen_w;
        p.law={std::min(a.x+a.w-lw-ds_to_px(p,3),p.helm.x+p.helm.w-lw),p.helm.y+p.helm.h+ds_to_px(p,2),lw,lh};
    }
    // Weakness chips: stacked upward from just right of the damage number
    // (DS x 176, bottom at row 138), at 3/4 of the battlefield scale.
    {
        int bottom=m.y+ds_to_px(p,138);
        const int cx=m.x+ds_to_px(p,176);
        for(size_t i=0;i<t.chips.size();++i){
            const Rect& src=t.chips[i];
            if(src.w<=0)continue;
            const int chip_w=static_cast<int>(static_cast<int64_t>(src.w)*p.ds*3/4000);
            const int chip_h=static_cast<int>(static_cast<int64_t>(src.h)*p.ds*3/4000);
            const int chip_x=std::min(cx,m.x+m.w-chip_w-ds_to_px(p,1));
            p.chip_src[i]=src;p.chip_dst[i]={chip_x,bottom-chip_h,chip_w,chip_h};
            bottom-=chip_h+ds_to_px(p,1);
        }
    }
    if(t.deploy || t.queue.count==0)return p;
    // Turn queue: fixed windows at a whole-pixel scale, each window's ground row
    // on the lip under the readout (the units keep their own motion inside).
    p.queue=true;
    p.mini=std::max(1,(m.h+400)/800);
    const int lip_top=a.y+ds_to_px(p,lip_row);
    int x=a.x+ds_to_px(p,1);
    int right=x,top=lip_top;
    for(int i=0;i<t.queue.count;++i){
        const Sprite& s=t.queue.slot[static_cast<size_t>(i)];
        const QueuePlace place{x,lip_top-s.ground*p.mini};
        p.place[static_cast<size_t>(i)]=place;
        if(i==0)p.marker_cx=x+(s.ox0+s.ox1+1)*p.mini/2;
        if(!s.empty()){right=x+(s.ox1+1)*p.mini;top=std::min(top,place.y+s.oy0*p.mini);}
        x+=s.w*p.mini;
    }
    // The lip ends just after the last sprite.
    const int width_ds=std::max(16,static_cast<int>(static_cast<int64_t>(right-a.x)*1000/std::max(1,p.ds))+2);
    p.lip_x=0;p.lip_y=lip_row;p.lip_w=width_ds;
    p.lip={a.x,lip_top,ds_to_px(p,width_ds+2),ds_to_px(p,4)};
    p.queue_area={a.x,top,std::max(p.lip.w,right-a.x),p.lip.y+p.lip.h-top};
    return p;
}

// A point of the widened frame (DS px, wx in 0..wide_w) -> the middle DS x the
// game should receive as a touch, or -1. A moved control answers at its new
// place; its old place (now battlefield) and the side strips are not touch areas.
//
// Pass 5: only pieces moved right (Back, Commands, Action list, Config/Help)
// are touch controls. Pieces moved left (height readout, nameplate with the
// portrait, formation badge) are display only: in 4:3 runs a tap on the
// portrait's place reaches the battlefield (aims at the unit under it), so
// their old place passes the touch through, and their new place (over the
// side strip) is not a touch area: a click on the moved portrait must not
// target the terrain the game still has under the portrait's old place.
inline int ui_touch_x(const UiLayout& L,int wx,int y){
    if(L.valid)for(int k=0;k<L.n;++k){
        const UiGroup& g=L.g[static_cast<size_t>(k)];
        const int x=wx-L.extra-g.dx;
        if(g.dx!=0 && x>=g.x0 && x<=g.x1 && y>=g.y0 && y<=g.y1)return g.dx>0?x:-1;
    }
    const int x=wx-L.extra;
    if(x<0 || x>=screen_w)return -1;
    if(L.valid)for(int k=0;k<L.n;++k){
        const UiGroup& g=L.g[static_cast<size_t>(k)];
        if(g.dx>0 && x>=g.x0 && x<=g.x1 && y>=g.y0 && y<=g.y1)return -1;
    }
    return x;
}

// Pointer -> stacked lower-screen coordinates. HUD pieces and the side panel
// are not touch areas (the upper screen never was a touch screen).
inline viewer_layout::Point to_stacked(const Plan& p,int px,int py,const UiLayout* ui=nullptr){
    if(p.side.contains(px,py) || p.queue_area.contains(px,py) || p.helm.contains(px,py) ||
       p.law.contains(px,py))return {};
    if(p.wide.w>0 && ui && ui->valid && !(p.base.info_on_top && p.base.info.contains(px,py))){
        if(!p.wide.contains(px,py))return {};
        const int wide_w=screen_w+2*ui->extra;
        const int wx=static_cast<int>(static_cast<int64_t>(px-p.wide.x)*wide_w/p.wide.w);
        const int y=static_cast<int>(static_cast<int64_t>(py-p.wide.y)*screen_h/p.wide.h);
        const int x=ui_touch_x(*ui,wx,y);
        if(x<0)return {};
        return {x,screen_h+y};
    }
    return viewer_layout::to_stacked(p.base,px,py);
}

// Pass 5 (mouse targeting): in a widescreen battle, the side strips and the
// old places of moved HUD pieces show battlefield the game cannot be touched
// on (the DS touch screen is only the middle 256 px, and the game still has
// its controls at their old places). A click there is refused rather than
// guessed (an edge clamp or a key nudge would pick a different tile than the
// one under the pointer); the viewer shows it (no-entry pointer, and the
// touch area's edges flash). True when such a refused point is under (px,py).
inline bool refused_point(const Plan& p,int px,int py,const UiLayout* ui=nullptr){
    if(p.wide.w<=0 || !p.wide.contains(px,py) || p.helm.contains(px,py))return false;
    if(p.side.contains(px,py) || p.queue_area.contains(px,py) || p.law.contains(px,py))return false; // viewer panels
    if(p.base.info_on_top && p.base.info.contains(px,py))return false;
    return to_stacked(p,px,py,ui).x<0;
}

// Short, readable hints (host text; the game's text is unchanged).
inline const wchar_t* context_hint(const Tracker& t){
    switch(t.page){
    case Page::battle:return t.deploy?L"Deploying.\n\nJ / L3 / helm:\nobjective and law\nI / R3: top screen"
                                     :L"Turn order:\nunder the height.\n\nJ / L3 / helm:\nobjective and law\nI / R3: top screen";
    case Page::info:return L"Details on the right.\nBack closes them.";
    case Page::clan:return L"Clan details on the right.\nBack closes the menu.";
    case Page::bazaar:return L"Materials needed on the right.";
    default:return L"I / R3:\nshow the top screen";
    }
}

// Newly drawn Judge helm (9 x 9 DS px) for the helm plate.
//   k outline  v plume  e light steel  s steel
constexpr const char* helm_art[9]={
    "....v....",
    "...kvk...",
    "..kesek..",
    ".keeseek.",
    ".kekkkek.",
    "kesksksek",
    "keeeseeek",
    ".ksskssk.",
    "..kkkkk..",
};
// Colours sampled from Adelle's nameplate and Lv label.
constexpr uint32_t c_outline=0x0c1c2c,c_fill=0x144d7d,c_edge=0x143445,c_high=0x2c6d9e;
constexpr uint32_t c_gold=0xf7df65,c_gold_shade=0xdfae45,c_dark=0x242c1c;
constexpr uint32_t c_plume=0x8e5dae,c_steel_light=0xd7d7df,c_steel=0xaeb6c7;

// Every newly drawn HUD piece as filled rectangles on the battlefield's DS
// grid (so its pixels match the nameplate's): lip, gold marker, helm plate.
// `f(Rect,rgb)` is called in drawing order.
template<class F> void each_fill(const Plan& p,F&& f){
    const Rect& m=p.anchor.w>0?p.anchor:p.base.main;
    auto cell=[&](int x,int y,int w,int h,uint32_t rgb){ // DS units relative to main
        const int x0=m.x+ds_to_px(p,x),y0=m.y+ds_to_px(p,y);
        const int x1=m.x+ds_to_px(p,x+w),y1=m.y+ds_to_px(p,y+h);
        if(x1>x0 && y1>y0)f(Rect{x0,y0,x1-x0,y1-y0},rgb);
    };
    if(p.queue){
        // Stepped lip: outline, one-pixel highlight, fill, outline; right end steps in.
        const int L=p.lip_w,y=p.lip_y;
        cell(0,y,L+2,1,c_outline);
        cell(0,y+1,L-1,1,c_high);cell(L-1,y+1,2,1,c_edge);
        cell(0,y+2,L-2,1,c_fill);cell(L-2,y+2,2,1,c_edge);
        cell(0,y+3,L-1,1,c_outline);
        // Gold marker inside the lip, apex under the actor's feet.
        const int cx=static_cast<int>(static_cast<int64_t>(p.marker_cx-m.x)*1000/std::max(1,p.ds));
        for(int i=0;i<3;++i){
            cell(cx-i-1,y+i,1,1,c_dark);cell(cx+i+1,y+i,1,1,c_dark);
            cell(cx-i,y+i,2*i+1,1,i<2?c_gold:c_gold_shade);
        }
    }
    if(p.helm.w>0){
        // The helm sits at the anchor's right edge (DS x 210 when not wide).
        const int hx=static_cast<int>(static_cast<int64_t>(p.helm.x-m.x)*1000/std::max(1,p.ds));
        cell(hx,helm_y,helm_size,helm_size,c_outline);
        cell(hx+1,helm_y+1,helm_size-2,1,c_high);
        cell(hx+1,helm_y+2,helm_size-2,helm_size-3,c_fill);
        for(int y=0;y<9;++y)for(int x=0;x<9;++x){
            const char ch=helm_art[y][x];
            const uint32_t c=ch=='k'?c_dark:ch=='v'?c_plume:ch=='e'?c_steel_light:ch=='s'?c_steel:0xffffffffu;
            if(c!=0xffffffffu)cell(hx+2+x,helm_y+2+y,1,1,c);
        }
    }
}

} // namespace viewer_hud
