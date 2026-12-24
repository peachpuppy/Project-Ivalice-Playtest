#pragma once
/* Widescreen battle HUD: which screen-space 3D cards move to the widened edges.
 * Pure function (no melonDS types), so the grouping can be unit-tested with
 * polygon boxes measured from IVALICE_DEV_POLY_DUMP. Presentation only.
 *
 * Cards are boxes in middle-256 DS pixels (inclusive), exactly where the DS draws
 * them (dev_wide_clip.hpp). Boxes quoted from dumps made before Dec 21, 2026 (v0.4.7)
 * are one less at every edge right of the screen centre: the renderer drew those
 * edges one pixel too far left. Cards within 2 px of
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
#include <cstdlib>
#include <cstdint>
#include <numeric>

namespace dev_ui {

// pointer: the battle tile pointer (set by the caller from the polygon's shape and
// texture). It is drawn at HUD depth over its tile, never joins a group and never
// moves: when it touched the height readout it was moved left with it by one side
// width (961-60 report, Pearls Move frame 10720; polygon dump on 961-72).
// tex: the polygon's texture identity (0 = untextured or unknown), set by the caller;
// slices of one bar share it.
struct Card {int x0,y0,x1,y1;bool pointer=false;uint32_t tex=0;bool clear=false,deep=false;int z=0;}; // clear: see-through; deep: farther than every display; z: its nearest depth
constexpr int display_depth=1000000; // displays end at about 580,000 (portraits, preview cards), haze starts at 1,310,208
// Every letter is a card. The question after the credits ("If you return to the title screen without saving, ...")
// brought the Save page to 257, and with room for 256 the last one, half of the B button, stayed behind.
constexpr int max_cards=512;
constexpr int bar_core_width=193; // one polygon this wide is a bar's middle slice (cards are <= ~130)

inline bool near(const Card& p,const Card& q){
    return p.x0<=q.x1+2 && q.x0<=p.x1+2 && p.y0<=q.y1+2 && q.y0<=p.y1+2;
}

// A large picture that stands tilted is no display and belongs to no edge. "VIOLATION!" swings away around its left end, and
// the corners of its picture (256 x 64) came to the screen's edge: the word jumped 43 px to the left for six frames. Small
// tilted pieces stay with the display they are on. `x`,`y`: the corners; `c`: the box around them.
constexpr int tilted_from=130;
template<class X,class Y> inline bool tilted(const Card& c,int corners,X x,Y y){
    if(std::max(c.x1-c.x0,c.y1-c.y0)+1<=tilted_from)return false;
    for(int v=0;v<corners;++v){
        const int px=x(v),py=y(v);
        if((px!=c.x0 && px!=c.x1+1) || (py!=c.y0 && py!=c.y1+1))return true;
    }
    return false;
}

struct Result {
    std::array<int,max_cards> dx{};    // per card: -extra, 0 or +extra
    std::array<bool,max_cards> bar{};  // per card: part of a full-width bar (stays)
    std::array<int,max_cards> root{};  // per card: group id (index of its first card)
    std::array<int,max_cards> follow{}; // per bar middle slice: 1 = left end follows a card moved left, 2 = right end follows a card moved right
};

// A bar's middle slice: wide AND spanning the screen (both old edges within 8 px,
// e.g. the Attack header 6..249 and Commence) or already running past an old
// edge by more than a column (objective banner 44..283). ws6: a wide dialogue box that only touches one
// edge (Wood Village tavern, 36..254) is a card, not a bar, so it moves with its
// portrait (961-81 left the box at the old edge and moved only the portrait's
// top piece, which showed as a cropped copy in the corner).
inline bool bar_core(const Card& c){
    return c.x1-c.x0+1>=bar_core_width && ((c.x0<=8 && c.x1>=248) || c.x0<0 || c.x1>256);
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
// a bar. Its shift then changes by at most ease_step px per frame (dev_ui_glide.hpp), so a group
// whose edge rule flips while it slides (the banner reaching its rest across both edges) glides into
// place instead of jumping. Once its shift is 0 the bar rule takes over.
struct Moved {
    int x0=0,y0=0,x1=-1,y1=-1; // DS place
    uint32_t tex=0;
    int dx=0;     // its shift now
    int target=0; // the shift it is going to
    int waited=0; // for so many frames plan() has wanted another target than this one
};
struct Memory {std::array<Moved,max_cards> card{};int n=0;}; // every textured card of the previous frame, also those at 0
constexpr int letter_side=16,letter_area=letter_side*letter_side;
constexpr int patient_frames=8; // a window that only passes is gone again by then
constexpr int ease_step=8; // DS px per frame: the side width (43) in about six frames
// The moved card `c` continues (index into moved), or -1.
inline int continued(const Card& c,const Moved* moved,int moved_n){
    if(!c.tex || !moved)return -1;
    for(int k=0;k<moved_n;++k){
        const Moved& m=moved[k];
        if(m.dx && m.tex==c.tex && c.x0<=m.x1 && m.x0<=c.x1 && c.y0<=m.y1 && m.y0<=c.y1)return k;
    }
    return -1;
}
// A line of text on a page whose panel is no card of ours (the description of a place under the big world map). It begins
// at column 8, and the empty half of its last letter's tile can reach past the DS edge. That is not standing at the
// edge: the line went 43 columns to the right and hung out of its panel. Returns true for each group (by its root) that
// consists of letters only and is as wide as a bar.
inline std::array<bool, max_cards> page_wide_text(const Card* cards, int count, const Result& result,
                                                  const std::array<Card, max_cards>& group_box) {
    std::array<bool, max_cards> is_text{};
    for (int root = 0; root < count; ++root) {
        const Card& box = group_box[static_cast<size_t>(root)];
        const bool is_empty = box.x0 > box.x1; // no card belongs to it: its limits are the largest and smallest numbers
        is_text[static_cast<size_t>(root)] = !is_empty && box.x1 - box.x0 + 1 >= bar_core_width;
    }
    for (int k = 0; k < count; ++k) {
        const Card& card = cards[k];
        const bool letter = card.tex && card.x1 - card.x0 < letter_side && card.y1 - card.y0 < letter_side;
        if (!letter) {
            is_text[static_cast<size_t>(result.root[static_cast<size_t>(k)])] = false;
        }
    }
    return is_text;
}
inline bool continues_moved(const Card& c,const Moved* moved,int moved_n){return continued(c,moved,moved_n)>=0;}
// A page's panel that comes up from below and goes back there (Current Quests: 1..253, 132 rows, at rest in rows 28 to
// 159) passes behind the two footers, Sort on the left and Back on the right (from row 173). Whichever it met joined its
// group and stood 43 columns too far in until the panel had passed (9119 to 9124, 9245). The game lays the footers out
// nearer than all of the page, so that depth tells them apart. Returns the farthest depth of the footers, or 0 when there
// is no such panel. A panel too high to stand between the page's tabs and the footers is no passing one: 0 as well.
// Rumors and Notices of the Pub: the text panel, 4..251, rests on Back alone and went to the right edge with it, 43 columns
// from its header's middle (9300). The header is cut from the same picture but lies nearer than Back, so a panel is only what
// follows piece on piece in depth (at most 10,240 apart within one; 34,816 from the panel to the header). Its letters lie
// between the two, farther than every footer (478,720 against 472,576), and stay with it.
constexpr int page_panel_rows=150,footer_top=160,panel_depth_step=16384;
inline int footers_before_panel(const Card* cards,int n,const std::array<bool,max_cards>& bar){
    const auto same=[&](int a,int b){return cards[a].tex && (cards[a].tex&0xffffu)==(cards[b].tex&0xffffu);};
    const auto beside=[&](int l,int r){return !bar[static_cast<size_t>(l)] && !bar[static_cast<size_t>(r)] && same(l,r) &&
        cards[l].y0==cards[r].y0 && cards[l].y1==cards[r].y1 && cards[r].x0==cards[l].x1+1;};
    for(int m=0;m<n;++m){
        if(cards[m].x1-cards[m].x0+1<bar_core_width)continue;
        int left=-1,right=-1;
        for(int k=0;k<n;++k){if(beside(k,m) && cards[k].x0<=4)left=k;if(beside(m,k) && cards[k].x1>=251)right=k;}
        if(left<0 || right<0)continue;
        int top=cards[m].y0,bottom=cards[m].y1,nearest=cards[m].z,front=0;
        int farthest=nearest;
        for(bool more=true;more;){ // piece on piece
            more=false;
            for(int k=0;k<n;++k){const int z=cards[k].z;
                if(!same(k,m) || (z>=nearest && z<=farthest) || z<nearest-panel_depth_step || z>farthest+panel_depth_step)continue;
                nearest=std::min(nearest,z);farthest=std::max(farthest,z);more=true;}
        }
        for(int k=0;k<n;++k)if(same(k,m) && cards[k].z>=nearest && cards[k].z<=farthest){top=std::min(top,cards[k].y0);bottom=std::max(bottom,cards[k].y1);}
        if(bottom-top+1>page_panel_rows)continue;
        for(int a=0;a<n;++a){ // a footer stands at one edge; Back is built from two pieces side by side, the quest page's left one from four
            const Card& c=cards[a];
            if(c.pointer || bar[static_cast<size_t>(a)] || !c.tex || c.y0<footer_top || c.y1<177 || c.z>=nearest || same(a,m) || (c.x0<=3)==(c.x1>=253))continue;
            front=std::max(front,c.z);
            for(int b=0;b<n;++b)if(cards[b].z<nearest && (beside(a,b) || beside(b,a)))front=std::max(front,cards[b].z);
        }
        if(front)return front;
    }
    return 0;
}
// `cards[0..n)`; `extra` = side width in DS px; `moved[0..moved_n)`: the textured cards of
// the previous frame (glide), or none.
// Haze over the whole scene is not a display. The final battle's map draws a see-through cloud layer in front of
// everything, widened to 16:9 (dump frames 9800, 9900 and 10700: one picture at depth 1310208, whole or cut into
// up to ten pieces around a message). As a card it touched every display and none of them moved to the edges.
// Marked in `haze`: see-through pieces of one picture at one depth that together pass both old side edges and are
// at least 150 rows tall. The arena's layer (depth 2659840, dump frames 10600 and 11600) is not widened and ends at the
// old edges: there it counts as well when it lies deeper than every display.
inline bool find_haze(const Card* cards,int n,std::array<bool,max_cards>& haze){
    haze.fill(false);n=std::min(n,max_cards);bool any=false;
    for(int k=0;k<n;++k){
        const Card& c=cards[k];
        if(!c.clear || !c.tex || c.pointer || haze[static_cast<size_t>(k)])continue;
        Card g=c;
        for(int j=0;j<n;++j)if(cards[j].clear && cards[j].tex==c.tex)
            g={std::min(g.x0,cards[j].x0),std::min(g.y0,cards[j].y0),std::max(g.x1,cards[j].x1),std::max(g.y1,cards[j].y1)};
        const bool past=g.x0<0 && g.x1>255,up_to=c.deep && g.x0<=0 && g.x1>=254;
        if((!past && !up_to) || g.y1-g.y0+1<150)continue;
        for(int j=0;j<n;++j)if(cards[j].clear && cards[j].tex==c.tex)haze[static_cast<size_t>(j)]=any=true;
    }
    return any;
}
// A tile of a picture that goes on below row `last`: same palette, inside its columns, the next row, and so on. The tip
// of a viera's ear reaches into the ability's name bar, as one tile over the bar's lower edge (arena, 11600) or as a whole
// tile inside its rows with the ear on two narrower ones below (12440). Taken for a part of that bar it stayed behind.
// Tiles of one picture lie close together in depth (at most 8,192 apart in portraits). A letter of a description can have a
// letter of a footer exactly below it, but on another layer, 53,248 or more away: it is no part of that letter.
constexpr int picture_depth_step=16384;
inline bool is_next_tile_below(const Card& tile, const Card& below) {
    // A window that shrinks away leaves pieces without height. The row below such a piece is its own first row, so it
    // would be the next tile of itself. (v0.4.7 looked for it again and again until the stack was full.)
    const bool has_height = below.y1 >= below.y0;
    const bool same_picture = ((below.tex ^ tile.tex) & 0xffffu) == 0;
    const bool same_layer = std::abs(below.z - tile.z) <= picture_depth_step;
    const bool inside_columns = below.x0 >= tile.x0 && below.x1 <= tile.x1;
    return has_height && same_picture && same_layer && inside_columns && below.y0 == tile.y1 + 1;
}
// For every card the last row of the picture that goes on below it, tile after tile; no_row if nothing does. All cards
// at once and from the bottom up, so that each looks only at its own next tiles: asked for one card and one bar at a time,
// a list full of small tiles took three seconds for one picture.
constexpr int no_row = INT_MIN;
inline std::array<int, max_cards> last_rows_below(const Card* cards, int count) {
    count = std::min(count, max_cards);
    std::array<int, max_cards> from_the_bottom{};
    std::iota(from_the_bottom.begin(), from_the_bottom.begin() + count, 0);
    std::sort(from_the_bottom.begin(), from_the_bottom.begin() + count,
              [&](int a, int b) { return cards[a].y1 > cards[b].y1; });
    std::array<int, max_cards> last_row;
    last_row.fill(no_row);
    for (int done = 0; done < count; ++done) {
        const int k = from_the_bottom[static_cast<size_t>(done)];
        const Card& tile = cards[k];
        const bool can_be_a_tile = tile.tex && !tile.clear && !bar_core(tile); // a portrait is never see-through
        for (int earlier = 0; can_be_a_tile && earlier < done; ++earlier) { // a next tile ends lower, so it is done already
            const int next = from_the_bottom[static_cast<size_t>(earlier)];
            if (is_next_tile_below(tile, cards[next])) {
                int& row = last_row[static_cast<size_t>(k)];
                row = std::max({row, cards[next].y1, last_row[static_cast<size_t>(next)]});
            }
        }
    }
    return last_row;
}
// The attack preview: the attacker's card and portrait, the HIT arrow with its numbers, the target's card and portrait.
// A wide portrait touches the arrow; the three were then one group over the whole width, which stayed in the middle, and
// jumped 43 columns when a card slid out of its reach (Asp 11865-11913, arena 13140-13240). The game lays them out in
// depth, one behind the other: left card, arrow, right card (dumps 11600, 12440 and 13140). Known by the arrow: a head
// and two pieces of shaft side by side. The word on it is part of its picture, so its place depends on the language:
// it begins at column 66 (HIT), 72 (ACIERTO) or 74 (CHANCES). part: 1 left, 2 arrow, 3 right, 0 anything else.
constexpr int preview_near=100000; // the preview lies between this depth and display_depth; bars, buttons and texts lie nearer
inline bool preview_parts(const Card* cards,int n,std::array<uint8_t,max_cards>& part){
    n=std::min(n,max_cards);
    const auto in=[](int v,int a,int b){return v>=a && v<=b;};
    const auto z_of=[](const Card& c){return c.z>=preview_near && c.z<display_depth;};
    const auto same=[](const Card& a,const Card& b){return ((a.tex^b.tex)&0xffffu)==0;}; // palette and format
    int far=0,close=0,top=0;
    for(int k=0;k<n && !far;++k){
        const Card& a=cards[k]; // the shaft's left piece
        if(!a.clear || !a.tex || !z_of(a) || !in(a.x0,60,80) || !in(a.x1-a.x0,55,56))continue;
        const Card *b=nullptr,*h=nullptr;
        for(int j=0;j<n;++j){
            const Card& c=cards[j];
            if(!c.clear || !same(a,c) || !z_of(c))continue;
            if(c.x0==a.x1+1 && in(c.x1-a.x0,86,87) && c.y0==a.y0 && c.y1==a.y1)b=&c;
            else if(in(c.x0-a.x0,87,88) && in(c.x1-a.x0,115,116) && c.y0<=a.y0 && c.y1>=a.y1)h=&c;
        }
        if(!b || !h)continue;
        far=std::max({a.z,b->z,h->z});close=std::min({a.z,b->z,h->z});top=h->y0;
    }
    if(!far)return false;
    int right=0; // the target's panel: the farthest see-through piece of its size in front of the arrow
    for(int k=0;k<n;++k){const Card& c=cards[k];
        if(c.clear && c.tex && z_of(c) && c.z<close && c.x1-c.x0+1>=20 && c.y1-c.y0+1>=30 && c.x0>=120)right=std::max(right,c.z);}
    for(int k=0;k<n;++k){const Card& c=cards[k];
        // The hour badge and Back share these depths at times: the arrow's own pieces stand on it or right below.
        const bool here=c.x0>=60 && c.x1<=200 && c.y0>=top-4 && c.y1<=top+44;
        part[static_cast<size_t>(k)]=static_cast<uint8_t>(!z_of(c)?0:c.z>far?1:c.z<=right?3:here?2:0);}
    return true;
}
// A bar can be drawn in strips, one above the other. Only a card as tall as all of them stands beside the bar's end:
// "Back" slides past the lower corner of the description's panel in the Shop, and the panel must not follow it.
inline bool is_as_tall_as_bar(const Card& card, const Card& bar, const Card* cards, int count) {
    constexpr int margin = 2;
    int top = bar.y0;
    int bottom = bar.y1;
    for (bool has_grown = true; has_grown;) {
        has_grown = false;
        for (int k = 0; k < count; ++k) {
            const Card& strip = cards[k];
            const bool same_columns = strip.x0 == bar.x0 && strip.x1 == bar.x1;
            const bool touches = strip.y0 <= bottom + 1 && strip.y1 >= top - 1;
            if (same_columns && touches && (strip.y0 < top || strip.y1 > bottom)) {
                top = std::min(top, strip.y0);
                bottom = std::max(bottom, strip.y1);
                has_grown = true;
            }
        }
    }
    return card.y0 <= top + margin && card.y1 >= bottom - margin;
}

// The game builds a button or a panel from a left end, a middle and a right end, cut from one picture and side by side.
// The whole of it, found from any of its pieces.
inline Card with_its_side_pieces(const Card* cards, int count, const Card& piece) {
    Card whole = piece;
    for (bool has_grown = true; has_grown;) {
        has_grown = false;
        for (int k = 0; k < count; ++k) {
            const Card& next = cards[k];
            const bool same_picture = ((next.tex ^ piece.tex) & 0xffffu) == 0;
            const bool same_rows = next.y0 == piece.y0 && next.y1 == piece.y1;
            const bool is_beside = next.x1 == whole.x0 - 1 || next.x0 == whole.x1 + 1;
            const bool makes_it_wider = next.x0 < whole.x0 || next.x1 > whole.x1; // a piece can have no width at all
            if (same_picture && same_rows && is_beside && makes_it_wider && !bar_core(next)) {
                whole.x0 = std::min(whole.x0, next.x0);
                whole.x1 = std::max(whole.x1, next.x1);
                whole.z = std::max(whole.z, next.z);
                has_grown = true;
            }
        }
    }
    return whole;
}

// A button in a lower corner ("Back", "Sort") stands in front of the page, and whatever slides past behind it is another
// thing. While the description's panel of the Shop came up, it reached below the screen, "Back" lay wholly inside its
// rows and was taken for a part of it: it stopped 43 columns short of the edge with a flat end.
// True for each piece of such a button and for what is drawn on it.
inline std::array<bool, max_cards> corner_buttons(const Card* cards, int count) {
    constexpr int lowest_row = 177;
    constexpr int most_rows = 24; // a tile of a portrait has 32, a letter at most 16
    std::array<bool, max_cards> is_button{};
    for (int end = 0; end < count; ++end) {
        const Card& piece = cards[end];
        const int rows = piece.y1 - piece.y0 + 1;
        const bool is_in_corner = piece.y0 >= footer_top && piece.y1 >= lowest_row && (piece.x0 <= 3) != (piece.x1 >= 253);
        const bool has_right_size = rows > letter_side && rows <= most_rows && !bar_core(piece);
        if (!piece.tex || piece.clear || piece.pointer || !is_in_corner || !has_right_size) {
            continue;
        }
        const Card button = with_its_side_pieces(cards, count, piece);
        const bool is_in_front_of_bar = std::any_of(cards, cards + count, [&](const Card& bar) {
            return bar_core(bar) && bar.z > button.z && bar.y1 >= button.y0 && bar.x0 <= button.x1 && bar.x1 >= button.x0;
        });
        for (int k = 0; is_in_front_of_bar && k < count; ++k) {
            const Card& card = cards[k];
            const bool lies_on = card.x0 >= button.x0 - 2 && card.x1 <= button.x1 + 2 &&
                                 card.y0 >= button.y0 - 2 && card.y1 <= button.y1 + 2;
            if (!card.pointer && lies_on && card.z <= button.z) {
                is_button[static_cast<size_t>(k)] = true;
            }
        }
    }
    return is_button;
}

// `on_their_own`: these pieces join only each other (dev_ui_height_readout.hpp).
inline void plan(const Card* cards, int n, int extra, Result& r, const Moved* moved = nullptr, int moved_n = 0,
                 const std::array<bool, max_cards>* on_their_own = nullptr) {
    n=std::min(n,max_cards);
    std::array<int,max_cards> parent{};
    auto find=[&](int k){while(parent[static_cast<size_t>(k)]!=k)k=parent[static_cast<size_t>(k)]=parent[static_cast<size_t>(parent[static_cast<size_t>(k)])];return k;};
    auto join=[&](int a,int b){const int ra=find(a),rb=find(b);if(ra!=rb)parent[static_cast<size_t>(std::max(ra,rb))]=std::min(ra,rb);};
    for(int k=0;k<n;++k){parent[static_cast<size_t>(k)]=k;r.bar[static_cast<size_t>(k)]=false;r.dx[static_cast<size_t>(k)]=0;}
    const std::array<bool,max_cards> button=corner_buttons(cards,n);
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
    const std::array<int,max_cards> last_row_below=last_rows_below(cards,n);
    for(int k=0;k<n;++k){
        const Card& c=cards[k];
        if(c.pointer || button[static_cast<size_t>(k)])continue;
        for(int b=0;b<bands;++b){
            const Card& o=band[static_cast<size_t>(b)];
            if(c.y0>=o.y0 && c.y1<=o.y1 && c.x0<=o.x1+2 && o.x0<=c.x1+2){
                // Outside the band's own span only end caps on an old edge belong to it (ws6:
                // the area map preview plate beside the info strip is a card, not a cap).
                const bool inside=c.x0>=o.x0 && c.x1<=o.x1,cap=c.x0<=3 || c.x1>=253;
                if((inside || cap) && last_row_below[static_cast<size_t>(k)]<=o.y1){r.bar[static_cast<size_t>(k)]=true;break;}
            }
            // v0.3: a tab the bar runs through (Pub quest notice, 966-73 dump frame 16900:
            // "Available" tab 0..87 x 0..14 over the header 7..247 x 7..12) belongs to the
            // bar's page; moved alone it split the notice. Overlap >= 32 px across and
            // shared rows; Back over the Attack header's end overlaps 26 px and still moves.
            // v0.4 (owner, Pearls in the Deep law banner jitter): the Judge medallion pulses
            // 39..61 px wide over the bar's left end (966-59 dumps, frames 9006-9118, every ~30
            // frames); with >= 40 its 39-px frames left the bar, joined the law box and moved
            // 43 px, so the whole composition jumped back and forth.
            // v0.4.7: the ground of the height badge (top edge of the screen) is 13 rows tall in French and Spanish, 12 in English.
            // Its last row lies on the first of the ability's name band, and it stayed 43 px beside its words: only a touch.
            // A border on top of a bar is as wide as the bar or cut from the same picture, and still belongs to it.
            const int ox=std::min(c.x1,o.x1)-std::max(c.x0,o.x0)+1;
            const bool touch=c.y0<=0 && c.y1==o.y0 && c.tex!=band_tex[static_cast<size_t>(b)] && 2*(c.x1-c.x0+1)<o.x1-o.x0+1;
            if(!touch && c.y0<=o.y1 && o.y0<=c.y1 && ox>=32 && last_row_below[static_cast<size_t>(k)]<=o.y1){r.bar[static_cast<size_t>(k)]=true;break;}
        }
    }
    // 2. Everything else: groups of touching cards. The parts of an attack preview never join each other.
    static std::array<uint8_t,max_cards> part;part.fill(0);
    const bool preview=preview_parts(cards,n,part);
    const int front=footers_before_panel(cards,n,r.bar);
    const auto apart=[&](int a,int b){
        if(on_their_own && (*on_their_own)[static_cast<size_t>(a)]!=(*on_their_own)[static_cast<size_t>(b)])return true;
        if(button[static_cast<size_t>(a)]!=button[static_cast<size_t>(b)])return true;
        if(front && (cards[a].z<=front)!=(cards[b].z<=front))return true;
        const uint8_t p=part[static_cast<size_t>(a)],q=part[static_cast<size_t>(b)];return preview && p!=q && ((p && q) || p==2 || q==2);};
    for(int a=0;a<n;++a)if(!r.bar[static_cast<size_t>(a)])
        for(int b=a+1;b<n;++b)if(!r.bar[static_cast<size_t>(b)] && !cards[a].pointer && !cards[b].pointer && !apart(a,b) && near(cards[a],cards[b]))join(a,b);
    std::array<Card,max_cards> box{};
    for(int k=0;k<n;++k)box[static_cast<size_t>(k)]={INT_MAX,INT_MAX,INT_MIN,INT_MIN};
    for(int k=0;k<n;++k){
        r.root[static_cast<size_t>(k)]=find(k);
        Card& g=box[static_cast<size_t>(r.root[static_cast<size_t>(k)])];const Card& c=cards[k];
        g={std::min(g.x0,c.x0),std::min(g.y0,c.y0),std::max(g.x1,c.x1),std::max(g.y1,c.y1)};
    }
    const std::array<bool,max_cards> page_text=page_wide_text(cards,n,r,box);
    for(int k=0;k<n;++k){
        if(r.bar[static_cast<size_t>(k)] || cards[k].pointer || page_text[static_cast<size_t>(r.root[static_cast<size_t>(k)])])continue;
        const Card& g=box[static_cast<size_t>(r.root[static_cast<size_t>(k)])];
        const bool left=g.x0<=3,right=g.x1>=253;
        // Full width or not at an edge (cursor, preview) stays. Outward by the
        // side width: the game's own inset to the (widened) edge is kept.
        if(left!=right && !(preview && part[static_cast<size_t>(k)]==2))r.dx[static_cast<size_t>(k)]=left?-extra:extra;
    }
    // ws6: a bar's end that touches a card moving outward follows it (area map info
    // strip beside the moved preview picture; 961-84 left a gap between them).
    for(int k=0;k<n;++k){
        r.follow[static_cast<size_t>(k)]=0;
        if(!r.bar[static_cast<size_t>(k)] || !bar_core(cards[k]))continue;
        const Card& b=cards[k];
        for(int j=0;j<n;++j){
            if(r.bar[static_cast<size_t>(j)] || button[static_cast<size_t>(j)] || !r.dx[static_cast<size_t>(j)])continue;
            const Card& c=cards[j];
            if(!is_as_tall_as_bar(c,b,cards,n))continue;
            if(r.dx[static_cast<size_t>(j)]<0 && c.x1>=b.x0-3 && c.x1<=b.x0+2)r.follow[static_cast<size_t>(k)]|=1;
            if(r.dx[static_cast<size_t>(j)]>0 && c.x0<=b.x1+3 && c.x0>=b.x1-2)r.follow[static_cast<size_t>(k)]|=2;
        }
    }
}
// The band with the ability's name (Attack header, "Blizzard"): the game builds it from a middle slice, 6..249, and two end
// pieces 6 wide, three rows of each, all see-through and cut from one picture. In 16:9 it is built the same way for the wide
// picture: the end pieces stand at its edges and the middle is as wide as the space between them. The name stays where it is.
// (Before, the band ended bluntly at the DS screen's width.) The band comes and goes in one frame on the DS as well.
inline bool widen_name_band(const Card* cards,int n,int extra,Result& r){
    n=std::min(n,max_cards);bool any=false;
    for(int k=0;k<n;++k){
        const Card& c=cards[k];const size_t u=static_cast<size_t>(k);
        if(!r.bar[u] || !c.clear || !c.tex || c.x0!=6 || c.x1<248 || c.x1>249)continue;
        int left=-1,right=-1;
        for(int j=0;j<n;++j){const Card& e=cards[j];
            if(!r.bar[static_cast<size_t>(j)] || !e.clear || e.tex!=c.tex || e.y0!=c.y0 || e.y1!=c.y1)continue;
            if(e.x0==0 && e.x1==5)left=j;
            if(e.x0==c.x1+1 && e.x1-e.x0<=5 && e.x1>=254)right=j;}
        if(left<0 || right<0)continue;
        r.follow[u]=3;r.dx[static_cast<size_t>(left)]=-extra;r.dx[static_cast<size_t>(right)]=extra;any=true;
    }
    return any;
}
// A menu page with its own backdrop (Save, Load): a group around a large card in the middle of the DS screen is the
// page's content and stays, also when a small piece on it touches an edge. In French the star of a finished game
// stands at column 3, on a slot card of 20..238: it took both slot cards 43 px to the left. After plan().
inline void keep_centred_cards(const Card* cards,int n,Result& r){
    n=std::min(n,max_cards);
    for(int k=0;k<n;++k){
        const Card& c=cards[k];
        if(r.bar[static_cast<size_t>(k)] || c.pointer || c.x1-c.x0<200 || c.y1-c.y0<44 || std::abs(c.x0+c.x1-255)>6)continue;
        for(int j=0;j<n;++j)if(r.root[static_cast<size_t>(j)]==r.root[static_cast<size_t>(k)])r.dx[static_cast<size_t>(j)]=0;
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
// A low bar longer than the DS screen (the band behind GAME OVER, 271 px, rests about 8 px past both old edges): an end
// that is past its edge reaches the widened edge. Twice its small overshoot left it 27 px short. Each end counts for
// itself: the band's lines slide in from the left, and their left end must not draw back until the right one arrives.
// The reach grows with the overshoot (and with the length) and is whole from `bar_over_full` px on, so nothing jumps.
// A bar of up to 260 columns is only a DS-wide bar with a few columns to spare (the tabs over the Pub's quest list,
// -1..258) and keeps its length: stretched, its ends stood beside our quest card.
constexpr int bar_over_full=6,bar_low=72,bar_ds_wide=260;
inline int bar_reach(const Card& c,int over,int extra){
    over=std::min(over,c.x1-c.x0+1-bar_ds_wide);
    return over<=0 || c.y1-c.y0+1>bar_low?0:extra*std::min(over,bar_over_full)/bar_over_full;
}
inline int bar_right(const Card& c,int extra){
    const int to=bar_end_right(c.x1,extra),reach=bar_reach(c,c.x1-255,extra);return reach?std::max(to,255+reach):to;
}
inline int bar_left(const Card& c,int extra){
    const int to=bar_end_left(c.x0,extra),reach=bar_reach(c,-c.x0,extra);return reach?std::min(to,-reach):to;
}
// The COMPLETE! band is one drawn picture as wide as the DS screen, letters included: flat stripes that start at the DS
// edge, a slanted end at the other. In 16:9 it is laid out in pieces: its first column runs out to the left edge, the
// letters stay where they are, a flat column behind them is drawn out and the slanted end moves to the right edge.
// Returns that flat column (the middle of the longest run of equal ones in the right half), or 0: another picture.
// `px`: its texels, one byte each, `alpha_shift`: where their opacity starts (A3I5: 5, A5I3: 3).
inline int band_split(const uint8_t* px,int stride,int w,int rows,int alpha_shift){
    const auto flat=[&](int x){ // like the column before it, and nowhere see-through
        for(int y=0;y<rows;++y){const uint8_t v=px[y*stride+x];if(v!=px[y*stride+x-1] || !(v>>alpha_shift))return false;}
        return true;
    };
    for(int x=1;x<8;++x)if(!flat(x))return 0; // no stripes that run on to the left
    int best=0,at=0;
    for(int x=w/2,run=0;x<w;++x){run=flat(x)?run+1:0;if(run>best){best=run;at=x-run/2;}}
    return best>=16?at:0;
}
struct BandPiece {int x0=0,x1=0,u0=0,u1=0;}; // DS columns (x1 exclusive), texture columns in sixteenths
inline std::array<BandPiece,4> band_pieces(int split,int w,int extra){
    const int u=split*16+8;
    return {{{0,split,0,split*16},{-extra,0,8,8},{split,split+extra,u,u},{split+extra,w+extra,split*16,w*16}}};
}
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
    if(h<=8 && w>8 && c.x0<=48 && c.x1>=248)return FramePiece::bar;   // top/bottom bar between the corners
    if(c.x0==0 && w<=48)return FramePiece::left;                       // left border / corner pieces
    if(c.x1==255 && w<=8)return FramePiece::right;                     // right border / corner pieces
    return FramePiece::none;
}
// The frame is present when both 6 px side borders (>= 100 rows) are there.
inline bool frame_border(const Card& c,bool right){
    return c.x1-c.x0+1==6 && c.y1-c.y0+1>=100 && (right?c.x1==255:c.x0==0);
}
// Area-map parchment fill (v0.3 widescreen, Nazan Mines dump 966-71 frame 4400):
// behind the map drawing the game lays one full-height quad of a flat parchment
// colour (a 2-3 texel sliver of its texture spread over ~300 px). On maps at the
// world map's east or west edge the drawing stops at the old edge and that fill
// ends a few pixels into one strip, so the 16:9 view showed black past it and
// the width gate kept the map 4:3. Such a fill may be extended to the 16:9 edges:
// it is one colour, nothing is stretched or cropped. One that ends exactly at the DS's
// right edge is not such a fill. `texels` = horizontal
// texture span in texels. A drawing (about one texel per 2 px) never matches.
inline bool menu_fill(const Card& c,int texels,int extra){
    const int w=c.x1-c.x0+1;
    return c.y0<=0 && c.y1>=191 && c.x0<=0 && c.x1>255 && (c.x0>-extra || c.x1<255+extra) && texels*16<=w;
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
        if(extra<=0 || c.y0>0 || c.y1<191 || c.x0>0 || c.x1<=255)return false;
        if((z==8384000 || z==8373760) && c.x0<=-extra && c.x1>=255+extra &&
           u0>=504*16 && u1>u0 && u1<=512*16){
            backing=z;backing_palette=palette;
        }else if((z==8367616 || z==8357376) && u1-u0>=250*16){
            art=z;art_palette=palette;
        }
        return paired();
    }
};
// A piece of the world map as the width gate must judge it. The backing can stop a few pixels short of a 16:9 edge;
// the 16:9 layout widens it (world_map_fill), but only after the gate has said 16:9. Judged as the game drew it, the
// map counted as one only where the answer two pictures earlier had been 16:9: fading in after Clan Info or Unit Info
// (5014-5029) every second picture was 4:3 and the first two or three visible ones jumped.
// With the camera in the south the map's picture ends at line 160 and a ribbon of the same texture takes the rest.
constexpr int world_map_ribbon=160;
inline Card world_map_layer(Card c,int32_t z,uint32_t tex,int u0,int u1,int extra){
    if(world_map_fill(c,z,tex,u0,u1,extra)){c.x0=-extra;c.x1=255+extra;}
    else if(z==8367616 && c.y0<=0 && c.y1>=world_map_ribbon-1)c.y1=std::max(c.y1,191);
    return c;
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
// ---- area map badge and location panel (v0.4, owner brief 2026-11-30) ----
// Region badge: the round region picture and the region name at the top left are
// drawn at depth ~4.0-4.1M (Nazan 966-93 frame 4000, Galerria frame 6300): two
// backing discs (one already runs past the old left edge, to x -27), the picture,
// and the name's letters. In 16:9 the frame's corner moves to the new edge, so the
// badge moves with it by the same amount: corner, disc and name keep the DS's own
// proportions and only one badge is ever drawn. Map drawings and destination
// markers are at other depths (3.2-3.8M, >= 4.12M) or lower on the screen.
constexpr int32_t badge_depth_min=4000000,badge_depth_max=4100000;
// Owner (v0.4.7): the ring runs off the 16:9 edge as it runs off the DS screen's edge. (Before, it stood whole 2 px inside
// the edge, and its branches ended in a visible cut.) The region name stands beside it (gap after the ring) and below the
// frame's 6-px top bar (drop).
constexpr int badge_name_gap = 7;
constexpr int badge_name_drop = 4;
// Rain and snow fall out of the dial, at the badge's own depth, and fade below it. A piece in the dial's corner that
// starts no lower than the ring's bottom row is the dial's weather however low it ends. (Targ Wood: rain, box 4,30..30,48;
// with "ends by row 47" alone, that streak stayed at its DS place for 3 pictures of every fall, beside the moved dial.)
constexpr int badge_corner=47,badge_ring_bottom=43,badge_fall_max=79;
inline bool badge_weather(const Card& c,int32_t z){
    return z>=badge_depth_min && z<badge_depth_max && c.y0<=badge_ring_bottom && c.y1<=badge_fall_max && c.x1<=badge_corner;
}
inline bool region_badge(const Card& c,int32_t z){
    return (z>=badge_depth_min && z<badge_depth_max && c.y1<=badge_corner && c.x0<=80) || badge_weather(c,z);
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
// The dial moves with the 16:9 edge by the whole extra width, on the area map and on the big world map. So the window edge
// cuts it at the very column the DS screen edge does, and it stands still when the game goes from one map to the other.
inline int dial_dx(int extra) { return -extra; }

// Where the badge stands, read from its fixed pieces only: ring and backing discs start at the screen's top row (all 60
// dumped pictures with a dial), the weather in the dial at row 10 or lower. So a drifting flake moves with the dial and
// never moves the region name beside it. Backing discs run past the DS edge by design (x -20, -27).
struct BadgePlace {
    Card box{INT32_MAX,INT32_MAX,INT32_MIN,INT32_MIN};
    void add(const Card& c){
        if(c.y0>0)return;
        box.x0=std::min(box.x0,c.x0);box.y0=std::min(box.y0,c.y0);box.x1=std::max(box.x1,c.x1);box.y1=std::max(box.y1,c.y1);
    }
    int name_left(int extra) const {
        const bool has_ring = box.x1 != INT32_MIN;
        const int ring_right = has_ring ? box.x1 : 0;
        return ring_right + dial_dx(extra) + badge_name_gap;
    }
};
// The big world map and all that is behind it lie at this depth and farther back.
constexpr int32_t world_map_depth_min = 7000000;
// A letter of the region name (top row, at the badge's depth or behind it), at any x.
inline bool region_name_letter(const Card& c,int32_t z){
    return z>=badge_depth_min && z<world_map_depth_min && c.y0<=1 && c.y1<=16;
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
// Its ring and face are known by their place alone. How far back the game draws them depends on what else is on the
// map: the ring at 4,111,872 to 4,142,592 in 20 recorded routes, always at the same place. Nothing else was ever drawn
// wholly inside that corner. With a limit in depth the dial went with the map, and stood inside the picture.
inline bool in_dial_corner(const Card& card, int32_t depth) {
    const bool is_before_the_map = depth >= badge_depth_min && depth < world_map_depth_min;
    return is_before_the_map && card.x1 <= badge_corner && card.y1 <= badge_corner;
}
inline bool world_dial(const Card& c,int32_t z){
    return (z>=badge_depth_min && z<badge_layer_depth_max && c.y1<=badge_corner && c.x0<=80) || badge_weather(c,z) ||
           in_dial_corner(c, z);
}
// A piece that moves with the world map dial. `letter`: a character cell (2-bit, 16-texel-wide strip). On the one frame
// the area map's frame is already gone but its region name is still drawn (build 80 first try, frame 4433: "The Rupie
// Mountaie Mountains") the name must move whole, every letter at badge depth in the top row at any x, never only
// the letters inside the dial's corner; a letter is never taken as dial art.
inline bool world_dial_piece(const Card& c,int32_t z,bool letter){
    return letter?region_name_letter(c,z):world_dial(c,z);
}
// Location panel (bottom): the game draws a picture at the left (32x48), a
// parchment panel from row 137 to the bottom, and above it a separate dark strip
// with the location name centred; the description is drawn one 16x16 cell per
// character (spaces too) in rows 13 px apart. In 16:9 (owner): the picture at the
// bottom left, the name above the description right of it, no separate strip;
// the description rewraps across the wider panel at the game's own spacing; the
// panel keeps the DS height while the text fits (3 text rows: name + 2 lines; the
// picture needs that height) and grows upward one row at a time for longer text.
constexpr int panel_line_pitch=13,panel_rows_ds=3,panel_cell=16;
// The place of a character cell of the panel. The DS's own fourth text row starts at row 177, so the screen's end cuts
// its cells to 15 rows (Spanish, Pueblo del bosque: "es famoso en todo Ivalice."). They are text like the rest; left
// out, the row stayed at its DS place, away from the sentence it ends.
inline bool panel_text_cell(const Card& c){
    const int w=c.x1-c.x0+1,h=c.y1-c.y0+1;
    return w==panel_cell && (h==panel_cell || (c.y1==191 && h>=8 && h<panel_cell));
}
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
// A near card that belongs to that map and moves with it: a marker or the pointer (depth 2,848,256) wherever it is, or a
// region's name (depth 0) between the button strip and the description. What lies between those depths is a display of the
// game (Main Menu 7,680 to 11,776, buttons and boxes to about 580,000) and has its own place. Judged by place alone, the
// menu's lower rows and bottom edge went with the map, its upper part to the 16:9 edge, and a "!" half behind the
// description box stood 43 columns right of its region (v0.4.0 to v0.4.6).
constexpr int marker_depth_min=2800000,marker_depth_max=3000000;
inline bool overworld_card(const Card& c,int32_t z,int ui_bottom){
    return (z>=marker_depth_min && z<marker_depth_max) || (z==0 && c.y0>=18 && c.y0<ui_bottom);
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
// The card slides in and out at the left whenever another unit is chosen, so its pieces may start up to a card's width
// further left. With a limit of -8 its wide body was left out until it stood in place: the letters and the right end
// slid in over the bare floor for four pictures at every step through the roster (story file 1 roster, 2113-2116).
constexpr HideRect presented_hud_keep{-140,140,132,195};
// The HP card's own body: two slices side by side on rows 144 to 189, on every page and at every step of its way (polygon
// dumps of the roster, Change Jobs and Set Abilities, 2026-12-22). Only what lies on it belongs to the card. The place
// alone let other pieces through where the card is away: choosing a set of abilities, the game's own "R Ability Info"
// button (rows 175 to 191) and a corner of its list (rows 168 to 175) stood at the left edge beside our card.
struct HudPlate {
    static constexpr int top=144,bottom=189;
    int x0=1,x1=0;
    void add(const Card& c){
        const HideRect& k=presented_hud_keep;
        if(c.y0!=top || c.y1!=bottom || c.x0<k.x0 || c.x1>k.x1)return;
        if(x0>x1){x0=c.x0;x1=c.x1;}
        else{x0=std::min(x0,c.x0);x1=std::max(x1,c.x1);}
    }
    bool holds(const Card& c)const{return c.x0>=x0 && c.x1<=x1 && c.y0>=top && c.y1<=bottom;}
};
// The selection crystal over the chosen unit: one 12x23 piece cut from a 16x32 texture (main PC build 67 dump, party
// roster frame 3740: DS 161-173 x 16-39, format 3), the same shape as the battle tile pointer (Card::pointer).
inline bool pointer_piece(const Card& c,uint32_t tex_param){
    return c.x1-c.x0+1==12 && c.y1-c.y0+1==23 && ((tex_param>>20)&7u)==1u && ((tex_param>>23)&7u)==2u;
}
// The game's HUD the reworked cards show at the 16:9 left edge: the portrait (256-colour art in the bottom-left) and the
// HP card (`plate`, found among the frame's pieces first). Moved left by the side width in the presentation only.
inline bool presented_hud(const Card& c,uint32_t tex_param,const HudPlate& plate){
    // Move the full stack of portrait tiles. Tall ears extend above the HP
    // card and can start well above row 88 (Karie on the party roster).
    if(portrait_art(tex_param) && c.x0<presented_hud_keep.x1)return true;
    return plate.holds(c);
}
inline bool presented_leave_out(const Card& c,uint32_t tex_param,const HudPlate& plate){
    return !portrait_art(tex_param) && !pointer_piece(c,tex_param) && !plate.holds(c);
}
// Whether the game draws the layer of piece `at` beyond that piece's own left (or right) edge as well: another piece of
// the same picture, palette and kind lies wholly past it. Such a layer needs no stretching to the 16:9 edge. A battle
// background never has one: the game makes it for the DS view only. The shadows of the Unit Info benches do, and one
// that happened to begin on the DS edge was stretched over the 43 columns beside it, where its picture shows a bench in
// shadow colours (left edge, whenever the unit's card was away; dump 2461 of the Item List route).
template<class List>
bool layer_beyond(const List& list,unsigned count,unsigned at,bool left){
    const auto* p=list[at];
    const auto reach=[](const auto* q,bool low){
        int x=q->Vertices[0]->FinalPosition[0];
        for(unsigned v=1;v<q->NumVertices;++v){const int o=q->Vertices[v]->FinalPosition[0];x=low?std::min(x,o):std::max(x,o);}
        return x;
    };
    const int edge=reach(p,left);
    for(unsigned i=0;i<count;++i){
        const auto* q=list[i];
        if(i==at || q->Degenerate || !q->NumVertices || q->TexParam!=p->TexParam || q->TexPalette!=p->TexPalette || q->Attr!=p->Attr)continue;
        if(left?reach(q,false)<=edge:reach(q,true)>=edge)return true;
    }
    return false;
}

} // namespace dev_ui
