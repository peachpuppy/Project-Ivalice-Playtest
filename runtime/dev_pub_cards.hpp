#pragma once
#include "dev_window_clan.hpp"
#include "dev_window_shop.hpp"

// The Pub noticeboard reads the original quest roster and opening notice from the
// player's own game. The original game still handles selection, paging, prices,
// sort, acceptance, Back and all timing. Its scene and footer controls stay live.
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
                   heading_band=0x4d1c1c,heading_ink=0xc78665,pill_rim=0xcf653c,pill=0xff7d4d,
                   arrow=0xf7961c,thumb=0xffae24,track=0x552424;
// The scroll bar's track on the lower screen (column 244: thumb, then track).
constexpr int track_top=53,track_bottom=146,scroll_x=367,scroll_top=49,scroll_bottom=179;

// The picture the card reads: DS lower-screen coordinates; the widened picture (when there is
// one) extends them by `side` columns at both edges, where sliding pieces can travel.
struct Src {
    const uint32_t* p=nullptr;
    int stride=256,side=0;
    bool ok(int x,int y) const{return p && y>=0 && y<192 && x+side>=0 && x+side<stride;}
    uint32_t at(int x,int y) const{return ok(x,y)?p[static_cast<size_t>(y)*stride+x+side]&0xffffffu:outside;}
    int left() const{return -side;}
    int right() const{return stride-side;}
};
inline Src source(const uint32_t* lower,const uint32_t* wide,int stride){
    if(wide && stride>=256 && stride<=448)return {wide,stride,(stride-256)/2};
    return {lower,256,0};
}
// Where a piece is compared with its settled place (DS pixels), and that move on the card grid.
struct Off {
    bool on=false;
    int dx=0,dy=0;
    bool blank=false; // only the piece's top edge is known: cover it, copy nothing
    bool rest() const{return on && !dx && !dy;}
    int cx() const{return (dx*width+(dx<0?-171:171))/342;}
    int cy() const{return (dy*height+(dy<0?-96:96))/192;}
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
            if(v!=outside && keep(v))c[static_cast<size_t>(dy)*width+dx]=v;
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
inline bool bar_pixel(uint32_t v){return v==bar || v==0x753024 || v==bar_lit || v==0x863c2c;}
inline bool heading_pixel(uint32_t v){return v==heading_band || v==heading_ink || v==0x963c2c;}
inline bool near_black(uint32_t v){return v!=outside && (v>>16)<=0x10 && ((v>>8)&255)<=0x10 && (v&255)<=0x14;}
inline bool similar(uint32_t v,uint32_t rgb,int tolerance){return v!=outside && viewer_shop::close_to(v,rgb,tolerance);}

// The game's footer pieces stay live: in each row the card is see-through over every span of
// footer colours (their lettering and gaps of up to 6 card pixels belong to the piece).
inline void footer_holes(const Src& s,Canvas& c,int y0,int y1){
    for(int y=std::max(0,y0);y<std::min(height,y1);++y){
        const int sy=y*192/height;
        int start=-1,end=-1,seen=-1,count=0;
        const auto close=[&](){
            if(start>=0 && count>=8)std::fill(c.begin()+static_cast<size_t>(y)*width+start,c.begin()+static_cast<size_t>(y)*width+end+1,clear);
            start=-1;count=0;
        };
        for(int x=0;x<width;++x){
            const uint32_t v=s.at(x*s.stride/width-s.side,sy);
            const bool piece=footer_pixel(v);
            if(!piece && !(start>=0 && letter(v)))continue;
            if(start>=0 && x-seen>6)close();
            seen=x;
            if(!piece)continue; // lettering joins a piece, but never ends one
            if(start<0)start=x;
            end=x;++count;
        }
        close();
    }
}

// ---- The quest list ----
inline int heading_count(const Src& s,int x0,int x1,int y0,int y1){
    int n=0;
    for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x)n+=s.at(x,y)==heading_ink;
    return n;
}
// The heading lettering in its four places: QUEST (columns 15..40), RANK (150..171), DAYS (178..199)
// and FEE (218..231), with nothing between them. The Pub's other lists share this frame
// (Accepted / Dispatched has no FEE column; Rumors and Clan Trials have no tab bar) and keep their
// own layout; the Shop's list has the same frame with ITEM / PRICE / EQUIPPED / HELD, whose
// EQUIPPED fills the empty columns 202..215 and 172..173.
inline bool quest_headings(const Src& s,int dx,int dy){
    const auto ink=[&](int x0,int x1){return heading_count(s,x0+dx,x1+dx,31+dy,41+dy);};
    return ink(15,37)>20 && ink(37,41)>0 && ink(150,172)>10 && ink(178,200)>10 && ink(218,232)>10 &&
           ink(44,148)==0 && ink(172,177)==0 && ink(201,216)==0;
}
// The settled list: the opaque tab bar (black outline, lit edge, bar body) and the list panel's
// opaque heading band. The rest of the list is see-through on the DS and changes with the room,
// so it is never probed. The Clan Menu's quest list has a different frame
// (viewer_clan::quests_page) and is only drawn inside the Clan Menu.
inline bool list_page(const Src& s){
    if(!s.p)return false;
    for(const int x:{60,70,100,128,140}){
        if(s.at(x,6)!=0 || s.at(x,22)!=0)return false;
        for(const int y:{7,21})if(s.at(x,y)!=bar_lit && s.at(x,y)!=0x863c2c)return false;
        // The panel's outline row is dark but slightly see-through; its rim rows are not probed.
        const uint32_t edge=s.at(x,28);
        if((edge>>16)>0x20 || ((edge>>8)&255)>0x20 || (edge&255)>0x20)return false;
        for(int y=31;y<=40;++y)if(s.at(x,y)!=heading_band && s.at(x,y)!=heading_ink)return false;
    }
    return quest_headings(s,0,0);
}
inline bool list_page(const uint32_t* lower){return list_page(Src{lower,256,0});}
// The tab bar slides straight down from (and back up to) the top edge.
inline Off bar_at(const Src& s){
    for(int ty=-15;ty<=40;++ty){
        int checked=0;bool same=true;
        for(const int x:{60,70,128,140}){
            const std::pair<int,bool> rows[]={{ty,true},{ty+1,false},{ty+15,false},{ty+16,true}};
            for(const auto& r:rows){
                if(r.first<0 || r.first>191)continue;
                const uint32_t v=s.at(x,r.first);
                same=same && (r.second?v==0:(v==bar_lit || v==0x863c2c));
                ++checked;
            }
        }
        if(same && checked>=8){
            // The bar's body between its edges (glyph and lettering columns are not probed).
            bool body=true;
            for(int y=std::max(0,ty+3);y<=std::min(191,ty+13) && body;++y)body=bar_pixel(s.at(128,y));
            if(body)return {true,0,ty-6};
        }
    }
    return {};
}
// The list panel slides along a curve from the lower left: find its 10-row heading band.
inline Off panel_at(const Src& s){
    int top=-1,start=0,end=0,rows=0;
    for(int y=0;y<192;++y){
        int best_start=0,best_end=-1;
        for(int x=s.left();x<s.right();){
            if(!heading_pixel(s.at(x,y))){++x;continue;}
            const int a=x;
            while(x<s.right() && heading_pixel(s.at(x,y)))++x;
            if(x-a>best_end-best_start+1){best_start=a;best_end=x-1;}
        }
        const bool run=best_end-best_start+1>=120;
        if(run && rows>0 && std::abs(best_start-start)<=1 && std::abs(best_end-end)<=1){++rows;}
        else if(run){top=y;start=best_start;end=best_end;rows=1;}
        else{
            if(rows==10)break;
            rows=0;
        }
        if(rows>10)rows=0; // not a 10-row band
    }
    if(rows!=10)return {};
    // Settled: columns 4..250. A run cut by the picture's edge is placed by its other end.
    Off o{true,start>s.left()?start-4:end-250,top-31};
    if(!quest_headings(s,o.dx,o.dy))return {};
    return o;
}
// One frame before the list's heading band rises into view, only its top edge (dark outline over
// the orange rim, 4:3 wide) shows at the bottom. The Accepted list's edge is the same, so the
// caller only asks while the Pub's quest-list widget is alive or a visit is under way.
inline Off panel_edge(const Src& s){
    // The outline is slightly see-through here: dark, not black.
    const auto dark=[](uint32_t v){return v!=outside && (v>>16)<=0x38 && ((v>>8)&255)<=0x38 && (v&255)<=0x38;};
    for(int y=176;y<=190;++y){
        int start=0,end=-1;
        for(int x=s.left();x<s.right();){
            if(!dark(s.at(x,y))){++x;continue;}
            const int a=x;
            while(x<s.right() && dark(s.at(x,y)))++x;
            if(x-a>end-start+1){start=a;end=x-1;}
        }
        const int run=end-start+1;
        if(run<200 || run>270)continue;
        int rim=0;
        for(int x=start;x<=end;++x)rim+=similar(s.at(x,y+1),rim_outer,24);
        if(rim<run/2)continue;
        Off o{true,start-1,y-28};o.blank=true;
        return o;
    }
    return {};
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
struct Thumb {int top=-1,bottom=-1;bool up=false,down=false;};
inline Thumb scroll_state(const Src& s,Off o){
    Thumb t;
    const int x=244+o.dx;
    for(int y=track_top;y<=track_bottom;++y)if(s.at(x,y+o.dy)==thumb){
        if(t.top<0)t.top=y;
        t.bottom=y;
    }
    for(int y=43;y<53;++y)t.up=t.up || s.at(x,y+o.dy)==arrow;
    for(int y=147;y<158;++y)t.down=t.down || s.at(x,y+o.dy)==arrow;
    return t;
}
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
// the body text at its own place, the Accept question in its own place. The game's PAGE n/4 and
// PREVIOUS/NEXT strip and B pill stay live where the build already draws them.
constexpr int notice_body_y=32,notice_shift=4,notice_bottom=198,footer_top=184;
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
// The notice header slides straight down from the top: its 6-row heading band ends at column 247
// (the "Available" tab covers the band's left end).
inline Off header_at(const Src& s){
    // The longest heading-colour run of each row (room pixels can share a colour).
    const auto longest=[&](int y,int& a,int& b){
        a=0;b=-1;
        for(int x=s.left();x<s.right();){
            if(!heading_pixel(s.at(x,y))){++x;continue;}
            const int start=x;
            while(x<s.right() && heading_pixel(s.at(x,y)))++x;
            if(x-start>b-a+1){a=start;b=x-1;}
        }
        return b-a+1;
    };
    int rows=0,end=0,top=0;
    for(int y=0;y<=70;++y){
        int a,b;
        const bool run=longest(y,a,b)>=100 && a>=40;
        if(run && rows>0 && std::abs(b-end)<=1)++rows;
        else if(run){rows=1;end=b;top=y;}
        else{
            // Exactly six rows (the list's band has ten); a band starting at the top row may be cut.
            if(rows==6 || (top==0 && rows>=1 && rows<6)){
                const Off o{true,end-247,rows==6?top-7:top+rows-6-7};
                if(heading_count(s,140+o.dx,252+o.dx,std::max(0,o.dy+7),o.dy+13)>(rows==6?20:0))return o;
            }
            rows=0;
        }
    }
    // Only the title row is still on screen (the band is above the top edge): the header's
    // bottom rim (rim colour across the header, settled row 30) over its black line.
    for(int y=0;y<=24;++y){
        int a=0,b=-1;
        for(int x=s.left();x<s.right();){
            if(!similar(s.at(x,y),rim_outer,6)){++x;continue;}
            const int start=x;
            while(x<s.right() && similar(s.at(x,y),rim_outer,6))++x;
            if(x-start>b-a+1){a=start;b=x-1;}
        }
        if(b-a+1<200 || !near_black(s.at((a+b)/2,y+1)) || !near_black(s.at(a+20,y+1)))continue;
        return {true,b-249,y-30};
    }
    return {};
}
// The notice body slides along a curve from the lower left: find its left border (dark outline,
// then the two rim colours) running down at least 40 rows; settled it starts at row 33.
inline Off body_at(const Src& s){
    const auto edge=[&](int x,int y){
        return near_black(s.at(x,y)) && similar(s.at(x+1,y),rim_outer,10) && similar(s.at(x+2,y),rim_inner,10);
    };
    for(const int y:{40,48,56,64,72,80,88,96,104,112,120,128,136,144,152,160,168,176,184,188,191})for(int x=s.left();x<s.right()-2;++x){
        if(!edge(x,y))continue;
        // While the body slides its text can cross the border: rows with lettering do not end it.
        const auto lettered=[&](int row){return letter(s.at(x,row)) || letter(s.at(x+1,row)) || letter(s.at(x+2,row));};
        int top=y,bottom=y,edges=1;
        for(int row=y-1;row>=0 && (edge(x,row) || lettered(row));--row)if(edge(x,row)){top=row;++edges;}
        for(int row=y+1;row<192 && (edge(x,row) || lettered(row));++row)if(edge(x,row)){bottom=row;++edges;}
        // Rising from the bottom edge only its top part is on screen.
        const bool entering=bottom>=189 && bottom-top+1>=6 && edges>=6;
        if(!entering && (bottom-top+1<40 || edges<20))continue;
        return {true,x-4,top-33};
    }
    // Rising from the bottom with its left border still beyond the picture: its dark top edge.
    for(int y=140;y<190;++y){
        int best=0;
        for(int x=s.left();x<s.right();){
            if(!near_black(s.at(x,y))){++x;continue;}
            const int a=x;
            while(x<s.right() && near_black(s.at(x,y)))++x;
            best=std::max(best,x-a);
        }
        if(best<60)continue;
        int rim=0;
        for(int x=s.left();x<s.right();++x)rim+=similar(s.at(x,y+1),rim_outer,24) || similar(s.at(x,y+2),rim_inner,24);
        if(rim>=60){Off o{true,0,y-32};o.blank=true;return o;}
    }
    return {};
}
inline bool tab_pixel(uint32_t v){
    switch(v){
        case 0x1c0c00:case 0x3c3424:case 0xb69e55:case 0xffdf96:case 0xcfae5d:case 0xc7ae55:case 0xc7a655:
        case 0xdfc786:case 0x8e7d3c:case 0x344d45:case 0x24342c:case 0x7d7545:case 0xae9645:case 0xefd79e:return true;
        default:return false;
    }
}
// The Accept question: an opaque box (black / bright left edge, flat fill) over the body.
inline Rect modal_box(const Src& s){
    for(int y=40;y<150;++y)for(int x=8;x<200;++x){
        if(s.at(x,y)!=0 || s.at(x+1,y)!=0xef6545 || s.at(x+1,y+8)!=0xef6545)continue;
        int top=y;while(top>34 && s.at(x+1,top-1)==0xef6545)--top;
        int bottom=y;while(bottom<170 && s.at(x+1,bottom+1)==0xef6545)++bottom;
        int right=x+2;while(right<255 && s.at(right,top+2)!=0)++right;
        if(right>=255 || bottom-top<20 || right-x<40)return {};
        // The right and bottom edges are two black lines.
        return {x,top-1,right+2-x,bottom+3-(top-1)};
    }
    return {};
}
inline Rect modal_box(const uint32_t* lower){return modal_box(Src{lower,256,0});}
inline void notice_header(const Src& s,Canvas& c,Off o){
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
    // The tab and title travel together (the 16:9 HUD may move them to the picture's edge).
    bool found=false;int tab=o.dx; // the tab's settled place when its row is off screen
    for(int x=s.left();x<128+o.dx && !found;++x)if(s.at(x,7+o.dy)==0x1c0c00){tab=x;found=true;}
    {
        for(int y=0;y<15;++y){
            int first=1<<20,last=-(1<<20);
            for(int x=tab;x<tab+110;++x)if(tab_pixel(s.at(x,y+o.dy))){first=std::min(first,x);last=std::max(last,x);}
            for(int x=first;x<=last;++x){
                const int dx=x-tab+cx,dy=y+cy;
                if(dx>=0 && dx<width && dy>=0 && dy<height)c[static_cast<size_t>(dy)*width+dx]=s.at(x,y+o.dy);
            }
        }
        ink(s,c,{tab+4,15+o.dy,138,14},4+cx,15+cy,letter);
    }
    const auto heading=[](uint32_t v){return v==heading_ink || v==0x963c2c;};
    ink(s,c,{140+o.dx,4+o.dy,112,10},140+shift+cx,4+cy,heading);
    ink(s,c,{142+o.dx,14+o.dy,110,16},142+shift+cx,14+cy,letter);
}
// `head` / `body`: where the game's header and body are (not drawn when off screen).
inline void draw_notice(const Src& s,Canvas& c,Layout& hits,Off head,Off body){
    c.assign(static_cast<size_t>(width)*height,clear);
    hits.pieces.clear();
    const bool settled=head.rest() && body.rest();
    if(body.on){
        const Off o=body;
        const int cx=o.cx(),cy=o.cy();
        // The panel across the width, deep enough to cover the game's own (to its row 174).
        viewer_pub_cards::panel(c,1+cx,notice_body_y+cy,width-2,notice_bottom-notice_body_y);
        band(c,4+cx,notice_body_y+3+cy,width-8,12,panel_ink);
        const Rect box=settled?modal_box(s):Rect{};
        // Mid-slide the game's text trails the panel and can cross its left border. A body known
        // only by its top edge is covered but not copied.
        if(!o.blank)ink(s,c,{6+o.dx-(settled?0:30),34+o.dy,230+(settled?0:30),136},6+cx-(settled?0:30),34+notice_shift+cy,letter);
        // The Accept question stays at its own place: the game hides the text behind it.
        if(box.w>0)for(int j=0;j<box.h;++j)for(int i=0;i<box.w;++i){
            const int y=box.y+j+notice_shift;
            if(y<height)c[static_cast<size_t>(y)*width+box.x+i]=s.at(box.x+i,box.y+j);
        }
        if(!o.blank)ink(s,c,{236+o.dx,33+o.dy,16,134},236+shift+cx,33+notice_shift+cy,[](uint32_t v){return v==arrow || v==thumb || v==track;});
        if(box.w>0)hits.map(box,box.x,box.y+notice_shift);
        else if(settled){
            hits.map({0,33,236,134},0,33+notice_shift);
            hits.map({236,33,20,134},236+shift,33+notice_shift);
        }
        // The game's footer pieces (they travel with the body) show through where they overlap
        // the panel's lower edge.
        footer_holes(s,c,footer_top+cy,notice_bottom+cy);
    }
    if(head.on)notice_header(s,c,head);
}
inline void draw_notice(const uint32_t* lower,const uint32_t* wide,int stride,Canvas& c,Layout& hits){
    draw_notice(source(lower,wide,stride),c,hits,{true,0,0},{true,0,0});
}

// Game state (read-only): the Pub's list and quest-notice widgets. Their types were seen in the
// 966 Pub route snapshots only (none of the other 429 retained snapshots of shops, battles, Clan,
// Jobs, System or maps holds either), at the same live-widget array the Item List and Auction
// cards walk.
struct Owner {bool list=false,notice=false,known=false;};
inline Owner pub_owner(const uint8_t* ram){
    Owner o;
    const viewer_shop::Ram r{ram};
    if(!ram)return o;
    constexpr uint32_t widget_base=0x02130fc8,count_address=0x021310a8;
    constexpr uint32_t list_widget=0x021383fc,notice_widget=0x0213cc28;
    const uint32_t count=r.u32(count_address);
    if(count>64)return o;
    o.known=true;
    for(uint32_t i=0;i<count;++i){
        const uint32_t address=r.u32(widget_base+4*i);
        if(!address || address%4 || !r.ok(address,4))continue;
        const uint32_t type=r.u32(address);
        o.list=o.list || type==list_widget;
        o.notice=o.notice || type==notice_widget;
    }
    return o;
}

enum class Page {none,list,notice,held,moving};
struct State {
    bool visible=false;
    Page page=Page::none;
    Canvas canvas,room_strip;
    Ledger roster_ledger;bool accept_open=false;
    Layout hits;
    int row=-1;
    unsigned held=0,idle=0;
    bool visit=false; // the list card was shown: its quest notices follow in the same style
    // A settled card that is suddenly not recognised keeps its last picture (no stylus targets)
    // for this long, longer while the Pub's own widgets say the list or notice is still open.
    // A piece that slid away leaves nothing behind (the room shows, as on the DS). The visit
    // ends after `visit_frames` without any list or notice piece on screen.
    static constexpr unsigned short_hold=6,long_hold=240,visit_frames=30;
    void reset(){visible=false;visit=false;page=Page::none;canvas.clear();room_strip.clear();roster_ledger.valid=accept_open=false;hits.pieces.clear();row=-1;held=idle=0;}
    void update(const uint32_t* lower,const uint32_t* wide,int stride,const uint8_t* ram,const BoardData& data={}){
        if(!lower){reset();return;}
        const Src s=source(lower,wide,stride);
        const Owner owner=pub_owner(ram);
        const auto shown=[&](Page p){visible=true;page=p;held=idle=0;};
        if(list_page(s)){
            const int selected=list_row(s);
            row=selected;
            roster_ledger.read(data.upper);accept_open=false;
            draw_board(s,lower,canvas,hits,row,{true,0,0},{true,0,0},data,room_strip);
            visit=true;shown(Page::list);
            return;
        }
        // A tab bar or a top edge on its own only continues a slide of this list, or starts one while
        // the Pub's quest-list widget is alive (the Accepted list has the same bar and edge).
        const bool sliding=visible && (page==Page::list || page==Page::moving);
        Off pan=panel_at(s);
        if(!pan.on && (sliding || visit || owner.list))pan=panel_edge(s);
        const Off tabs=((pan.on && !pan.blank) || sliding)?bar_at(s):Off{};
        if(pan.on || tabs.on){
            if(pan.on && !pan.blank){const int selected=list_row(s,pan);if(selected>=0)row=selected;}
            draw_board(s,lower,canvas,hits,row,tabs,pan,data,room_strip);
            visit=true;shown(Page::moving);
            return;
        }
        if(visit){
            if(notice_page(s)){
                draw_notice(s,canvas,hits,{true,0,0},{true,0,0});
                if(modal_box(s).w){
                    Ledger live;live.read(data.upper);
                    draw_ledger(live.valid?live:roster_ledger,canvas,true);
                    accept_open=true;
                }else if(accept_open){roster_ledger.valid=false;accept_open=false;}
                shown(Page::notice);
                return;
            }
            const Off head=header_at(s),body=body_at(s);
            if(head.on || body.on){
                if(accept_open){roster_ledger.valid=false;accept_open=false;}
                draw_notice(s,canvas,hits,head,body);
                shown(Page::moving);
                return;
            }
        }
        ++idle;
        if(visible){
            const bool pub_open=owner.known && (owner.list || owner.notice);
            if(page!=Page::moving && page!=Page::none && ++held<=(pub_open?long_hold:short_hold)){
                // A held picture never forwards a click to a row that may have moved.
                hits.pieces.clear();page=Page::held;
                return;
            }
            visible=false;canvas.clear();hits.pieces.clear();page=Page::none;
        }
        if(visit && idle>visit_frames)reset();
        if(!visit && !visible && !owner.list && !owner.notice){
            if(clan_ledger(data.upper) && room_sky(s)){
                // The central tab bar covers a thin strip across the room. Save
                // the current room pixels before that bar enters the picture.
                room_strip.resize(static_cast<size_t>(width)*32);
                for(int y=0;y<32;++y)for(int x=0;x<width;++x)
                    room_strip[y*width+x]=s.at(x*s.stride/width-s.side,y*192/height);
            }else if(!clan_ledger(data.upper))room_strip.clear();
        }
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
