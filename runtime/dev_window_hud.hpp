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
#include <vector>
#include "dev_window_layout.hpp"
#include "dev_window_strip.hpp" // the unit strip of the upper screen
#include "dev_window_auction.hpp" // the Auction House page readers (rows, page_dim)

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
    // Blue unit/item page (Unit Info, fitting room, shop item details). The first point is above the unit's name.
    if(close_to(at(upper,60,0),0x0082a2) && close_to(at(upper,200,4),0x00598a) &&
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
           // v0.4.3: (254,44) replaces (254,150), which is inside the fourth area row's band: a house listing four
           // areas (Fluorgis, run-63 frame 14031) was never recognised.
           close_to(at(upper,100,44),0x924959) && close_to(at(upper,1,150),0x924959) &&
           close_to(at(upper,254,44),0x924959);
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
// After a broken law the upper page is teal, and so is this box (Asp, 12915-13244).
constexpr uint32_t weak_ground=0xc3a271,weak_ground_teal=0x79bab2;
inline uint32_t weak_colour(const uint32_t* upper){ // the box's ground, 0: no box
    if(upper)for(const uint32_t c:{weak_ground,weak_ground_teal})if(close_to(at(upper,128,70),c) && close_to(at(upper,128,80),c))return c;
    return 0;
}
inline bool weak_box(const uint32_t* upper){return weak_colour(upper)!=0;}
// "L" badge left of the ring: the strip's selection is not the acting unit.
inline bool inspecting(const uint32_t* upper){
    return upper && close_to(at(upper,99,170),0xfbfbeb) && close_to(at(upper,104,171),0xfbfbeb) &&
           close_to(at(upper,108,171),0xfbfbeb);
}

// The game's hit/damage preview on the lower screen: its arrow. The word on the arrow's shaft (HIT, CHANCES, ACIERTO)
// is different in every language and moves the arrow (English: head at columns 153..182; Spanish 6, French 8 columns
// further right, both one row lower), and the colours inside fill up to the chance to hit. So only the head's dark
// outline with its golden rim and orange edge is looked for, from the English place on.
// `stride` = row width and `x_off` = where DS x 0 of the preview's group sits in that row, so the
// widened frame can be searched where the edge mover put the preview.
inline bool hit_preview(const uint32_t* lower,int stride=screen_w,int x_off=0){
    struct Point {int x,y;uint32_t c;};
    constexpr uint32_t line=0x2c3434,rim=0xffc74d,edge=0xdf751c;
    constexpr Point head[]={{176,112,line},{178,112,rim},{178,114,line},{179,114,line},{181,114,rim},{171,120,line},{172,120,line},
                            {174,120,rim},{177,120,edge},{163,124,line},{164,124,line},{166,124,rim},{169,124,edge}};
    constexpr int right=12;
    if(!lower || x_off<0 || x_off+181+right>=stride)return false;
    for(int dx=0;dx<=right;++dx){
        const int dy=dx?1:0; // at rest only: on the way in and out it passes the rows around
        bool all=true;
        for(const Point& p:head)all=all && close_to(lower[(p.y+dy)*stride+p.x+dx+x_off]&0xffffffu,p.c,16);
        if(all)return true;
    }
    return false;
}
// v0.4.3 (top-screen audit #37, stopgap until Attack P1/P2): in a 16:9 window the edge mover
// moves the preview together with the attacker's nameplate card it overlaps (dev_ui_shift: a
// group's shift is -extra, 0 or +extra once settled), so on the 256-wide lower screen it is
// no longer at its DS place and the weakness words never showed (RC03 frame 29180: HIT at wide
// x 85 instead of 128). Where the preview is, as its shift in DS px, or no value when not shown.
// `wide`/`wide_stride`: the widened lower screen (nullptr outside widescreen).
inline std::optional<int> hit_preview_shift(const uint32_t* lower,const uint32_t* wide=nullptr,int wide_stride=screen_w){
    if(hit_preview(lower))return 0;
    if(!wide || wide_stride<=screen_w)return std::nullopt;
    const int extra=(wide_stride-screen_w)/2;
    for(const int dx:{0,-extra,extra})if(hit_preview(wide,wide_stride,extra+dx))return dx;
    return std::nullopt;
}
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
constexpr int sprite_max=86;
// A fixed crop window of the strip (not trimmed): the unit moves inside it
// exactly as in the original strip, so its own animation is preserved.
struct Sprite {
    int w=0,h=0;
    int ground=0;                 // row of the window that stands on the lip
    int left=0;                   // columns the window reaches out to the left of its place (as many to the right)
    bool whole=false;             // the figure stood free on the strip: nothing of it missing, nothing of another one in it
    int alpha=255;                // a figure on its way out of the queue or into it fades, it is never cut (owner, Dec 22)
    int ox0=0,ox1=-1,oy0=0;       // opaque extent (columns ox0..ox1, first row oy0); ox1<0 = empty
    std::array<uint32_t,sprite_max*sprite_max> px{}; // 0 = transparent, else 0xFF000000|rgb
    uint32_t get(int x,int y) const{return px[static_cast<size_t>(y)*sprite_max+x];}
    bool empty() const{return ox1<0;}
};
constexpr size_t queue_slots=6; // everything that keeps something for each slot takes its size from here
struct Queue {
    std::vector<Sprite> slot=std::vector<Sprite>(queue_slots); // [0] acting unit, then the next three; [4] only while they scroll;
                                                     // [5] while the next turn slides in: the unit that acted, where [0] stands
    int count=0;
    // While the player looks at another unit (L / R, aiming): dev_window_names.hpp.
    int shift=0;                 // how far the small figures have scrolled, DS px
    int browse=-1;               // centre of that unit in DS px from the queue's left edge (-1: the actor is shown)
    std::array<uint32_t,3> tone{}; // its name bubble's outline, fill and shade
    uint64_t key=0;              // hash of the strip rows the snapshot came from
};
struct Box {int x0,y0,x1,y1,ground;};
// Upper-screen windows: the ring (actor) and three slots 30 px apart, with
// the row the unit stands on (its shadow's centre line in the strip).
// Tall enough for the biggest monster in the ring, and for the small picture a status puts above a figure.
// The widest figures fill 62 columns in the ring and 32 in a slot, so slot windows overlap by two.
constexpr Box actor_box{98,98,160,184,170};
constexpr Box mini_box[3]={{164,122,196,184,178},{194,122,226,184,178},{224,122,256,184,178}};
constexpr int mini_step=30;
constexpr int reach_out=8,reach_actor=12; // a wide monster's own pixels are taken beyond its window too

inline uint64_t strip_key(const uint32_t* upper){
    uint64_t h=1469598103934665603ull;
    for(int y=108;y<186;++y)for(int x=96;x<256;++x){h^=at(upper,x,y);h*=1099511628211ull;}
    return h;
}

// One window of the strip's figures (the page, badges, number and bubbles are gone there), without the parts of
// a neighbour that reach into it. Where two figures touch, the line between two slots parts them.
inline void cut(const std::vector<uint32_t>& art,const std::vector<int>& middle,Box b,Sprite& s){
    std::array<uint32_t,sprite_max*sprite_max> raw{};
    const bool mini=b.x1-b.x0<=mini_step+2;
    const int out=mini?reach_out:reach_actor,inner=b.x1-b.x0,own=b.x0+b.x1;
    const int w=std::min(sprite_max,inner+2*out),h=std::min(sprite_max,b.y1-b.y0);
    bool whole=true;int count=0;
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){
        const int ux=b.x0-out+x,uy=b.y0+y-viewer_strip::art_y0;
        if(ux>=0 && ux<screen_w && uy>=0 && uy<viewer_strip::art_y1-viewer_strip::art_y0){
            const size_t i=static_cast<size_t>(uy*screen_w+ux);
            if(!art[i])continue;
            const int at=i<middle.size()?middle[i]:-1,in=x-out;
            if(at>=0?std::abs(at-own)>20:in<0 || in>=inner || (mini && in>=mini_step && ux<screen_w-2))continue;
            whole=whole && at>=0 && ux>0 && ux<screen_w-1 && x>0 && x<w-1;++count; // touching figures (at<0) are told apart by columns only
            raw[static_cast<size_t>(y)*sprite_max+x]=art[i];
        }
    }
    // Ground shadow: near-black pixels in the bottom rows with no colour just above.
    auto dark=[](uint32_t v){return v && ((v>>16)&255)<0x30 && ((v>>8)&255)<0x30 && (v&255)<0x30;};
    // Keep at most one dark row (the feet outline) below the last coloured row.
    int last_colour=-1;
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){const uint32_t v=raw[static_cast<size_t>(y)*sprite_max+x];if(v && !dark(v))last_colour=y;}
    for(int y=std::max(0,h-(b.y1-b.ground)-6);y<h;++y)for(int x=0;x<w;++x){
        uint32_t& v=raw[static_cast<size_t>(y)*sprite_max+x];
        if(!dark(v))continue;
        bool colour_above=false;
        for(int k=std::max(0,y-3);k<y;++k){const uint32_t a=raw[static_cast<size_t>(k)*sprite_max+x];if(a && !dark(a))colour_above=true;}
        if(!colour_above || y>last_colour+1)v=0;
    }
    // Keep the whole window (no trimming), so motion inside it is preserved.
    s=Sprite{};
    s.w=w;s.h=h;s.ground=b.ground-b.y0;s.left=out;s.whole=whole && count>0;s.px=raw;
    s.ox0=w;s.oy0=h;
    for(int y=0;y<h;++y)for(int x=0;x<w;++x)if(raw[static_cast<size_t>(y)*sprite_max+x]){
        s.ox0=std::min(s.ox0,x);s.ox1=std::max(s.ox1,x);s.oy0=std::min(s.oy0,y);}
    if(s.ox1<0){s.ox0=0;s.oy0=0;}
}
// Re-extract only when the strip changed. Returns true when the queue changed.
inline bool snapshot(const uint32_t* upper,Queue& q,uint64_t key){
    if(key==q.key)return false;
    const viewer_strip::Strip strip=viewer_strip::read_strip(upper);
    if(!strip.ok){q.key=key;return false;}
    Queue n;n.key=key;
    cut(strip.art,strip.middle,actor_box,n.slot[0]);
    if(n.slot[0].empty()){q.key=key;return false;} // no ring sprite (transition): keep the old queue
    n.count=1;
    for(const Box& b:mini_box){Sprite& s=n.slot[static_cast<size_t>(n.count)];cut(strip.art,strip.middle,b,s);if(!s.empty() && n.count<4)++n.count;}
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
    int law_w=law_card_w; // the Judge card's width; the viewer widens it for a long law (viewer_law::card_width)
    int law_h=law_card_h; // its height; the card after a broken law is higher (viewer_broken::card_h)
    bool deploy=false;
    bool inspect=false;   // the strip shows another unit than the actor
    bool fading=false;    // set by the viewer: the game fades the upper screen, so its colours are not the page's own
    bool dark=false;      // set by the viewer: that fade has reached its end (black, white or switched off)
    unsigned hold=0;      // frames left before an unmatched page is dropped
    // Unit Info opens over a battle: game memory names it one picture before the DS starts to fade the battle's page out.
    // Our panels stay until that fade has ended. A page that does not begin to fade within `leave_wait` pictures, or gets
    // its light back, is simply left.
    unsigned leaving=0;bool left_fading=false;
    static constexpr unsigned leave_wait=4,leave_most=40;
    bool still_leaving(Page seen){
        const bool on=seen==Page::info && page==Page::battle && memory.known && !dark && leaving<leave_most &&
                      (fading || (!left_fading && leaving<leave_wait));
        leaving=on?leaving+1:0;left_fading=on && fading;
        return on;
    }
    // How much of the battle's panels is still there, 0..255: a battle that ends (COMPLETE!, GAME OVER) lets them go in
    // the last pictures of the hold instead of all at once. A gap of a picture or two never shows.
    static constexpr unsigned gone_frames=8;
    int own_opacity() const{return page!=Page::battle || hold>=gone_frames?255:static_cast<int>(hold*255/gone_frames);}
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
    struct MemoryPage {bool known=false;Page page=Page::other;bool privilege_menu=false;
                       bool outside_battle=false;}; // the game's scene word names a place outside the battle module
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
    // no battle page has been seen for battle_gap_frames (the end of a battle: results, map), or until game
    // memory says the battle module was left: the next battle can begin sooner than the frame count.
    bool battle_open=false;unsigned since_battle=0;
    bool preview=false;   // the game's hit/damage preview is on the lower screen
    int preview_dx=0;     // v0.4.3: the preview's shift by the edge mover (DS px; 0 at its DS place)
    uint64_t version=0;   // increments when the queue snapshot changes
    Queue queue;
    bool clan_side=false; // widescreen: the Clan Menu (and the Bazaar) bring their upper page beside the play view
    // v0.4 next: the Clan Menu's sub-pages (Quest List, Quest Report, Loot, Clan Privileges, Laws) cover
    // the parchment but keep the clan page on the upper screen. Once the Clan Menu itself was seen, the
    // clan layout stays while that upper page stays, until the lower screen fades out (leaving the menu:
    // the main menu and maps show the same upper page, so the fade is what ends it).
    bool clan_open=false;
    // law_commence_frames: only a safety limit (the banner lasts ~250 frames; the turns close the card).
    static constexpr unsigned hold_frames=12,slide_frames=6,law_frames=240,law_commence_frames=900,battle_gap_frames=300;
    // `left`: the widened lower screen when the runtime moved HUD pieces (the
    // formation badge is then at its left edge), `left_stride` its width.
    void update(const uint32_t* upper,const uint32_t* lower=nullptr,const uint32_t* left=nullptr,int left_stride=screen_w){
        battle_began=false;
        const bool off=upper && screen_off(upper);
        if(off)hold=0; // the page ends below, at once
        Page seen=off?Page::other:memory.known?memory.page:classify(upper);
        if(memory.known){
            // Pages the viewer does not lay out (clan_side off: the SDL viewer, the standard layout) stay "other".
            if(!clan_side && (seen==Page::clan || seen==Page::bazaar || seen==Page::auction))seen=Page::other;
            if(seen==Page::clan)clan_open=true;
        }else if(seen==Page::other && clan_side){
            if(clan_menu(upper,lower)){seen=Page::clan;clan_open=true;}
            else if(clan_open && clan_upper(upper) && !faded_out(lower))seen=Page::clan; // a Clan Menu sub-page
            else if(bazaar_page(upper))seen=Page::bazaar;
            else if(auction_page(upper))seen=Page::auction;
            else if(viewer_auction::page_dim(upper))seen=Page::auction; // v0.4.0: during the door's fade (no snap)
        }
        if(seen!=Page::clan)clan_open=false;
        const bool leaves=still_leaving(seen);
        if(leaves)seen=Page::battle;
        const bool keep=leaves || (fading && seen==Page::battle && page==Page::battle); // what was read in full light stays until the page ends
        if(seen!=Page::other){
            if(seen==Page::battle && !battle_open){law_waiting=true;battle_began=true;} // a battle (or formation) begins: law_tick
            page=seen;hold=hold_frames;
            // Not in a turn: the height readout sliding over the badge's test points looked like the badge for one frame.
            if(!keep){
            deploy=seen==Page::battle && !(phase_memory && phase.turns) && (deploying(lower) || (left && deploying(left,left_stride)));
            if(seen==Page::battle){
                // Snapshot only a settled strip (2 identical frames: a scroll changes every frame)
                // whose selection is the acting unit (nothing before it in the turn order). The number "01" itself
                // is no safe sign: a big monster in the ring covers part of it.
                const uint64_t key=strip_key(upper);
                if(key==strip)++still;else{strip=key;still=0;}
                inspect=inspecting(upper) || viewer_strip::marks_left(upper)>0;
                if(!fading && !deploy && !inspect && still>=1 && snapshot(upper,queue,key))++version;
            }else inspect=false;
            const std::optional<int> shift=seen==Page::battle?hit_preview_shift(lower,left,left_stride):std::nullopt;
            preview=shift.has_value() && weak_box(upper);
            preview_dx=preview?*shift:0;
            }
        }
        else if(hold>0)--hold;
        else end_page();
        if(page==Page::battle){battle_open=true;since_battle=0;}
        else if(battle_open && (++since_battle>=battle_gap_frames || (memory.known && memory.outside_battle)))battle_open=false;
        law_tick(law_waiting && seen==Page::battle &&
                 (battle_height_visible(lower) || battle_height_visible(left,left_stride)));
        if(page==Page::info || page==Page::clan || page==Page::bazaar || page==Page::auction){if(slide<slide_frames)++slide;}
        else slide=0;
    }
    // The upper screen is switched off (white): the game starts again after a soft reset. Its memory still
    // says "battle" for some 70 pictures, but the DS shows nothing, so nothing of ours may stand there.
    // See Restart for both screens.
    static bool screens_off(const uint32_t* upper,const uint32_t* lower){return screen_off(upper) && screen_off(lower);}
    static bool screen_off(const uint32_t* upper){
        if((upper[0]&0xf0f0f0u)!=0xf0f0f0u)return false;
        return std::all_of(upper,upper+screen_w*screen_h,[&](uint32_t p){return ((p^upper[0])&0xffffffu)==0u;});
    }
    void end_page(){page=Page::other;hold=0;page_card=false;deploy=false;inspect=false;preview=false;preview_dx=0;
                    queue=Queue{};++version;}
};

// A soft reset (L+R+Start+Select): both DS screens are switched off (white, about 82 pictures), then black (26), then the
// first logo. Game memory still names the old page for a while (the Bazaar 72 pictures, Unit Info 10), and our pages keep
// their last picture through a dark screen, as they do between two of the game's own. So from the white on nothing of
// ours is drawn, and the window forgets every page, until the game draws a picture again: then a page that is really
// open is read anew, like the first one after the start. One screen in one colour only is no reset.
struct Restart {
    bool on=false;
    static bool plain(const uint32_t* p){
        return std::all_of(p,p+screen_w*screen_h,[&](uint32_t c){return ((c^p[0])&0xffffffu)==0u;});}
    bool update(const uint32_t* upper,const uint32_t* lower){
        on=Tracker::screens_off(upper,lower) || (on && plain(upper) && plain(lower));
        return on;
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
    bool queue=false;           // draw the turn queue
    int ds=0;                   // screen px per DS px, x1000 (battlefield grid)
    int mini=1;                 // queue sprite scale (whole screen px per DS px)
    std::array<QueuePlace,queue_slots> place{};
    Rect lip;                   // stepped blue lip (DS grid)
    int lip_x=0,lip_y=0,lip_w=0; // lip in DS units relative to main
    int lip_more=0;              // while its length changes: window pixels its right end stands beyond `lip_w`
    int marker_cx=0,browse_cx=-1; // marker centres x (screen px): the actor, the unit being looked at
    std::array<uint32_t,3> tone{}; // colours of the second marker
    Rect queue_area;            // everything the queue covers (not a touch area)
    Rect helm;                  // Judge helm plate (click toggles the law panel)
    Rect law;                   // objective/law panel (w==0 when closed)
    Rect law_home;              // where the Judge card sits when open (battle; the window slides it from the top)
    int law_w=law_card_w,law_h=law_card_h; // the card's own size (DS px)
    int64_t law_drop=0;         // how far below its first place it would open now (CardPlace)
    Rect law_tab;               // v0.4.3 gap 6: the narrow objective/law tab beside the privilege list (h: from w)
    Rect cover;                 // a viewer panel laid over the battlefield (battle Unit Info): its clicks are the viewer's
    std::array<Rect,2> panels{}; // the placement card and its box (dev_window_roster.hpp): not touch areas
    bool on_panel(int x,int y) const{return panels[0].contains(x,y) || panels[1].contains(x,y);}
    Rect wide;                  // widescreen battle frame (w==0 when not wide); base.main = its middle 256 DS px
    // A page is up outside a battle (info, Clan, Bazaar): the game's pieces stay at their DS places (moves_edge_cards),
    // so a tap maps 1:1 inside the middle 256 DS px and the 16:9 side strips are not the touch screen (review, Dec 12:
    // without this a tap in a strip reached the game's edge column through the battle edge rule).
    bool pieces_in_place=false;
    Rect anchor;                // what the queue, helm and law panel attach to (wide frame or main)
};

// Layout constants in DS units (relative to the battlefield's top-left).
constexpr int lip_row=26;      // lip top row (just under the height readout)
constexpr int helm_x=201,helm_y=0,helm_size=19; // right edge 3 DS px left of Back (x 223); v0.4: 19 (was 13)

// ws6 (2026-11-28): the widened frame is shown whenever the runtime has one
// (its width gate decides: battle scenes, from the story intro on), not only on
// battle pages, so a battle never opens in 4:3 and jumps to 16:9 later. Not while
// I/R3 shows the top screen beside the play view outside a battle, and (since the
// v0.4.3 removal) the old side columns are gone. The runtime moves edge-anchored 3D cards under
// the same rule (dev_window_wide_hud).
// v0.4 (owner: "when we select menus that slide out during battles, I don't think we should shift
// the battle screen"): inside a battle (Unit Info and the other pages opened from it included) the
// 16:9 battlefield keeps its size and place; pages slide in over its right side instead.
inline bool battle_view(const Tracker& t,int wide_w){return wide_w>screen_w && t.battle_open;}
// v0.4.3 (owner, Dec 12: "old menus were flashing ... You must remove those not just patch over"): in widescreen the
// redesigned cards own the info, Clan and Bazaar pages. The old side column (the game's top screen in a gold frame
// beside a shrunken 4:3 play view, or laid over the battlefield) and the old Clan column are gone: a frame without a
// card shows the game's own 16:9 screen. The Auction House's v0.4.0 column was the last one (owner, Dec 12: "You
// redesign it"); its card is viewer_auction_house (dev_auction_house.hpp). v0.4.3 (decision 3 "Delete"): the
// non-widescreen developer layouts are gone too, and a page on a 4:3 wide-gate frame shows the game's own screen, so
// no side column is laid out any more (owner: remove old menus, don't mask them).
inline bool shows_wide(const Tracker& t,bool info,int wide_w){
    return wide_w>screen_w && (battle_view(t,wide_w) ||
                               !(info && t.page!=Page::battle));
}
// What a page of ours is doing, as far as the places of the game's pieces depend on it.
struct PageState {
    bool is_reserved = false;     // the game is in a visit that a page of ours shows
    bool is_on_screen = false;    // the page is up, or the page guard keeps its picture
    bool has_player_left = false; // the visit is over, and the game only has not cleared it yet
};
// The `page_layout` of moves_edge_cards. Only what is really shown may change the answer. A visit outlives its page:
// until the Shop's was cleared the pieces kept their DS places, and the menu that comes back stood for one picture in the
// strip beside the DS screen, where nobody sees it on the DS. A page that is only away for a moment, between two pages of
// one visit, keeps them: the next one reads the game's pieces there.
inline bool page_needs_ds_places(const PageState& page) {
    return page.is_reserved && (page.is_on_screen || !page.has_player_left);
}
// Whether the runtime moves the game's edge-anchored cards to the 16:9 edges (dev_window_wide_hud).
// `page_layout`: a merchant/unit tracker page is up (shop list, fitting room, Unit Info). Outside battles the cards
// on such pages read the game's pieces at their DS places, so they stay there (the picture around them is 16:9). Inside a battle the 16:9 field
// stays put under the page, so the cards stay at the edges too. Without this, battle Unit Info's
// UNIT MENU card ended at the old 4:3 edge, cut off in mid-air (owner, 2026-12-01: a regression
// since the field stopped moving, b2b1603).
inline bool moves_edge_cards(const Tracker& t,bool info,int wide_w,bool page_layout){
    // The Bazaar, Clan, Item List and Unit Info cards read the game's own pieces at their DS places while such a page
    // is up (t.slide>0), so the runtime keeps them there exactly as when the old side column was shown; only the
    // picture around them is now 16:9 (owner, Dec 12; main PC build 41: moving them cut the Bazaar card's names
    // and pills and the Item List's footer pills).
    const bool page_up=t.slide>0 && !battle_view(t,wide_w);
    return shows_wide(t,info,wide_w) && !page_up && (!page_layout || battle_view(t,wide_w));
}

// v0.4.1 (owner: "we should keep it all relative"): the area every single-screen layout is
// computed in: the largest 16:9 rectangle of the window, centred (16:10 and taller windows get thin
// bars, as the 16:9 battlefield always had). Every drawn element's size is then a fixed share of the
// game picture's at any window size, in a window or full screen.
inline Rect layout_box(int w,int h){return viewer_layout::fit_aspect(0,0,w,h,16,9);}
// Where the widened picture goes. 16:9 is 341.33 DS pixels wide and the picture has 342, so its own shape left one
// or two black rows above and below it in a 16:9 window. A picture less than one DS pixel off 16:9 takes the 16:9 box,
// the same one our cards are laid out in.
inline Rect wide_box(int w,int h,int wide_w){
    const int off=wide_w*9-screen_h*16; // in ninths of a DS pixel
    return off>-9 && off<9?layout_box(w,h):viewer_layout::fit_aspect(0,0,w,h,wide_w,screen_h);
}

inline int ds_to_px(const Plan& p,int v){return static_cast<int>(static_cast<int64_t>(v)*p.ds/1000);}

// v0.4 (owner, Judge card option 2): the card at the battlefield's own scale, right-aligned under
// the Judge button. The height readout (top-left, rows 0..12) stays clear because the card starts
// below the button's row; when the turn queue reaches under the card, the card moves down below
// the queue (both stay visible). The card never makes the battlefield move.
// v0.4.3 gap 6 (owner choice B, Dec 8): beside the game's "Select a clan privilege." list the full card
// (222 DS px) does not fit; the objective and law show as a narrow tab (viewer_law::render_tab,
// law_tab_w px wide, drawn at law_tab_pct % of the battlefield's scale) right-aligned under the Judge
// button, only when it clears the list (which ends near DS x 209 of the middle 256).
//
// An open card keeps its place. The label under the queue has another width with every turn: the card stood below
// "White Mage", jumped 31 DS px up when "Thief" came, and back down with the next menu. Now it stays where it opened, and
// only if a wider label comes to it does it glide down, eased, as far as it must.
struct CardPlace {
    int64_t drop=0;     // thousandths of a DS px below the first place
    bool open=false;
    static int64_t units(const Plan& p,int px){return p.ds>0?(int64_t{px}*1000000+p.ds/2)/p.ds:0;}
    static int pixels(const Plan& p,int64_t u){return static_cast<int>((u*p.ds+500000)/1000000);}
    // Once per game frame, after the slide's step. `target`: Plan::law_drop.
    void step(unsigned slide,int64_t target){
        if(slide==0){open=false;return;}
        if(!open){open=true;drop=target;return;}
        if(target>drop)drop=std::min(target,drop+std::max<int64_t>(1000,(target-drop+2)/3));
    }
    // `first`: the card's place before the label moved it. The plan then has the place the card really has.
    void hold(Plan& p,int first) const{
        p.law_drop=units(p,p.law_home.y-first);
        if(!open || p.law_home.w<=0)return;
        p.law_home.y=first+pixels(p,drop);
        if(p.law.w>0)p.law.y=p.law_home.y;
    }
};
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
    const int lw=std::min(a.w-ds_to_px(p,2),ds_to_px(p,p.law_w)),lh=lw*p.law_h/p.law_w;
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
    Plan p;p.law_w=t.law_w;p.law_h=t.law_h;
    w=std::max(0,w);h=std::max(0,h);
    p.base=viewer_layout::plan(w,h,info);
    // v0.4.3 (decision 3): I/R3 in widescreen is the classic view (both DS screens, drawn before this plan is used).
    if(t.slide>0){p.base.info={};p.base.info_on_top=false;} // a card owns the page: I/R3 adds no second top screen
    if(shows_wide(t,info,wide_w)){
        // Widescreen battle: the whole widened frame at the native pixel scale;
        // the middle 256 DS pixels are the guest's screen (touch, preview, chips).
        p.wide=wide_box(w,h,wide_w);
        const int extra=(wide_w-screen_w)/2;
        p.base.main={p.wide.x+static_cast<int>(static_cast<int64_t>(p.wide.w)*extra/wide_w),p.wide.y,
                     static_cast<int>(static_cast<int64_t>(p.wide.w)*screen_w/wide_w),p.wide.h};
        p.pieces_in_place=t.slide>0 && !battle_view(t,wide_w);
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
    if(t.deploy || t.queue.count==0){place_law(p,law_shown,law_tab);return p;}
    // Turn queue: fixed windows at a whole-pixel scale, each window's ground row
    // on the lip under the readout (the units keep their own motion inside).
    p.queue=true;
    p.mini=std::max(1,(m.h+400)/800);
    const int lip_top=a.y+ds_to_px(p,lip_row);
    int x=a.x+ds_to_px(p,1);
    int right=x,next=x,reach=x,top=lip_top;
    const int home=x;
    for(int i=0;i<t.queue.count;++i){
        const Sprite& s=t.queue.slot[static_cast<size_t>(i)];
        if(i==5){ // the unit that acted: the marker goes over from its centre to the new one's
            p.place[5]={home-s.left*p.mini,lip_top-s.ground*p.mini};
            const int was=home+(s.ox0+s.ox1+1-2*s.left)*p.mini/2;p.marker_cx=was+(p.marker_cx-was)*t.queue.shift/mini_step;
            if(!s.empty() && s.alpha>0){reach=std::max(reach,p.place[5].x+(s.ox1+1)*p.mini);top=std::min(top,p.place[5].y+s.oy0*p.mini);}
            break;
        }
        const QueuePlace place{x-(s.left+(i>0?t.queue.shift:0))*p.mini,lip_top-s.ground*p.mini};
        p.place[static_cast<size_t>(i)]=place;
        if(i==0)p.marker_cx=x+(s.ox0+s.ox1+1-2*s.left)*p.mini/2;
        if(!s.empty() && s.alpha>0){
            reach=std::max(reach,place.x+(s.ox1+1)*p.mini);top=std::min(top,place.y+s.oy0*p.mini);
            // Where the figure ends once the scroll has not begun (`right`), and once it is over (`next`).
            const int end=x+(s.ox1+1-s.left)*p.mini;
            if(i<4)right=std::max(right,end);
            if(i!=1)next=std::max(next,i==0?end:end-mini_step*p.mini);
        }
        x+=(i>0?std::min(s.w-2*s.left,mini_step):s.w-2*s.left)*p.mini;
    }
    if(t.queue.browse>=0){p.browse_cx=a.x+ds_to_px(p,1)+t.queue.browse*p.mini;p.tone=t.queue.tone;}
    // The lip ends just after the last sprite; while the figures scroll it goes over to its next length with them.
    // At a turn's end the last figure comes in after the scroll: the lip follows that one.
    // It is a whole number of DS pixels long before and after; in between it grows by window pixels, not in DS steps.
    const auto length=[&](int end){return std::max(16,static_cast<int>(static_cast<int64_t>(end-a.x)*1000/std::max(1,p.ds))+2);};
    int part=0,whole=1;
    if(t.queue.count==static_cast<int>(queue_slots)){if(!t.queue.slot[4].empty()){part=t.queue.slot[4].alpha;whole=255;}}
    else if(t.queue.shift>0){part=t.queue.shift;whole=mini_step;}
    const int width_ds=length(part>=whole?next:right);
    if(part>0 && part<whole)p.lip_more=(ds_to_px(p,length(next)+2)-ds_to_px(p,width_ds+2))*part/whole;
    p.lip_x=0;p.lip_y=lip_row;p.lip_w=width_ds;
    p.lip={a.x,lip_top,ds_to_px(p,width_ds+2)+p.lip_more,ds_to_px(p,4)};
    p.queue_area={a.x,top,std::max(p.lip.w,reach-a.x),p.lip.y+p.lip.h-top};
    place_law(p,law_shown,law_tab);
    return p;
}

// Queue figures in drawing order: the fading ones first, the others over them.
template<class F> inline void each_figure(const Queue& q,F draw){
    for(int pass=0;pass<2;++pass)for(int i=0;i<q.count;++i){const int a=q.slot[static_cast<size_t>(i)].alpha;if(a>0 && (a<255)==(pass==0))draw(i);}
}
// `over` at `alpha` (0..255) over `under`.
inline uint32_t faded(uint32_t over,uint32_t under,int alpha){
    uint32_t out=0;
    for(int k=0;k<24;k+=8)out|=static_cast<uint32_t>((static_cast<int>((over>>k)&255u)*alpha+static_cast<int>((under>>k)&255u)*(255-alpha)+127)/255)<<k;
    return out;
}
// The same on a see-through layer that is laid on the game picture later (top byte = opacity:
// 0 nothing drawn yet, 255 solid). Laying the result on any ground looks as if `under` and then
// `over` had been faded onto that ground: two figures that swap places are both seen.
inline uint32_t laid(uint32_t over,uint32_t under,int alpha){
    if(alpha>=255)return 0xff000000u|(over&0xffffffu);
    alpha=std::max(0,alpha);
    const int rest=static_cast<int>(under>>24)*(255-alpha),total=alpha*255+rest;
    if(total<=0)return 0;
    uint32_t out=static_cast<uint32_t>((total+127)/255)<<24;
    for(int k=0;k<24;k+=8)out|=static_cast<uint32_t>((static_cast<int>((over>>k)&255u)*alpha*255+static_cast<int>((under>>k)&255u)*rest+total/2)/total)<<k;
    return out;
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
            // The map beside a moved control can lie over that control's old place: as in a battle, no tap then (left of
            // the Main Menu over the world map a click on bare map chose the row the game has there).
            if(g.scene)return x>=0 && x<screen_w && !old_control(L,x,y)?x:-1;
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
    if(p.queue_area.contains(px,py) || p.helm.contains(px,py) ||
       p.law.contains(px,py) || p.cover.contains(px,py) || p.on_panel(px,py))return {};
    if(p.wide.w>0 && p.pieces_in_place){
        if(!p.base.main.contains(px,py))return {};
        return viewer_layout::to_stacked(p.base,px,py);
    }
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
// Whether a click at (px,py) reaches the game only through the edge rule above (the window then
// ignores a second such click within a short time, so a double click cannot confirm an edge tile).
inline bool edge_point(const Plan& p,int px,int py,const UiLayout* ui){
    if(p.wide.w<=0 || p.pieces_in_place || !ui || !ui->valid || !p.wide.contains(px,py) || p.queue_area.contains(px,py) ||
       p.helm.contains(px,py) || p.law.contains(px,py) || p.cover.contains(px,py) || p.on_panel(px,py) || (p.base.info_on_top && p.base.info.contains(px,py)))return false;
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
    if(p.queue_area.contains(px,py) || p.law.contains(px,py) || p.cover.contains(px,py) || p.on_panel(px,py))return false; // viewer panels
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
        const auto bar=[&](int from,int to,int row,uint32_t rgb){ // both ends in DS units; every end but the left one moves with `lip_more`
            const int x0=m.x+ds_to_px(p,from)+(from>0?p.lip_more:0),x1=m.x+ds_to_px(p,to)+p.lip_more,y0=m.y+ds_to_px(p,row),y1=m.y+ds_to_px(p,row+1);
            if(x1>x0 && y1>y0)f(Rect{x0,y0,x1-x0,y1-y0},rgb);
        };
        bar(0,L+2,y,c_outline);
        bar(0,L-1,y+1,c_high);bar(L-1,L+1,y+1,c_edge);
        bar(0,L-2,y+2,c_fill);bar(L-2,L,y+2,c_edge);
        bar(0,L-1,y+3,c_outline);
        if(p.browse_cx>=0){ // the gold marker's shape in the name bubble's colours under the unit being looked at; it comes out from behind the gold one
            const int bx=static_cast<int>(static_cast<int64_t>(p.browse_cx-m.x)*1000/std::max(1,p.ds));
            for(int i=0;i<3;++i){
                cell(bx-i-1,y+i,1,1,p.tone[0]);cell(bx+i+1,y+i,1,1,p.tone[0]);
                cell(bx-i,y+i,2*i+1,1,p.tone[i<2?1:2]);
            }
        }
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
