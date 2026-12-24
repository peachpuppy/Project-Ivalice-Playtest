#pragma once
#include "dev_message_layer.hpp"
#include "dev_message_windows.hpp"
#include "dev_window_clan.hpp"
#include "dev_window_shop.hpp"
#include "dev_page_parts.hpp"
#include "dev_picture_limits.hpp"
#include "dev_prompt_motion.hpp"
#include "dev_quest_page_content.hpp"
#include "dev_quest_signs.hpp"
#include "dev_scroll_bar.hpp"

// The Pub noticeboard reads the original quest roster and opening notice from the
// player's own game. The original game still handles selection, paging, prices,
// sort, acceptance, Back and all timing. While one of these pages is open the 16:9
// picture is drawn without the game's own pieces (State::bare), and everything the card
// shows, the footer controls included, is read from the DS lower screen.
namespace viewer_pub_cards {
using Canvas=std::vector<uint32_t>;
using viewer_clan::Layout;
using viewer_clan::Rect;
using viewer_clan::width;
using viewer_clan::height;
constexpr uint32_t clear=0xffffffffu;  // not drawn: the live picture shows
constexpr uint32_t outside=0xff000000u; // a point beyond the picture
constexpr int shift=width-256;         // 128 new columns between the titles and the numbers
constexpr int bar_y=6,panel_y=30,panel_h=153,heading_y=34,rows_y=50,pitch=18;
// DS rows are 16 apart; the card grid is 12% finer than the picture, so 18 keeps their height.
constexpr int list_rows=7,row_top=44,row_step=16;
constexpr uint32_t bar=0x752c24,bar_lit=0x863c28,panel_ink=0xa24d38,rim_outer=0xbe7d41,rim_inner=0xb66141,
                   heading_band=0x4d1c1c,heading_ink=0xc78665,pill_rim=0xcf653c,pill=0xff7d4d;
constexpr int scroll_x=367,scroll_top=49,scroll_bottom=179;

// The picture the card reads, in DS lower-screen coordinates. The pages slide in and out over the lower screen's
// top and bottom edge, so it shows every step of the way (`side`: extra columns at both edges, for the tests).
struct Src {
    const uint32_t* p=nullptr;
    int stride=256,side=0;
    bool ok(int x,int y) const{return p && y>=0 && y<192 && x+side>=0 && x+side<stride;}
    uint32_t at(int x,int y) const{return ok(x,y)?p[static_cast<size_t>(y)*stride+x+side]&0xffffffu:outside;}
    int left() const{return -side;}
    int right() const{return stride-side;}
};
// Where a piece is compared with its settled place (DS pixels), and that move on the card grid.
struct Off {
    bool on=false;
    int dx=0,dy=0;
    bool rest() const{return on && !dx && !dy;}
    int cx() const{return (dx*width+(dx<0?-171:171))/342;}
    int cy() const{return (dy*height+(dy<0?-96:96))/192;}
    // The list panel and a notice's page rise from below. On the DS they pass behind the footers, which hide a part of
    // their words; the card's footers stand lower. Going nearly twice as far, and 11 more from the 11th pixel on, each row
    // the DS hides (Y Sort from row 177, PAGE from 167, B from 173) is still under the card's own footer or below its
    // picture, so no line comes in with a gap. The steps still get smaller all the way in.
    int rise() const{return (dy*9+2)/5+std::clamp(dy,0,11);}
};

inline void band(Canvas& c,int x,int y,int w,int h,uint32_t color){
    const int x0=std::max(x,0),x1=std::min(x+w,width),y0=std::max(y,0),y1=std::min(y+h,height);
    for(int row=y0;row<y1;++row)if(x1>x0)std::fill_n(c.data()+static_cast<size_t>(row)*width+x0,x1-x0,color);
}
inline void rounded(Canvas& c,int x,int y,int w,int h,int radius,uint32_t color){
    for(int r=0;r<h;++r){
        const int inset=viewer_clan::rounded_inset(r,h,radius);
        band(c,x+inset,y+r,w-2*inset,1,color);
    }
}
template<class Keep>
inline void ink(const Src& s,Canvas& c,Rect r,int x,int y,Keep keep){
    for(int j=0;j<r.h;++j){
        const int dy=y+j;
        if(dy<0 || dy>=height)continue;
        for(int i=0;i<r.w;++i){
            const int dx=x+i;
            if(dx<0 || dx>=width)continue;
            const uint32_t v=s.at(r.x+i,r.y+j);
            if(v!=outside && keep(v))picture_limits::set_page_pixel(c,dx,dy,v);
        }
    }
}
inline bool letter(uint32_t v){
    // Bright and dimmed lettering with its outline, and the numbers' cream ink.
    return v==0xdfd7cf || v==0xffffe7 || v==0x3c1c1c || v==0x6d6965 || v==0x1c0c0c;
}
// The game's own footer pieces (Y Sort and B pills, PAGE and PREVIOUS/NEXT strip).
inline bool footer_pixel(uint32_t v){
    switch(v){
        case 0xff8e0c:case 0xff9614:case 0xffbe4d:case 0x650c14:case 0x000000:case 0xffffef:case 0xf76524:
        case 0xe7e7df:case 0x2c1414:case 0x652c0c:case 0xffcf55:case 0xe7a634:case 0x201c18:case 0x6d6d5d:
        case 0xaeae96:case 0xae5d14:case 0x7d2c14:case 0xc75d24:case 0xdf7d14:case 0xbe6514:return true;
        default:return false;
    }
}
inline bool heading_pixel(uint32_t v){return v==heading_band || v==heading_ink || v==0x963c2c;}
inline bool near_black(uint32_t v){return v!=outside && (v>>16)<=0x10 && ((v>>8)&255)<=0x10 && (v&255)<=0x14;}

// The game's footer pieces, whole, at the 16:9 picture's lower corners. On the DS they lie on the lower screen's edges
// and slide in and out over them: Y Sort at the left and B at the right on the list, PAGE with PREVIOUS / NEXT at the left
// on a quest. So each row of a piece is one run of its colours from the edge inwards, at rest and on the way, and the
// two sides are copied to the canvas's own edges as they are. `lower` is the DS lower screen with the pieces in it.
constexpr int footer_first=160,footer_reach[2]={190,60},footer_drop=height-192; // the left piece is as long as its words

// The number of the page and the arrows before PAGE are taller than their strip. Copies what stands above the strip,
// whose first row is `strip_y`. The edge of a panel can end there too, but it is far longer than a sign or a number.
constexpr int longest_sign = 14;

// The first row of the signs, followed upwards from the strip that they stand on. How far they reach above it differs: three
// rows in English and French, four in Spanish, where the strip begins one row lower.
inline int first_row_of_signs(const uint32_t* lower, int strip_y, int strip_columns) {
    const auto is_sign_above = [&](int y) {
        const uint32_t* row = lower + y * 256;
        for (int x = 0; x < strip_columns;) {
            int end = x;
            bool stands_on_next_row = false;
            while (end < 256 && footer_pixel(row[end] & 0xffffffu)) {
                stands_on_next_row = stands_on_next_row || footer_pixel(row[end + 256] & 0xffffffu);
                ++end;
            }
            if (stands_on_next_row && end - x <= longest_sign) return true;
            x = std::max(end, x + 1);
        }
        return false;
    };
    int first = std::min(strip_y, 191);
    while (first > footer_first && is_sign_above(first - 1)) --first;
    return first;
}
inline void copy_signs_above_strip(const uint32_t* lower, Canvas& canvas, int strip_y, int strip_columns) {
    for (int y = first_row_of_signs(lower, strip_y, strip_columns); y < strip_y; ++y) {
        const uint32_t* row = lower + y * 256;
        for (int x = 0; x < strip_columns;) {
            int end = x;
            while (end < 256 && footer_pixel(row[end] & 0xffffffu)) ++end;
            if (end - x <= longest_sign) {
                for (int i = x; i < end; ++i) {
                    canvas[static_cast<size_t>((y + footer_drop) * width + i)] = row[i] & 0xffffffu;
                }
            }
            x = std::max(end, x + 1);
        }
    }
}

// One of the footer's two pieces on the DS lower screen: how far each row reaches from the screen's edge.
struct FooterPiece {
    std::array<int,192> reach{}; // 0: nothing in this row
    int first=192,last=-1,widest=0;
};
inline FooterPiece find_footer(const uint32_t* lower,bool right){
    const auto at=[&](int i,int y){return lower[static_cast<size_t>(y)*256+(right?255-i:i)]&0xffffffu;};
    std::array<int,192> run{};std::array<bool,192> lit{};
    for(int y=footer_first;y<192;++y){
        int seen=-1,end=-1; // lettering joins a piece, but never ends one: a page's words may slide past beside it
        for(int i=0;i<footer_reach[right] && i-seen<=3;++i){
            const uint32_t v=at(i,y);
            if(!footer_pixel(v) && !letter(v))continue;
            seen=i;
            if(footer_pixel(v))end=i;
            lit[static_cast<size_t>(y)]=lit[static_cast<size_t>(y)] || v==0xffbe4d || v==0xffcf55 || v==0xe7a634 || v==0xff9614;
        }
        run[static_cast<size_t>(y)]=end+1;
    }
    // The dark outline above and below a piece has no lit pixel of its own: it counts beside a lit row only.
    FooterPiece piece;
    for(int y=footer_first;y<192;++y){
        const auto beside=[&](int row){return row>=footer_first && row<192 && lit[static_cast<size_t>(row)];};
        const int n=run[static_cast<size_t>(y)];
        if(!n || !(beside(y) || beside(y-1) || beside(y+1)))continue;
        piece.first=std::min(piece.first,y);piece.last=y;piece.widest=std::max(piece.widest,n);
        piece.reach[static_cast<size_t>(y)]=n;
    }
    return piece;
}
inline bool footer_side(const uint32_t* lower,Canvas& c,Layout* hits,bool right){
    const auto [reach,first,last,widest]=find_footer(lower,right);
    for(int y=footer_first;y<192;++y)for(int i=0;i<reach[static_cast<size_t>(y)];++i)
        c[static_cast<size_t>(y+footer_drop)*width+(right?width-1-i:i)]=lower[static_cast<size_t>(y)*256+(right?255-i:i)]&0xffffffu;
    if(widest && !right)copy_signs_above_strip(lower,c,first,widest);
    if(hits && widest)hits->map({right?256-widest:0,first,widest,last-first+1},right?width-widest:0,first+footer_drop);
    return widest>0;
}
inline bool footers(const uint32_t* lower,Canvas& c,Layout* hits){ // false: none on the screen
    const bool left=footer_side(lower,c,hits,false),right=footer_side(lower,c,hits,true);
    return left || right;
}

// ---- The quest list ----
inline int heading_count(const Src& s,int x0,int x1,int y0,int y1){
    int n=0;
    for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x)n+=s.at(x,y)==heading_ink;
    return n;
}
// The selected row is the game's orange pill (its fill above the lettering).
inline int list_row(const Src& s,Off o={true,0,0}){
    for(int row=0;row<list_rows;++row){
        int lit=0;
        for(int x=12;x<234;++x)lit+=s.at(x+o.dx,row_top+row*row_step+3+o.dy)==pill;
        if(lit>100)return row;
    }
    return -1;
}
inline int list_row(const uint32_t* lower){return list_row(Src{lower,256,0});}
inline void panel(Canvas& c,int x,int y,int w,int h){
    rounded(c,x,y,w,h,3,0x040408);
    rounded(c,x+1,y+1,w-2,h-2,2,rim_outer);
    rounded(c,x+2,y+2,w-4,h-4,2,rim_inner);
    band(c,x+3,y+3,w-6,h-6,panel_ink);
    band(c,x+3,y+3,w-6,12,heading_band);
    band(c,x+2,y+h-3,w-4,1,0xbe823c);
}
#include "dev_pub_noticeboard.hpp"

// ---- The quest notice (A on a quest; the Accept question opens over it) ----
// No owner mock-up exists for this page; it follows the list: the same panel colours across the
// width, the game's tab and title at the left, RANK / FEE / DAYS by the scroll bar at the right,
// the body text at its own place, the Accept question in its own place, and the game's PAGE n/4,
// PREVIOUS/NEXT and B at the picture's lower corners (footers).
constexpr int notice_body_y=32,notice_shift=4,notice_bottom=198;
inline bool notice_page(const Src& s){
    if(!s.p)return false;
    // Columns that never move: the header's right half (outline, heading band) and the black
    // line between the header and the body.
    for(const int x:{150,170,200,230,245}){
        if(!near_black(s.at(x,31)))return false;
        const uint32_t top=s.at(x,2);
        if(top!=0x040408 && top!=0x04040c)return false;
        for(int y=8;y<=11;++y)if(!heading_pixel(s.at(x,y)))return false;
    }
    return heading_count(s,140,252,7,13)>30;
}
inline bool notice_page(const uint32_t* lower){return notice_page(Src{lower,256,0});}
// The kinds of this page's parts in game memory (dev_page_parts.hpp). The Clan Menu opens the same page for a quest of its
// lists and for an article (dev_clan_quest_text.hpp).
constexpr uint32_t notice_page_part = 0x0213cc28u, notice_header_part = 0x0213921cu, notice_text_part = 0x0213b45cu;

// Rows from where a part starts to its place: the header comes from above, the text from below.
constexpr int notice_header_travel = 40, notice_text_travel = 144;

struct NoticeParts {
    Off header, text; // where they are on the DS screen; "on" is false while they are not there
    bool rest() const { return header.rest() && text.rest(); }
    // At the beginning of its way the header is still above the screen; of the text the first rows are there at once.
    bool shown() const { return text.on || (header.on && header.dy > -notice_header_travel); }
};

// Where the page's parts are, from game memory: the same in every language and whatever lies behind them. We used to look
// for the ends of the header's lines in the picture, and lost a French header for the first two pictures of its way in
// and the last two of its way out.
// For Dispatch the game takes the text off in one picture and leaves the header.
inline NoticeParts notice_at(const viewer_parts::Ram& ram) {
    const viewer_parts::Part header = viewer_parts::find(ram, notice_header_part);
    const viewer_parts::Part text = viewer_parts::find(ram, notice_text_part);
    NoticeParts parts;
    if (header.up && viewer_parts::draws_anything(ram, header.object)) parts.header = {true, 0, -viewer_parts::rows_to_go(header.way, notice_header_travel)};
    if (text.up && viewer_parts::draws_anything(ram, text.object)) parts.text = {true, 0, viewer_parts::rows_to_go(text.way, notice_text_travel)};
    return parts;
}
// The coloured tab over the title: "Available", "Accepted", "Completed". It always has the same place, size and shape,
// whatever its colour, word and language. A quest completed before has a round medal over the tab's left end, which
// reaches two rows below it.
constexpr uint32_t tab_outline = 0x1c0c00, medal_outline = 0x3c140c;
struct TabRow { int first, first_with_medal, last; };
constexpr TabRow tab_shape[] = {{5, 3, 86}, {3, 2, 87}, {2, 1, 87}, {1, 0, 86}, {1, 0, 86}, {0, 0, 85}, {0, 0, 85},
                                {0, 0, 84}, {0, 0, 84}, {0, 0, 83}, {0, 0, 83}, {1, 0, 82}, {1, 0, 82}, {2, 0, 81},
                                {3, 1, 81}};
constexpr TabRow medal_shape_below[] = {{0, 2, 14}, {0, 3, 13}};

inline void draw_tab(const Src& s, Canvas& canvas, Off header) {
    const auto copy_row = [&](int y, int first, int last) {
        const Rect row{first + header.dx, y + header.dy, last - first + 1, 1};
        ink(s, canvas, row, first + header.cx(), y + header.cy(), [](uint32_t) { return true; });
    };
    int y = 0;
    for (const TabRow& row : tab_shape) {
        // The medal covers the tab's own outline.
        const bool has_medal = s.at(row.first + header.dx, y + header.dy) != tab_outline;
        copy_row(y, has_medal ? row.first_with_medal : row.first, row.last);
        ++y;
    }
    for (const TabRow& row : medal_shape_below) {
        if (s.at(row.first_with_medal + header.dx, y + header.dy) == medal_outline) {
            copy_row(y, row.first_with_medal, row.last);
        }
        ++y;
    }
}

constexpr int title_y = 15, title_rows = 15;
inline bool heading_letter(uint32_t pixel) { return pixel == heading_ink || pixel == 0x963c2c; }

// The Clan Primer opens its articles on the same page (dev_clan_quest_text.hpp). An article has a heading over its title
// instead of the tab and of RANK, FEE and DAYS, and a notice has a small sign before its title.
enum class NoticeHeader { quest, article };
inline void draw_article_header(const Src& s, Canvas& canvas, Off header) {
    constexpr Rect heading{8, 4, 200, 10}, title{4, title_y, 244, title_rows}, sign{17, title_y, 14, title_rows};
    const auto from = [&](const Rect& r) { return Rect{r.x + header.dx, r.y + header.dy, r.w, r.h}; };
    ink(s, canvas, from(heading), heading.x + header.cx(), heading.y + header.cy(), heading_letter);
    ink(s, canvas, from(title), title.x + header.cx(), title.y + header.cy(), letter);

    // The sign has some of the ground's colours inside, so its rows are copied whole too.
    const auto is_sign = [](uint32_t pixel) {
        return pixel != outside && !letter(pixel) && !viewer_clan::ledger_ground(pixel);
    };
    for (int y = sign.y; y < sign.y + sign.h; ++y) {
        int first = sign.w, last = -1;
        for (int x = 0; x < sign.w; ++x) {
            if (!is_sign(s.at(sign.x + x + header.dx, y + header.dy))) continue;
            first = std::min(first, x);
            last = x;
        }
        if (last < first) continue;
        const Rect row{sign.x + first + header.dx, y + header.dy, last - first + 1, 1};
        ink(s, canvas, row, sign.x + first + header.cx(), y + header.cy(), [](uint32_t) { return true; });
    }
}
inline void notice_header(const Src& s,Canvas& c,Off o,NoticeHeader kind){
    const int cx=o.cx(),cy=o.cy();
    // The DS header across the width (outline, rims, heading band, title row). Settled, it starts
    // at the top row so no part of the game's own tab can show above it.
    rounded(c,1+cx,cy,width-2,32,3,0x040408);
    rounded(c,2+cx,1+cy,width-4,30,2,rim_outer);
    rounded(c,3+cx,2+cy,width-6,28,2,rim_inner);
    band(c,4+cx,3+cy,width-8,2,0xae5938);
    band(c,4+cx,5+cy,width-8,2,0xaa5138);
    band(c,4+cx,7+cy,width-8,6,heading_band);
    band(c,4+cx,13+cy,width-8,15,0xa24938);
    band(c,4+cx,28+cy,width-8,1,0xae5938);
    band(c,cx,31+cy,width,1,0);
    if(kind==NoticeHeader::article){draw_article_header(s,c,o);return;}
    draw_tab(s,c,o);
    ink(s,c,{4+o.dx,title_y+o.dy,138,title_rows},4+cx,title_y+cy,letter);
    ink(s,c,{141+o.dx,4+o.dy,112,10},140+shift+cx,4+cy,heading_letter);
    ink(s,c,{143+o.dx,14+o.dy,110,16},142+shift+cx,14+cy,letter);
}
// `head` / `body`: where the game's header and body are (not drawn when off screen).
inline bool scroll_bar_pixel(uint32_t pixel) { return viewer_scroll_bar::brown.has(pixel); }

// Everything that stands on the page, in its place. The footers lie over the page's lower edge and are drawn on their own.
inline void draw_page_content(const Src& s, Canvas& canvas, Off body) {
    constexpr Rect page{7, 36, 238, 136}; // as wide as the card of a destination, without the corner of the DS page
    const Rect area{page.x + body.dx, page.y + body.dy, page.w, page.h};
    const auto at = [&](int x, int y) { return s.at(x, y); };
    const viewer_quest_content::Content content(area, at, letter);

    const FooterPiece left = find_footer(s.p, false), right = find_footer(s.p, true);
    const int footer_row = first_row_of_signs(s.p, left.first, left.widest);
    const auto is_footer = [&](int x, int y) {
        const bool is_left = y >= footer_row && x < left.widest;
        return is_left || (y >= right.first && x >= 256 - right.widest);
    };
    // The scroll bar has its place further to the right on our page.
    const auto is_scroll_bar = [&](int x, int y) { return x >= 237 + body.dx && scroll_bar_pixel(s.at(x, y)); };
    const int right_by = page.x + body.cx() - area.x, down_by = page.y + notice_shift + body.rise() - area.y;
    for (int y = area.y; y < std::min(area.y + area.h, 192); ++y) {
        const int row = y + down_by;
        if (y < 0 || row < 0 || row >= height) continue;
        for (int x = std::max(area.x, 0); x < std::min(area.x + area.w, 256); ++x) {
            const int column = x + right_by;
            if (column < 0 || column >= width || !content.has(x, y)) continue;
            if (is_footer(x, y) || is_scroll_bar(x, y)) continue;
            picture_limits::set_page_pixel(canvas, column, row, s.at(x, y));
        }
    }
}

// `question` is the box of the open question on the DS screen, empty without one: only it takes a touch then.
inline void draw_notice(const Src& s,Canvas& c,Layout& hits,Off head,Off body,NoticeHeader kind=NoticeHeader::quest,Rect question={}){
    c.assign(static_cast<size_t>(width)*height,clear);
    hits.pieces.clear();
    const bool settled=head.rest() && body.rest();
    if(body.on){
        const Off o=body;
        const int cx=o.cx(),cy=o.rise();
        // The panel across the width, deep enough to cover the game's own (to its row 174).
        viewer_pub_cards::panel(c,1+cx,notice_body_y+cy,width-2,notice_bottom-notice_body_y);
        band(c,4+cx,notice_body_y+3+cy,width-8,12,panel_ink);
        const Rect box=settled?question:Rect{};
        draw_page_content(s,c,o);
        ink(s,c,{237+o.dx,33+o.dy,16,134},236+shift+cx,33+notice_shift+cy,scroll_bar_pixel);
        if(box.w>0)hits.map(box,box.x,box.y+notice_shift);
        else if(settled){
            hits.map({0,33,237,134},0,33+notice_shift);
            hits.map({237,33,19,134},236+shift,33+notice_shift);
        }
    }
    if(head.on)notice_header(s,c,head,kind);
    footers(s.p,c,settled && hits.pieces.size()>1?&hits:nullptr); // over the panel's lower edge, as on the DS; no targets under the question
}

// Which of the Pub's quest pages the game has open. The Pub's room widget points at its open list and its open notice;
// Quest Roster, Clan Trials and Rumors share the list widget, a quest and a trial the notice widget, and the low byte
// of +0x84 tells them apart (measured for the Clan Trials card, dev_pub_trials.hpp). Never decided from pixels.
enum class Quest : uint8_t { none,list,notice };
inline uint32_t pub_room(const viewer_shop::Ram& r){
    uint32_t room=0;
    const bool read=viewer_parts::each(r,[&](uint32_t object,uint32_t kind){if(kind==0x020f8434u && !room && r.ok(object,0xd8))room=object;});
    return read?room:0;
}
inline Quest quest_page(const uint8_t* ram){
    const viewer_shop::Ram r{ram};
    constexpr uint32_t list_widget=0x021383fc,notice_widget=0x0213cc28,kind=0x84;
    const uint32_t room=pub_room(r);
    if(!room)return Quest::none;
    const auto shows=[&](uint32_t address,uint32_t handler){
        return address && address%4==0 && r.ok(address,kind+4) && r.u32(address)==handler && (r.u32(address+kind)&0xffu)==1;
    };
    return shows(r.u32(room+0xd0),list_widget)?Quest::list:shows(r.u32(room+0xd4),notice_widget)?Quest::notice:Quest::none;
}
// The Pub's menu and speech have left the screen and a page is about to open: the room is at step 7 (+0x7C: 7 leaves the
// menu, 8 opens a page, 9 shows it) and its speech (+0xC8, handler 0x020F68B4) is over: step 13 at +0x80, or gone. On a first
// visit that is four pictures before the page opens, on a later one a single picture, and there the page's first pixels
// come right after it: asking when it opens would be one picture late. Which page it will be is not known yet.
inline bool page_coming(const uint8_t* ram){
    const viewer_shop::Ram r{ram};
    const uint32_t room=pub_room(r);
    if(!room || r.u32(room+0x7c)!=7)return false;
    const uint32_t speech=r.u32(room+0xc8);
    return !speech || (speech%4==0 && r.ok(speech,0x84) && r.u32(speech)==0x020f68b4 && r.u32(speech+0x80)==13);
}
// Where the quest list stands. Its panel and the bar with the tabs over it are one part and share its way: away, the panel
// is 160 rows too low and the bar 32 rows too high (each picture of eight ways in and out, English, French and Spanish).
// The Pub's other lists have the same part, and the same frame on the screen; quest_page() tells them apart.
// No word and no colour is asked. The headings are wider in French and Spanish, so a list known by the places of the
// English words was never found there.
struct Board {bool on=false,rest=false;int pan=0,tabs=0;}; // rows to go: the panel up, the bar down
inline Board board_at(const uint8_t* ram){
    if(quest_page(ram)!=Quest::list)return {};
    const auto part=viewer_parts::find({ram},0x02136af8u);
    if(!part.up)return {};
    return {true,part.rest,viewer_parts::rows_to_go(part.way,160),viewer_parts::rows_to_go(part.way,32)};
}

// Is any of the quest list or of a quest's text on the DS screen? A quest's header goes in and out like the list,
// its text in step. At the beginning of the way in (0) nothing of either is on the screen yet.
inline bool quest_parts_shown(const uint8_t* ram){
    for(const uint32_t kind:{0x02136af8u,notice_header_part}){
        const auto part=viewer_parts::find({ram},kind);
        if(part.up && part.way>0)return true;
    }
    return false;
}

// The game's message windows over an open quest page: "You can dispatch clan members ...", "This quest cannot be completed
// by dispatch.", "You can only accept 15 quests at a time ..." and the others of its Pub text file. Never known by their words
// or colours: the game keeps a list of its open windows with the place, the size (4096: whole) and the answers of each. The
// Accept question has answers and lies on the notice as part of its picture, so it is kept apart.
struct Message {Rect box{};int size=0;uint32_t address=0;};
struct Messages {
    std::array<Message,4> all{};int n=0;
    Message question{}; // the Accept question; size 0: closed
    void read(const uint8_t* ram) {
        n = 0;
        question = {};
        for (const auto& window : viewer_message_windows::read_message_windows({ram})) {
            if (window.has_answers) question = {window.box, window.size, window.address};
            const bool has_room = n < static_cast<int>(all.size());
            if (!window.has_answers && has_room) {
                all[static_cast<size_t>(n++)] = {window.box, window.size, window.address};
            }
        }
    }
};
// Such a window as it stands on the DS lower screen now, whole, in the middle of the 16:9 picture. Its corners are round:
// each row goes from its first to its last pixel of the window's edge.
constexpr int message_x=(width-256)/2,message_y=(height-192)/2;
inline void draw_message(const uint32_t* lower,Canvas& c,Layout& hits,const Message& m){
    const Rect at=viewer_prompt::grown(m.box,m.size);
    const auto edge=[&](int x,int y){const uint32_t v=lower[static_cast<size_t>(y)*256+x]&0xffffffu;return !v || v==0x963c2c || v==0xef6545;};
    for(int y=std::max(at.y,0);y<std::min(at.y+at.h,192);++y){
        int x0=std::max(at.x,0),x1=std::min(at.x+at.w,256)-1;
        const int a=x0,b=x1;
        while(x0<b && x0<a+5 && !edge(x0,y))++x0;
        while(x1>a && x1>b-5 && !edge(x1,y))--x1;
        if(x0==a+5 && x1==b-5)continue; // above or below it
        for(int x=x0;x<=x1;++x)
            picture_limits::set_page_pixel(c,x+message_x,y+message_y,picture_limits::ds_pixel(lower,x,y));
    }
    hits.map(at,at.x+message_x,at.y+message_y);
}

// The messages over an open page, and the page as it is without them.
struct MessagesOverPage {
    Messages now;  // as they are on the DS lower screen now
    Messages next; // game memory is one picture ahead of that screen
    std::vector<uint32_t> before, page; // the screen before the messages came, and the one now without them

    void reset() {
        now = next = Messages{};
        before.clear();
    }
    // The picture to read the page from: what the messages cover is as it was before they came.
    const uint32_t* page_under_them(const uint32_t* lower, bool page_is_open) {
        now = next;
        if (!page_is_open) {
            reset();
            return lower;
        }
        if (!now.n) {
            before.assign(lower, lower + 256 * 192);
            return lower;
        }
        page.assign(lower, lower + 256 * 192);
        if (before.size() != page.size()) return page.data();
        for (int i = 0; i < now.n; ++i) {
            const Rect& box = now.all[static_cast<size_t>(i)].box;
            for (int y = box.y; y < box.y + box.h; ++y) {
                const auto first = before.begin() + y * 256 + box.x;
                std::copy_n(first, box.w, page.begin() + y * 256 + box.x);
            }
        }
        return page.data();
    }
    // The messages drawn here, also one whose box opens with the next picture: the layer over all pages leaves them out.
    void add_names_to(viewer_message_layer::ShownByPage& shown) const {
        for (const Messages* messages : {&now, &next}) {
            for (int i = 0; i < messages->n; ++i) {
                shown.add(messages->all[static_cast<size_t>(i)].address);
            }
        }
    }

    void draw(const uint32_t* lower, Canvas& canvas, Layout& hits) const {
        hits.pieces.clear();
        for (int i = 0; i < now.n; ++i) draw_message(lower, canvas, hits, now.all[static_cast<size_t>(i)]);
    }
};

// A mark of the quest title in a settled notice's header: L and R turn to other quests without going back to the list.
inline uint64_t notice_title(const Src& s){
    uint64_t mark=14695981039346656037ull;
    for(int y=15;y<29;++y)for(int x=4;x<142;++x)mark=(mark^(letter(s.at(x,y))?x+1u:0u))*1099511628211ull;
    return mark;
}

enum class Page {none,list,notice,held,moving};
struct State {
    bool visible=false;
    Page page=Page::none;
    Canvas canvas;
    Ledger roster_ledger;bool accept_open=false;
    Note note;Tabs tabs;
    uint64_t title=0; // notice_title in the last picture of an open quest
    int question=0; // how far the Accept question is open, 0 to question_steps
    Layout hits;
    int row=-1;
    unsigned held=0,idle=0;
    bool visit=false; // the list card was shown: its quest notices follow in the same style
    // The 16:9 picture is wanted without the game's own pieces. Asked from the moment the Pub's menu and speech have
    // left (page_coming), two pictures before the page's first pixel: as long as the request takes. Between two pages the room stays bare for `visit_frames` at most, so nothing else can go missing.
    bool bare=false;Quest quest=Quest::none;unsigned alone=0;
    // The game shows the bare room now: memory says that one page has gone and the next has not begun to come in. Never set
    // because nothing was recognised (dev_last_step.hpp counts that as a fault).
    bool between=false;
    // A settled card that is suddenly not recognised keeps its last picture (no stylus targets)
    // for this long, a little longer while game memory says the list or notice is still open. The controller works on the
    // game's page all the time, so the player must not be shown an old one for long: if the page is still open after that,
    // both DS screens are shown until the settled list or notice is recognised again or the page is closed (`native_pair`).
    // A card on its way is limited too (`slide_limit`): if only a part is recognised, such as the footers alone, it would
    // stay "moving" for as long as the page is open. The longest slide recorded takes 9 pictures, the two slides from one
    // settled page to the next 16 together.
    // A piece that slid away leaves nothing behind (the room shows, as on the DS). The visit
    // ends after `visit_frames` without any list or notice piece on screen.
    bool native_pair=false;
    static constexpr unsigned short_hold=6,long_hold=10,slide_limit=30,visit_frames=30;
    unsigned slide=0; // pictures on the way since the last settled page
    MessagesOverPage over_page;
    viewer_message_layer::ShownByPage messages; // those this page draws itself, and the Accept question
    viewer_parts::Seen<Board> board; // the quest list
    viewer_parts::Seen<NoticeParts> notice; // the open quest
    viewer_parts::Seen<bool> parts;  // quest_parts_shown
    viewer_parts::Seen<dev_quest_numbers::ListInView> numbers; // the quests in view
    void reset(){board.reset();notice.reset();parts.reset();numbers.reset();over_page.reset();visible=false;visit=false;page=Page::none;canvas.clear();bare=between=false;quest=Quest::none;alone=0;roster_ledger.valid=accept_open=false;hits.pieces.clear();row=note.row=-1;title=0;tabs.clear_all();question=0;held=idle=slide=0;native_pair=false;}
    void update(const uint32_t* lower,const uint8_t* ram,const BoardData& data={}){
        if(!lower){reset();return;}
        quest=quest_page(ram);
        if(quest==Quest::none)native_pair=false;
        board.step(board_at(ram));notice.step(notice_at({ram}));parts.step(quest_parts_shown(ram));
        numbers.step(quest==Quest::list ? dev_quest_numbers::read_pub_list({ram}) : dev_quest_numbers::ListInView{});
        const uint32_t* page_picture=over_page.page_under_them(lower,quest!=Quest::none);
        BoardData page_data = data;
        page_data.list = numbers.now;
        page_data.clan_name = dev_clan_name::read({ram});
        follow(page_picture, page_data);
        if(over_page.now.n){
            // The page waits for as long as the message stands. Only a page that is not recognised under it still runs out.
            if(visible)slide=0;
            else if(!native_pair && ++slide<slide_limit){
                canvas.assign(static_cast<size_t>(width)*height,clear);visible=true;page=Page::moving;
            }else native_pair=true;
            if(visible)over_page.draw(lower,canvas,hits);
        }
        over_page.next.read(ram);
        name_messages();
        const bool ours=quest!=Quest::none || page_coming(ram);
        alone=visible || native_pair || !ours?0:alone+1;
        bare=visible || native_pair || (ours && alone<=visit_frames);
        between=bare && !visible && !native_pair && !over_page.now.n && !parts.now;
    }
    void name_messages() {
        messages.clear();
        if (!visible || quest == Quest::none) return;
        over_page.add_names_to(messages);
        if (page == Page::notice) {
            messages.add(over_page.now.question.address);
            messages.add(over_page.next.question.address);
        }
    }
    void follow(const uint32_t* lower,const BoardData& data){
        const Src s{lower,256,0};
        // The clan sheet stays on the upper screen while the list moves. If it is not there, the last one read counts.
        const auto ledger=[&]{Ledger live;live.read(data.upper);if(live.valid)roster_ledger=live;};
        const auto shown=[&](Page p){visible=true;native_pair=false;page=p;held=idle=0;slide=p==Page::moving?slide+1:0;};
        const bool open=quest!=Quest::none;
        if(!open && !visible)slide=0;
        // Too long on the way, or both DS screens are up: from here on only a settled page counts, no single piece of one.
        const bool settled_only=native_pair || slide>=slide_limit;
        if(const Board& at=board.now;quest==Quest::list && at.on && (at.rest || !settled_only)){
            const Off bar_off{true,0,-at.tabs},pan{true,0,at.pan};
            const int selected=list_row(s,pan);if(selected>=0 || at.rest)row=selected;
            if(at.rest){roster_ledger.read(data.upper);accept_open=false;title=0;}
            else ledger();
            draw_board(s,canvas,hits,row,bar_off,pan,data,note,tabs,roster_ledger);
            visit=true;shown(at.rest?Page::list:Page::moving);
            return;
        }
        // Dispatch lasts longer than a visit: the quest it was opened from comes back without the list. Game memory says it is
        // a quest (Quest::notice), so other pages that only look like one stay native.
        if(visit || native_pair || quest==Quest::notice){
            // The header alone (after Dispatch) is no quest: its black last row can look the same over a dark room.
            if(notice_page(s) && notice.now.rest()){
                visit=true;
                // Turned to another quest: the list comes back with another row, so neither the old row nor its note holds.
                const uint64_t now=notice_title(s);
                if(title && title!=now)row=note.row=-1;
                title=now;
                const Message& asked=over_page.now.question;
                const bool is_open=asked.size==viewer_prompt::full;
                const Rect box=is_open?Rect{asked.box.x+1,asked.box.y+1,asked.box.w-1,asked.box.h-1}:Rect{};
                draw_notice(s,canvas,hits,{true,0,0},{true,0,0},NoticeHeader::quest,box);
                // The box beside it opens and closes in step with the question.
                question=asked.size*question_steps/viewer_prompt::full;
                if(question){
                    Ledger live;live.read(data.upper);
                    draw_ledger(live.valid?live:roster_ledger,canvas,true,0,question);
                    accept_open=true;note.row=-1; // the list may be another one afterwards
                }else if(accept_open){roster_ledger.valid=false;accept_open=false;}
                shown(Page::notice);
                return;
            }
            const NoticeParts& at=notice.now;
            if(!settled_only && !at.rest() && at.shown()){
                visit=true;
                if(accept_open){roster_ledger.valid=false;accept_open=false;}
                draw_notice(s,canvas,hits,at.header,at.text);
                shown(Page::moving);
                return;
            }
        }
        // The footers come in before a page and may leave after it: they are shown on their own, never over a held card.
        if(open && !settled_only && (!visible || page==Page::moving)){
            canvas.assign(static_cast<size_t>(width)*height,clear);hits.pieces.clear();
            if(footers(lower,canvas,nullptr)){shown(Page::moving);return;}
        }
        ++idle;
        if(visible){
            if(page!=Page::moving && page!=Page::none && ++held<=(open?long_hold:short_hold)){
                // A held picture never forwards a click to a row that may have moved.
                hits.pieces.clear();page=Page::held;
                return;
            }
            native_pair=open && (page==Page::held || settled_only);
            visible=false;canvas.clear();hits.pieces.clear();page=Page::none;
        }
        if(visit && !native_pair && (idle>visit_frames || (settled_only && !open))){visit=roster_ledger.valid=accept_open=false;row=note.row=-1;tabs.clear_all();}
    }
    // Stylus mapping. `covered` is true when the point lies on a drawn card pixel.
    viewer_layout::Point touch(int w,int h,int x,int y,bool& covered) const{
        covered=false;
        if(!visible || x<0 || y<0 || x>=w || y>=h || canvas.size()!=static_cast<size_t>(width)*height)return {};
        const int cx=static_cast<int>(int64_t(x)*width/w),cy=static_cast<int>(int64_t(y)*height/h);
        covered=canvas[static_cast<size_t>(cy)*width+cx]!=clear;
        if(!covered)return {};
        return viewer_clan::touch(hits,w,h,x,y);
    }
};
} // namespace viewer_pub_cards
