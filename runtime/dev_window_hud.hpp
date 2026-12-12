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
#include <optional>
#include "dev_window_layout.hpp"
#include "dev_window_auction.hpp"

namespace viewer_hud {

using viewer_layout::Rect;
using viewer_layout::screen_w;
using viewer_layout::screen_h;

enum class Page : uint8_t {other,battle,info,clan,bazaar,auction};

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
inline bool clan_upper(const uint32_t* upper){
    return upper && close_to(at(upper,123,42),0xc3d392) && close_to(at(upper,226,21),0xd3c379) &&
           close_to(at(upper,62,21),0x189279) && close_to(at(upper,164,0),0x283830);
}
inline bool clan_menu(const uint32_t* upper,const uint32_t* lower){
    return clan_upper(upper) && lower &&
           close_to(at(lower,124,0),0xe7ae5d) && close_to(at(lower,208,0),0x9e6d34) &&
           close_to(at(lower,145,20),0xd7964d) && close_to(at(lower,187,21),0xc7863c) &&
           close_to(at(lower,254,36),0x6d3c14);
}
// A screen faded to black (at least 90% of a coarse grid at most 24 per channel). Leaving the Clan
// Menu for the main menu passes through it (Wood Village, 966-58: lower screen 20% -> 100% dark in
// 6 frames); opening or closing a Clan Menu sub-page never does (at most 1%).
inline bool faded_out(const uint32_t* s){
    if(!s)return false;
    int n=0,d=0;
    for(int y=0;y<screen_h;y+=8)for(int x=0;x<screen_w;x+=8){
        const uint32_t c=at(s,x,y);++n;d+=((c>>16)&255)<=24 && ((c>>8)&255)<=24 && (c&255)<=24;
    }
    return d*10>=n*9;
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
// Widescreen town menus (v0.4, 2026-11-30): the Auction House page. Inside an
// auction house the lower screen is the clerk and the Auction Menu over the
// widened room; the upper screen is the house's page (tokens, each area and
// its champion) on a purple ground. The top band and the side margins hold the
// same colour on seven Moorabella frames (campaign replay run-204 extended)
// and differ on 885 other upper screens; the area rows and token counts are
// never probed (other houses list more areas).
inline bool auction_page(const uint32_t* upper){
    return upper &&
           close_to(at(upper,9,0),0x594979) && close_to(at(upper,80,0),0x924959) &&
           close_to(at(upper,160,0),0xb26971) && close_to(at(upper,246,0),0x594979) &&
           close_to(at(upper,44,5),0xb26971) && close_to(at(upper,100,20),0x924959) &&
           close_to(at(upper,182,18),0x924959) && close_to(at(upper,1,60),0x924959) &&
           // v0.4.0: (100,44), plain ground under the Tokens row; (3,100) was under the Areas
           // page's selection arrow (row 2 selected: 0xeb8a00), so the layout flipped while browsing.
           close_to(at(upper,100,44),0x924959) && close_to(at(upper,1,150),0x924959) &&
           close_to(at(upper,254,150),0x924959);
}
// Formation: the lower screen's wide "2/6 Unit(s)" badge (left edge; `stride`
// = row width, so the widened frame can be searched where the badge moved).
inline bool deploying(const uint32_t* lower,int stride=screen_w){
    auto px=[&](int x,int y){return lower[y*stride+x]&0xffffffu;};
    return lower && close_to(px(20,6),0x142c34) && close_to(px(40,10),0x142c34) && close_to(px(60,8),0x142c34);
}
// The fixed green "h" on the battle height readout. The formation badge and
// privilege prompt can disappear before the first turn; neither has this glyph.
inline bool battle_height_visible(const uint32_t* pixels,int stride=screen_w){
    if(!pixels || stride<screen_w)return false;
    auto matches=[&](int x,int y,uint32_t rgb){return close_to(pixels[y*stride+x],rgb);};
    return matches(4,2,0x4dc786) && matches(6,5,0x4dc786) &&
           matches(3,8,0x4dc786) && matches(0,2,0x142c34);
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
// `stride` = row width and `x_off` = where DS x 0 of the preview's group sits in that row, so the
// widened frame can be searched where the edge mover put the preview.
inline bool hit_preview(const uint32_t* lower,int stride=screen_w,int x_off=0){
    if(!lower || x_off<0 || x_off+164>=stride)return false;
    auto px=[&](int x,int y){return lower[y*stride+x+x_off]&0xffffffu;};
    return close_to(px(110,120),0xe7a645,16) && close_to(px(116,120),0x343434,16) &&
           close_to(px(140,120),0x343434,16) && close_to(px(164,120),0xd7ef45,16);
}
// v0.4.3 (top-screen audit #37, stopgap until Attack P1/P2): in a 16:9 window the edge mover
// moves the preview together with the attacker's nameplate card it overlaps (dev_ui_shift: a
// group's shift is -extra, 0 or +extra(+1) once settled), so on the 256-wide lower screen it is
// no longer at its DS place and the weakness chips never showed (RC03 frame 29180: HIT at wide
// x 85 instead of 128). Where the preview is, as its shift in DS px, or no value when not shown.
// `wide`/`wide_stride`: the widened lower screen (nullptr outside widescreen).
inline std::optional<int> hit_preview_shift(const uint32_t* lower,const uint32_t* wide=nullptr,int wide_stride=screen_w){
    if(hit_preview(lower))return 0;
    if(!wide || wide_stride<=screen_w)return std::nullopt;
    const int extra=(wide_stride-screen_w)/2;
    for(const int dx:{0,-extra,extra,extra+1})if(hit_preview(wide,wide_stride,extra+dx))return dx;
    return std::nullopt;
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
// v0.4: the newly drawn Judge panel (dev_window_law.hpp, DS pixels); the law rect has its shape.
constexpr int law_panel_w=216,law_panel_h=76;
// v0.4 (owner: option 2): the Judge card, the game's own law header layout at the battlefield's
// scale (1 DS px = 1 battlefield px), trimmed to its content (dev_window_law.hpp render_card).
constexpr int law_card_w=222,law_card_h=66;
// The card slides down from the battlefield's top edge over law_slide_frames game frames (and back up),
// eased out like the game's own menus: quick at first, settling into place.
constexpr unsigned law_slide_frames=10;
inline int law_slide_y(int home_y,int home_h,int top_edge,unsigned step){
    if(step>=law_slide_frames)return home_y;
    const int64_t n=law_slide_frames,left=n-step;                 // 1 - t, in law_slide_frames steps
    const int start=top_edge-home_h;                              // fully above the battlefield
    return start+static_cast<int>((home_y-start)*(n*n*n-left*left*left)/(n*n*n));
}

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
constexpr Box badge_r{144,165,162,180,0}; // the strip's "R" badge (not sprite); ground unused (0)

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

// v0.4.3 (owner, playtest #11): the battle's phase word in game memory, a u32 at 0x0212EE24 beside
// the law data viewer_law reads. Measured with memory snapshots on the spare laptop
// (spare-laptop report v043-fixes-03, ranch and Klesta battles): deployment and its "Proceed?"
// box 0x01020000, privilege menu 0x01060000, story dialogue 0x01000000, the "COMMENCE!" banner
// 0x01080000, turns (ally or enemy, from the camera pan to the first unit on) low half non-zero.
constexpr uint32_t battle_phase_addr=0x0212EE24u;
struct BattlePhase {bool known=false,commence=false,turns=false,privilege=false;};
inline BattlePhase battle_phase(uint32_t word){
    BattlePhase p;
    p.known=(word>>24)==0x01u;           // the constant top byte; anything else = not a battle we know
    // v0.4.3 memory pages: the third byte is a state number, not a set of flags (story intro before the Klesta battle
    // 0x09, pre-battle 0x05, measured on the Legion), so COMMENCE is the value 0x08 itself, not its bit.
    p.commence=p.known && ((word>>16)&0xffu)==0x08u;
    p.turns=p.known && (word&0xffffu)!=0;
    p.privilege=p.known && (word&0x00ffffffu)==0x00060000u; // the "Select a clan privilege." menu
    return p;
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
    // v0.4.1 (owner): during deployment the card would cover the game's "Select units for the battle
    // party." line, so a battle that begins with deployment opens the card once deployment ends.
    bool law_waiting=false;
    // True for the one update() in which a battle begins. The viewer then closes a Judge card the player left
    // open (J / L3 / helm) in an earlier battle or outside battles, so every battle starts the same way.
    bool battle_began=false;
    // v0.4.3 (owner, playtest #11): set by the viewer from game memory before update() (battle_phase).
    // When known, the card shows by itself during the game's "COMMENCE!" banner (after deployment and
    // the pre-battle menus and dialogues) and slides away as soon as the turns begin (ally or enemy);
    // after that only helm / J / L3 open it. Without game memory, the v0.4.1 rule below stays.
    BattlePhase phase{};
    // Set by the viewer when it reads game memory. Then only the phase word opens the card: during a story
    // cutscene the word is not a battle phase yet (owner's Legion flash, Dec 8: at the Klesta camera cut the
    // pixel rule below opened the card for ~14 frames until the word turned into dialogue and closed it).
    bool phase_memory=false;
    // v0.4.3 (owner: "since we're adjusting menu, it will be a recurring problem ... we must find a fix"): the page
    // read from game memory (dev_window_page_memory.hpp), set by the viewer before update(). When `known`, it
    // replaces every colour check below (classify, clan_menu, bazaar_page, auction_page, page_dim): fades and camera
    // cuts no longer change the layout. Without game memory (known=false) the colour checks stay as before.
    struct MemoryPage {bool known=false;Page page=Page::other;bool privilege_menu=false;};
    MemoryPage memory{};
    // A redesigned card (Fitting Room, Shop) was shown during the current page (card_frame).
    bool page_card=false;
    // v0.4.3 memory pages (spare check, Fitting Room exit): called by the viewer once per frame after its cards
    // updated. When game memory says the page ended and the card that showed it has dropped, the page ends now
    // instead of after the hold: otherwise the empty side slot's frame showed on the black screen for 9 frames.
    // The hold still covers a one-frame gap while the card is shown, and pages without a card are unchanged.
    void card_frame(bool card_shown){
        if(page==Page::other){page_card=false;return;}
        if(card_shown){page_card=true;return;}
        if(page_card && memory.known && memory.page==Page::other && hold>0){end_page();slide=0;}
    }
    void law_tick(bool turn_visible){
        if(phase.known){
            if(law_waiting && phase.commence && !phase.turns){law_auto=law_commence_frames;law_waiting=false;}
            else if(law_auto>0){if(!phase.commence || phase.turns)law_auto=0;else --law_auto;}
            if(phase.turns)law_waiting=false; // the first turn is under way: nothing to show by itself
        }else if(phase_memory){if(law_auto>0)--law_auto;} // not a battle phase (yet): keep waiting for COMMENCE
        else if(law_waiting && turn_visible && !deploy){law_auto=law_frames;law_waiting=false;}
        else if(law_auto>0)--law_auto;
        if(!battle_open)law_waiting=false;
    }
    // v0.4 (owner): the law panel shows by itself only when a battle starts, not when the battle
    // page returns from Unit Info or another page inside the battle. A battle counts as open until
    // no battle page has been seen for battle_gap_frames (the end of a battle: results, map).
    bool battle_open=false;unsigned since_battle=0;
    bool preview=false;   // the game's hit/damage preview is on the lower screen
    std::array<Rect,4> chips{}; // weakness fields with icons (source rects), w==0 if none
    int preview_dx=0;     // v0.4.3: the preview's shift by the edge mover (DS px; 0 at its DS place)
    uint64_t version=0;   // increments when the queue snapshot changes
    Queue queue;
    bool clan_side=false; // widescreen: the Clan Menu (and the Bazaar) bring their upper page beside the play view
    // v0.4 next: the Clan Menu's sub-pages (Quest List, Quest Report, Loot, Clan Privileges, Laws) cover
    // the parchment but keep the clan page on the upper screen. Once the Clan Menu itself was seen, the
    // clan layout stays while that upper page stays, until the lower screen fades out (leaving the menu:
    // the main menu and maps show the same upper page, so the fade is what ends it).
    bool clan_open=false;
    int auction_rows=3; // v0.4.0: area rows on the Auction House page (viewer_auction::rows)
    // law_commence_frames: only a safety limit (the banner lasts ~250 frames; the turns close the card).
    static constexpr unsigned hold_frames=12,slide_frames=6,law_frames=240,law_commence_frames=900,battle_gap_frames=300;
    // `left`: the widened lower screen when the runtime moved HUD pieces (the
    // formation badge is then at its left edge), `left_stride` its width.
    void update(const uint32_t* upper,const uint32_t* lower=nullptr,const uint32_t* left=nullptr,int left_stride=screen_w){
        battle_began=false;
        Page seen=memory.known?memory.page:classify(upper);
        if(memory.known){
            // Pages the viewer does not lay out (clan_side off: the SDL viewer, the standard layout) stay "other".
            if(!clan_side && (seen==Page::clan || seen==Page::bazaar || seen==Page::auction))seen=Page::other;
            if(seen==Page::clan)clan_open=true;
            // The Auction House column needs the number of area rows: read from the page while it is drawn in full.
            if(seen==Page::auction && auction_page(upper))auction_rows=viewer_auction::rows(upper);
        }else if(seen==Page::other && clan_side){
            if(clan_menu(upper,lower)){seen=Page::clan;clan_open=true;}
            else if(clan_open && clan_upper(upper) && !faded_out(lower))seen=Page::clan; // a Clan Menu sub-page
            else if(bazaar_page(upper))seen=Page::bazaar;
            else if(auction_page(upper)){seen=Page::auction;auction_rows=viewer_auction::rows(upper);}
            else if(viewer_auction::page_dim(upper))seen=Page::auction; // v0.4.0: during the door's fade (no snap)
        }
        if(seen!=Page::clan)clan_open=false;
        if(seen!=Page::other){
            if(seen==Page::battle && !battle_open){law_waiting=true;battle_began=true;} // a battle (or formation) begins: law_tick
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
            const std::optional<int> shift=seen==Page::battle?hit_preview_shift(lower,left,left_stride):std::nullopt;
            preview=shift.has_value() && weak_box(upper);
            preview_dx=preview?*shift:0;
            for(size_t i=0;i<chips.size();++i)chips[i]=preview?field_crop(upper,weak_fields[i]):Rect{};
        }
        else if(hold>0)--hold;
        else end_page();
        if(page==Page::battle){battle_open=true;since_battle=0;}
        else if(battle_open && ++since_battle>=battle_gap_frames)battle_open=false;
        law_tick(law_waiting && seen==Page::battle &&
                 (battle_height_visible(lower) || battle_height_visible(left,left_stride)));
        if(page==Page::info || page==Page::clan || page==Page::bazaar || page==Page::auction){if(slide<slide_frames)++slide;}
        else slide=0;
    }
    void end_page(){page=Page::other;hold=0;page_card=false;deploy=false;inspect=false;preview=false;preview_dx=0;chips={};
                    queue=Queue{};++version;}
};

// v0.4.3 diagnostics: how many weakness chips the tracker holds, and one number that changes
// whenever the chips appear, move or go (the window logs DEV_WINDOW_CHIPS on each change).
inline int chip_count(const Tracker& t){int n=0;for(const Rect& c:t.chips)n+=c.w>0;return n;}
inline int chip_state(const Tracker& t){return t.preview?chip_count(t)*1000+500+t.preview_dx:0;}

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
// middle DS px, inclusive box; `scene`: a whole scene moved by dx (v0.4 region overworld):
// taps pass through to where the game drew it, instead of being refused.
struct UiGroup {int x0=0,y0=0,x1=-1,y1=-1,dx=0;bool scene=false;};
constexpr int scene_group_tag=1<<16; // the runtime adds it to a scene group's dx (dev_ui::scene_group_tag)
struct UiLayout {
    std::array<UiGroup,ui_max_groups> g{};int n=0;
    int extra=0;                                   // side width in DS px
    bool valid=false;
};
// From the runtime's list (count x {x0,y0,x1,y1,dx}).
inline void set_groups(UiLayout& L,const int* groups,unsigned count,int wide_w){
    L.n=0;L.extra=std::max(0,(wide_w-screen_w)/2);L.valid=L.extra>0;
    for(unsigned k=0;groups && k<count && L.n<ui_max_groups;++k){
        const int* v=groups+5u*k;const bool scene=v[4]>scene_group_tag/2;
        L.g[static_cast<size_t>(L.n++)]={v[0],v[1],v[2],v[3],scene?v[4]-scene_group_tag:v[4],scene};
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
    Rect law_home;              // where the Judge card sits when open (battle; the window slides it from the top)
    Rect law_tab;               // v0.4.3 gap 6: the narrow objective/law tab beside the privilege list (h: from w)
    Rect cover;                 // a viewer panel laid over the battlefield (battle Unit Info): its clicks are the viewer's
    Rect wide;                  // widescreen battle frame (w==0 when not wide); base.main = its middle 256 DS px
    Rect anchor;                // what the queue, helm and law panel attach to (wide frame or main)
    std::array<Rect,4> chip_src{},chip_dst{}; // weakness chips beside the damage preview
    // v0.4 (owner): the Clan Menu's clan page as a full-height column of the game's own art: its
    // clan block (name, members, areas, quests, date) above its CLAN TALENTS block (talents, CP,
    // gil), each a part of the upper screen (w==0 when not shown).
    std::array<Rect,3> clan_src{},clan_dst{}; // clan block, its date strip, talents
    // v0.4.0: the Auction House page re-laid as a column of the game's own pixels (viewer_auction):
    // parts of the upper screen and their places on screen (auction_n == 0 when not shown).
    std::array<Rect,viewer_auction::max_pieces+1> auction_src{},auction_dst{}; // + the page's bottom border
    int auction_n=0;
};
// The clan page's blocks (upper screen, DS px): the clan block left of the talents panel's
// border (x 150), and the talents panel with CP and gil (Wood Village clan page, 966-59).
// v0.4.1 (lead/owner, option B): the date strip under them (rows 175-191) carries a line that runs
// past x 150 ("Auction ends in 12 day(s)." to x 236; "... until next auction"), so the strip is
// its own piece, x 0-240, drawn across the column's width: clan_date_share of the shared scale.
constexpr Rect clan_block{0,0,150,175},clan_date{0,175,240,17},clan_talents{150,14,106,160};
constexpr int clan_date_num=clan_block.w,clan_date_den=clan_date.w; // 150/240 = 0.625 of the column's scale

// Layout constants in DS units (relative to the battlefield's top-left).
constexpr int lip_row=26;      // lip top row (just under the height readout)
// A moved dialogue box over the queue's rows (rows 0 .. lip + 4).
inline bool dialogue_over_queue(const UiLayout* ui){
    if(!ui || !ui->valid)return false;
    for(int k=0;k<ui->n;++k){
        const UiGroup& g=ui->g[static_cast<size_t>(k)];
        // A dialogue box sits in the upper part; the unit's portrait with its nameplate
        // (tall ears can reach the top rows) runs down to the bottom and keeps the queue
        // (laptop window checks, intro fight: the white mage dialogue ends near row 125 at
        // 21500, the portrait with its nameplate at row ~191 at 22500/23500).
        if(!g.scene && g.dx!=0 && g.x1-g.x0+1>=96 && g.y0<=lip_row+4 && g.y1<=150)return true;
    }
    return false;
}
constexpr int helm_x=201,helm_y=0,helm_size=19; // right edge 3 DS px left of Back (x 223); v0.4: 19 (was 13)

// ws6 (2026-11-28): the widened frame is shown whenever the runtime has one
// (its width gate decides: battle scenes, from the story intro on), not only on
// battle pages, so a battle never opens in 4:3 and jumps to 16:9 later. Not
// while the info page slides in, and not while I/R3 shows the top screen beside
// the play view outside a battle. The runtime moves edge-anchored 3D cards under
// the same rule (dev_window_wide_hud).
// v0.4 (owner: "when we select menus that slide out during battles, I don't think we should shift
// the battle screen"): inside a battle (Unit Info and the other pages opened from it included) the
// 16:9 battlefield keeps its size and place; pages slide in over its right side instead.
inline bool battle_view(const Tracker& t,int wide_w){return wide_w>screen_w && t.battle_open;}
inline bool shows_wide(const Tracker& t,bool info,int wide_w){
    return wide_w>screen_w && (battle_view(t,wide_w) || (t.slide==0 && !(info && t.page!=Page::battle)));
}
// Whether the runtime moves the game's edge-anchored cards to the 16:9 edges (dev_window_wide_hud).
// `page_layout`: a viewer page layout is up (shop list, fitting room, Unit Info). Outside battles it
// shows the game's 4:3 screen, so the cards stay at their DS places. Inside a battle the 16:9 field
// stays put under the page, so the cards stay at the edges too. Without this, battle Unit Info's
// UNIT MENU card ended at the old 4:3 edge, cut off in mid-air (owner, 2026-12-01: a regression
// since the field stopped moving, b2b1603).
inline bool moves_edge_cards(const Tracker& t,bool info,int wide_w,bool page_layout){
    return shows_wide(t,info,wide_w) && (!page_layout || battle_view(t,wide_w));
}

// v0.4.1 (owner: "we should keep it all relative"): the area every single-screen layout is
// computed in: the largest 16:9 rectangle of the window, centred (16:10 and taller windows get thin
// bars, as the 16:9 battlefield always had). Every drawn element's size is then a fixed share of the
// game picture's at any window size, in a window or full screen.
inline Rect layout_box(int w,int h){return viewer_layout::fit_aspect(0,0,w,h,16,9);}

inline int ds_to_px(const Plan& p,int v){return static_cast<int>(static_cast<int64_t>(v)*p.ds/1000);}

// v0.4 (owner, Judge card option 2): the card at the battlefield's own scale, right-aligned under
// the Judge button. The height readout (top-left, rows 0..12) stays clear because the card starts
// below the button's row; when the turn queue reaches under the card, the card moves down below
// the queue (both stay visible). The card never makes the battlefield move.
// v0.4.3 gap 6 (owner choice B, Dec 8): beside the game's "Select a clan privilege." list the full card
// (222 DS px) does not fit; the objective and law show as a narrow tab (viewer_law::render_tab,
// law_tab_w px wide, drawn at law_tab_pct % of the battlefield's scale) right-aligned under the Judge
// button, only when it clears the list (which ends near DS x 209 of the middle 256).
constexpr int law_tab_w=100,law_tab_pct=85,privilege_list_right=211;
// The privilege prompt reaches the bottom of DS row 26 on the lower screen.
constexpr int privilege_tab_top=29;
inline void place_tab(Plan& p,bool tab){
    p.law_tab={};
    if(!tab || p.wide.w<=0 || p.helm.w<=0)return;
    const Rect& a=p.anchor;
    const int tw=static_cast<int>(static_cast<int64_t>(ds_to_px(p,law_tab_w))*law_tab_pct/100);
    const int top=std::max(p.helm.y+p.helm.h+ds_to_px(p,2),p.base.main.y+ds_to_px(p,privilege_tab_top));
    const Rect r{a.x+a.w-ds_to_px(p,1)-tw,top,tw,0};
    if(r.x<p.base.main.x+ds_to_px(p,privilege_list_right))return; // too narrow a window: the list would be covered
    p.law_tab=r;
}
inline void place_law(Plan& p,bool shown,bool tab=false){
    place_tab(p,tab && !shown);
    const Rect& a=p.anchor;
    const int lw=std::min(a.w-ds_to_px(p,2),ds_to_px(p,law_card_w)),lh=lw*law_card_h/law_card_w;
    Rect r{std::max(a.x+ds_to_px(p,1),p.helm.x+p.helm.w-lw),p.helm.y+p.helm.h+ds_to_px(p,2),lw,lh};
    const Rect& q=p.queue_area;
    if(p.queue && q.w>0 && q.x<r.x+r.w && r.x<q.x+q.w && q.y<r.y+r.h && r.y<q.y+q.h)r.y=q.y+q.h+ds_to_px(p,2);
    p.law_home=r;
    p.law=shown?r:Rect{};
}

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
        if(t.page==Page::clan && !side_info){
            // v0.4: the clan page's two blocks stacked in one column as tall as the window
            // (the game's own pixels, each block at one scale), the play screen beside it.
            // Heights in clan-block pixels x clan_date_den (the date strip counts at its share).
            const int64_t art_h=int64_t(clan_block.h+clan_talents.h)*clan_date_den+int64_t(clan_date.h)*clan_date_num;
            const int col_h=std::max(0,h-2*margin);
            const int col_w=static_cast<int>(int64_t(col_h)*clan_block.w*clan_date_den/art_h);
            const Rect play=viewer_layout::fit(0,0,std::max(0,w-col_w-3*margin),h);
            const int x0=std::max(0,(w-(play.w+margin+col_w))/2);
            const int target=x0+play.w+margin;
            const int x=w-(w-target)*static_cast<int>(slide)/static_cast<int>(Tracker::slide_frames);
            const int top_h=static_cast<int>(int64_t(col_h)*clan_block.h*clan_date_den/art_h);
            const int date_h=static_cast<int>(int64_t(col_h)*clan_date.h*clan_date_num/art_h);
            const int low_w=static_cast<int>(static_cast<int64_t>(col_w)*clan_talents.w/clan_block.w);
            p.side={x,margin,col_w,col_h};
            p.clan_src={clan_block,clan_date,clan_talents};
            p.clan_dst={Rect{x,margin,col_w,top_h},Rect{x,margin+top_h,col_w,date_h},
                        Rect{x+(col_w-low_w)/2,margin+top_h+date_h,low_w,col_h-top_h-date_h}};
            p.base.main={x0,play.y,play.w,play.h};
            p.base.info={};p.base.info_on_top=false;
        }else if(t.page==Page::auction && !side_info){
            // v0.4.0: the Auction House, one layout for the whole visit (Auction Menu, Areas,
            // Records): the play view at full height, never resized or moved while inside; the
            // house page beside it as a column of the game's own pixels (viewer_auction), sliding in.
            const viewer_auction::Column c=viewer_auction::column(t.auction_rows);
            const viewer_auction::Layout L=viewer_auction::layout(w,h,c.h,margin);
            const int x=w-(w-L.col.x)*static_cast<int>(slide)/static_cast<int>(Tracker::slide_frames);
            p.side={x,L.col.y,L.col.w,L.col.h};
            p.auction_n=c.n;
            for(int k=0;k<c.n;++k){const viewer_auction::Piece& q=c.p[static_cast<size_t>(k)];
                p.auction_src[static_cast<size_t>(k)]=q.src;
                const int x1=L.px(q.x),y1=L.px(q.y); // edges from the same rounding, so the pieces meet without gaps
                p.auction_dst[static_cast<size_t>(k)]={x+x1,L.col.y+y1,L.px(q.x+q.src.w)-x1,L.px(q.y+q.src.h)-y1};}
            // The page's own bottom border at the bottom of the full-height column (owner: fill the height).
            const Rect& bs=viewer_auction::bottom_src;
            p.auction_src[static_cast<size_t>(c.n)]=bs;
            p.auction_dst[static_cast<size_t>(c.n)]={x,L.col.y+L.col.h-L.px(bs.h),L.px(bs.w),L.px(bs.h)};
            p.auction_n=c.n+1;
            p.base.main=L.play;
            p.base.info={};p.base.info_on_top=false;
        }else{
        const bool wide_window=static_cast<int64_t>(w)*10>static_cast<int64_t>(h)*16;
        const Rect full=viewer_layout::fit(0,0,wide_window?w*3/10:w*2/5,h-2*margin);
        const Rect play=viewer_layout::fit(0,0,std::max(0,w-full.w-3*margin),h);
        const int x0=std::max(0,(w-(play.w+margin+full.w))/2);
        // In a battle the page slides in over the battlefield's right side (the field stays put).
        const int target=battle_view(t,wide_w)?w-full.w-margin:x0+play.w+margin;
        const int x=w-(w-target)*static_cast<int>(slide)/static_cast<int>(Tracker::slide_frames);
        p.side={x,(h-full.h)/2,full.w,full.h};
        p.base.main={x0,play.y,play.w,play.h};
        p.base.info={};p.base.info_on_top=false;
        }
    }
    if(shows_wide(t,info,wide_w)){
        // Widescreen battle: the whole widened frame at the native pixel scale;
        // the middle 256 DS pixels are the guest's screen (touch, preview, chips).
        p.wide=viewer_layout::fit_aspect(0,0,w,h,wide_w,screen_h);
        const int extra=(wide_w-screen_w)/2;
        p.base.main={p.wide.x+static_cast<int>(static_cast<int64_t>(p.wide.w)*extra/wide_w),p.wide.y,
                     static_cast<int>(static_cast<int64_t>(p.wide.w)*screen_w/wide_w),p.wide.h};
        if(info && !side_info && t.slide==0){p.base.info=viewer_layout::plan(w,h,viewer_layout::Arrange::overlay,true).info;p.base.info_on_top=true;} // a page already shows the top screen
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
    const bool law_shown=(law_open || t.law_auto>0) && !info; // hidden while the whole top screen is shown
    const bool law_tab=t.memory.privilege_menu && !info;
    // Weakness chips: stacked upward from just right of the damage number
    // (DS x 176, bottom at row 138), at 3/4 of the battlefield scale. v0.4.3: they follow the
    // preview where the edge mover put it (t.preview_dx), staying right of its damage number.
    {
        int bottom=m.y+ds_to_px(p,138);
        const int cx=m.x+ds_to_px(p,176+t.preview_dx);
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
    if(t.deploy || t.queue.count==0){place_law(p,law_shown,law_tab);return p;}
    // v0.4 (owner backlog 2e): while a dialogue box sits at the top of the battlefield
    // (a group the runtime moved, at least 96 DS px wide, reaching the queue's rows),
    // the queue is not drawn over it; it returns when the box goes. The height readout
    // (the other moved group up there, ~45 px) does not hide it.
    if(dialogue_over_queue(ui)){place_law(p,law_shown,law_tab);return p;}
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
    place_law(p,law_shown,law_tab);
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
//
// v0.4 (owner: "touches outside the area should still register"): a point beyond the game's
// screen (the side strips, and the display-only pieces moved into them) reaches the game at the
// nearest edge column of the same row. In a battle one tap only puts the game's cursor on that
// tile and turns the camera toward it (battle-start replay, Move tiles: the unit does not move;
// a second tap on the cursor's tile confirms), so the next click lands on what it shows. The
// edge point steps inward past the old place of a control that moved right (at most
// edge_step_max px), else the point is refused. `edge`: set when the point was moved to the edge.
constexpr int edge_step_max=32;
inline bool old_control(const UiLayout& L,int x,int y){
    if(L.valid)for(int k=0;k<L.n;++k){
        const UiGroup& g=L.g[static_cast<size_t>(k)];
        if(!g.scene && g.dx>0 && x>=g.x0 && x<=g.x1 && y>=g.y0 && y<=g.y1)return true;
    }
    return false;
}
inline int ui_touch_x(const UiLayout& L,int wx,int y,bool* edge=nullptr){
    if(edge)*edge=false;
    if(L.valid)for(int k=0;k<L.n;++k){
        const UiGroup& g=L.g[static_cast<size_t>(k)];
        const int x=wx-L.extra-g.dx;
        if(g.dx!=0 && x>=g.x0 && x<=g.x1 && y>=g.y0 && y<=g.y1){
            if(g.scene)return x>=0 && x<screen_w?x:-1;
            if(g.dx>0)return x;
            break; // a display-only piece moved left: what is under it counts (below)
        }
    }
    const int x=wx-L.extra;
    if(x>=0 && x<screen_w)return old_control(L,x,y)?-1:x;
    // Beyond the game's screen: the nearest edge column, past any control's old place there.
    // Not on a moved scene (the region overworld): a tap there can pick a location, not just turn.
    if(L.valid)for(int k=0;k<L.n;++k)if(L.g[static_cast<size_t>(k)].scene)return -1;
    const int dir=x<0?1:-1;
    for(int step=0,cx=x<0?0:screen_w-1;step<=edge_step_max;++step,cx+=dir)
        if(!old_control(L,cx,y)){if(edge)*edge=true;return cx;}
    return -1;
}

// Pointer -> stacked lower-screen coordinates. HUD pieces and the side panel
// are not touch areas (the upper screen never was a touch screen).
inline viewer_layout::Point to_stacked(const Plan& p,int px,int py,const UiLayout* ui=nullptr){
    if(p.side.contains(px,py) || p.queue_area.contains(px,py) || p.helm.contains(px,py) ||
       p.law.contains(px,py) || p.cover.contains(px,py))return {};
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
// v0.4 (battle view stays): the top (screen px) of the game's controls the runtime moved right,
// under the screen columns x0..x1 of the 16:9 battlefield (e.g. battle Unit Info's UNIT MENU);
// -1 when none. A page laid over the field's right side ends above them, so they stay visible.
inline int moved_cards_top(const Plan& p,const UiLayout* ui,int x0,int x1){
    if(p.wide.w<=0 || !ui || !ui->valid)return -1;
    const int wide_w=screen_w+2*ui->extra;int top=-1;
    for(int k=0;k<ui->n;++k){
        const UiGroup& g=ui->g[static_cast<size_t>(k)];
        if(g.scene || g.dx<=0)continue;
        const int gx0=p.wide.x+static_cast<int>(static_cast<int64_t>(ui->extra+g.x0+g.dx)*p.wide.w/wide_w);
        const int gx1=p.wide.x+static_cast<int>(static_cast<int64_t>(ui->extra+g.x1+1+g.dx)*p.wide.w/wide_w);
        if(gx1<=x0 || gx0>=x1)continue;
        const int gy=p.wide.y+static_cast<int>(static_cast<int64_t>(g.y0)*p.wide.h/screen_h);
        if(top<0 || gy<top)top=gy;
    }
    return top;
}
// Whether a click at (px,py) reaches the game only through the edge rule above (the window then
// ignores a second such click within a short time, so a double click cannot confirm an edge tile).
inline bool edge_point(const Plan& p,int px,int py,const UiLayout* ui){
    if(p.wide.w<=0 || !ui || !ui->valid || !p.wide.contains(px,py) || p.side.contains(px,py) || p.queue_area.contains(px,py) ||
       p.helm.contains(px,py) || p.law.contains(px,py) || p.cover.contains(px,py) || (p.base.info_on_top && p.base.info.contains(px,py)))return false;
    const int wide_w=screen_w+2*ui->extra;
    bool edge=false;
    ui_touch_x(*ui,static_cast<int>(static_cast<int64_t>(px-p.wide.x)*wide_w/p.wide.w),static_cast<int>(static_cast<int64_t>(py-p.wide.y)*screen_h/p.wide.h),&edge);
    return edge;
}

// Pass 5 (mouse targeting): in a widescreen battle, the old places of moved HUD
// controls show battlefield, but the game still has its controls there; a click
// there is refused (v0.4: the side strips reach the game at the edge, see
// ui_touch_x). The viewer shows only the system's no-entry pointer there
// (v0.4: the gold edge lines and note box are gone). True when such a refused point is under (px,py).
inline bool refused_point(const Plan& p,int px,int py,const UiLayout* ui=nullptr){
    if(p.wide.w<=0 || !p.wide.contains(px,py) || p.helm.contains(px,py))return false;
    if(p.side.contains(px,py) || p.queue_area.contains(px,py) || p.law.contains(px,py) || p.cover.contains(px,py))return false; // viewer panels
    if(p.base.info_on_top && p.base.info.contains(px,py))return false;
    return to_stacked(p,px,py,ui).x<0;
}

// Short, readable hints (host text; the game's text is unchanged).
inline const wchar_t* context_hint(const Tracker& t){
    switch(t.page){
    case Page::battle:return t.deploy?L"Deploying.\n\nJ / L3 / helm:\nobjective and law\nI / R3: DS screens"
                                     :L"Turn order:\nunder the height.\n\nJ / L3 / helm:\nobjective and law\nI / R3: DS screens";
    case Page::info:return L"Details on the right.\nBack closes them.";
    case Page::clan:return L"Clan details on the right.\nBack closes the menu.";
    case Page::bazaar:return L"Materials needed on the right.";
    case Page::auction:return L"Auction details on the right.";
    default:return L"I / R3:\nshow the top screen";
    }
}

// Newly drawn Judge helm (9 x 9 DS px) for the helm plate.
//   k outline  v plume  e light steel  s steel
// v0.4 (owner: the Judge button about 1.25-1.5x): a 19-pixel plate with a newly drawn 13x13 helm
// (was 13 with a 9x9 helm), whole DS pixels like the rest of the HUD; same colours and outline style.
constexpr int helm_art_size=13;
constexpr const char* helm_art[helm_art_size]={
    "......v......",
    ".....kvk.....",
    "....kevek....",
    "...keeseek...",
    "..keeeseeek..",
    ".keeeeseeeek.",
    ".kkkkkkkkkkk.",
    "kesksksksksek",
    "keeeeeseeeeek",
    ".kseeeseeesk.",
    ".ksseeseessk.",
    "..ksssssssk..",
    "...kkkkkkk...",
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
        const int inset=(helm_size-helm_art_size)/2;
        for(int y=0;y<helm_art_size;++y)for(int x=0;x<helm_art_size;++x){
            const char ch=helm_art[y][x];
            const uint32_t c=ch=='k'?c_dark:ch=='v'?c_plume:ch=='e'?c_steel_light:ch=='s'?c_steel:0xffffffffu;
            if(c!=0xffffffffu)cell(hx+inset+x,helm_y+inset+y,1,1,c);
        }
    }
}

} // namespace viewer_hud
