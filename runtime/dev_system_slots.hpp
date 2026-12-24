#pragma once

#include "dev_window_clan.hpp"
#include "dev_prompt_motion.hpp"
#include "dev_input.h"
#include "dev_picture_limits.hpp"
#include "dev_slot_pages.hpp"

// Save and Load are vertical on the DS. Keep the game's save system and menu
// state authoritative: the horizontal cards only rearrange its live pixels.
// What the page is doing is read from game memory (dev_slot_pages.hpp). Colours are only used to copy its art.
namespace viewer_system_slots {
// Lower-screen columns are DS columns of the corrected 16:9 picture (runtime/dev_wide_clip.hpp,
// tools/prepare_dev_soft3d_source.py); the 3D-drawn slot cards right of the centre arrive one column
// further right than in the old picture (clock and time 163 -> 164, Quests number 208 -> 209,
// name strip end 173 -> 174; measured on the window frames w-n2-save1/save2). Boxes that span the
// centre (the name strip, the dialogs) are one column wider, DS-exact.
using viewer_clan::Rect;
using viewer_clan::DrawData;
using viewer_clan::Layout;
using Canvas=std::vector<uint32_t>;
enum class Page { none, save, load };
enum class Stage { pick, confirm, message };
struct State {
    Page page=Page::none;
    Stage stage=Stage::pick;
    int selected=-1;
    bool visible=false, wide_message=false;
    bool dimmed=false; // The game darkened the whole page behind a message ("Select a slot to save Game Complete data.").
    bool empty[2]{};
    Rect dialog{};
    Canvas cards;   // Unobscured rows of the current page, for modal dialogs.
    Canvas corner;  // The right 256 columns of the wide picture with the B button, from the last page without a box.
    int light=16;   // 1..15: `cards` was rebuilt from a page that is fading in or out at this light.
    // The question still stands, but its pointer is gone: an answer was chosen. The picture before stays.
    bool answer_was_chosen=false;
    viewer_slot_pages::SeenPage memory; // the game's page, as on the screens of this picture
};
inline uint32_t pixel(const uint32_t* src,int x,int y){return picture_limits::ds_pixel(src,x,y);}
inline bool active(const State& s){return s.visible;}
// The instruction strip at the top stands two rows lower in Spanish and three in French: how many here (its dark
// lower edge, in the colour `edge`), or -1 without a strip.
inline int strip_drop(const uint32_t* lower,uint32_t edge=0x141414){
    for(int drop:{0,2,3})if(pixel(lower,9,23+drop)==edge)return drop;
    return -1;
}
// The page behind a message, where the game darkens it.
inline uint32_t dim(uint32_t color){return viewer_prompt::darkened(color);}
// The two colours on a page at this light (16: full); a dark page keeps only a few steps of each.
inline bool same(uint32_t a,uint32_t b,int light){
    if(light>=16)return a==b;
    for(int shift=2;shift<24;shift+=8)
        if((((a>>shift)&63)*light+8)/16!=(((b>>shift)&63)*light+8)/16)return false;
    return true;
}
// How many rows lower than in English a slot card stands: Spanish slot 1 one row lower, French slot 2 one row higher.
// Measured at the top of its heading's tab, which is one row taller on the chosen card.
inline int card_drop(const uint32_t* src,int n,bool selected,int light=16){
    // The light line under the card's upper edge, right of the tab: a finished game's sign covers the tab's own top.
    for(int d:{0,-1,1,-2,2}){
        const auto line=pixel(src,160,38+70*n+d),above=pixel(src,160,37+70*n+d);
        if(same(line,0xc78655,light) && (same(above,0x141414,light) || same(above,0x864534,light)))return d;
    }
    const int top=38+70*n-(selected?1:0);
    for(int d=-2;d<=2;++d){
        const auto v=pixel(src,18,top+d);
        if(v==0x864534 || v==0x6d5d45)return d;
    }
    return 0;
}
// The gold sign of a finished game, over the upper left corner of its card: "GAME COMPLETE!", in Spanish
// "TERMINADO!", in French a star. Its letters and their dark outline, by DS column and by row below 70*n+drop.
struct Sign {
    static constexpr int columns=120,top=26,rows=20;
    std::array<uint8_t,columns*rows> part{}; // 1 letter, 2 outline
    int x0=columns,x1=-1,y0=top+rows,y1=-1;  // the sign's own box
    bool found=false;
    uint8_t& at(int x,int y){return part[(y-top)*columns+x];}
    uint8_t at(int x,int y)const{return x<0 || x>=columns || y<top || y>=top+rows?0:part[(y-top)*columns+x];}
};
inline Sign find_sign(const uint32_t* src,int n,int drop,int light=16){
    constexpr uint32_t dark=0x141414;
    constexpr int right=Sign::columns-1,low=Sign::top+Sign::rows-1;
    Sign sign;
    const int sy=70*n+drop;
    const auto is=[&](int x,int y,uint32_t v){return same(pixel(src,x,sy+y),v,light);};
    const auto gold=[&](int x,int y){
        for(uint32_t v:{0xffefbeu,0xffc765u,0xff9e0cu,0x7d3c1cu,0x864534u,0xbe5d24u})if(is(x,y,v))return true;
        return false;
    };
    // Every letter begins above the card, where nothing else has this gold; its outline closes it off everywhere.
    std::vector<std::pair<int,int>> todo;
    for(int y=28;y<36;++y)for(int x=4;x<right;++x)if(is(x,y,0xffc765))todo.push_back({x,y});
    int count=0;
    while(!todo.empty()){
        const auto [x,y]=todo.back();todo.pop_back();
        if(x<1 || x>=right || y<=Sign::top || y>=low || sign.at(x,y) || !gold(x,y))continue;
        sign.at(x,y)=1;++count;
        for(auto next:{std::pair{x+1,y},std::pair{x-1,y},std::pair{x,y+1},std::pair{x,y-1}})todo.push_back(next);
    }
    if(count<40)return sign;
    const auto grow=[&](int x,int y,bool corners){
        for(int j=-1;j<2;++j)for(int i=-1;i<2;++i)
            if((corners || i==0 || j==0) && x+i>=0 && x+i<=right && y+j>=Sign::top && y+j<=low &&
               !sign.at(x+i,y+j) && is(x+i,y+j,dark))todo.push_back({x+i,y+j});
    };
    const auto take=[&]{for(auto [x,y]:todo)sign.at(x,y)=2;todo.clear();};
    int left=Sign::columns,end=-1;
    for(int y=Sign::top;y<=low;++y)for(int x=0;x<=right;++x)if(sign.at(x,y)==1){
        left=std::min(left,x);end=std::max(end,x);grow(x,y,true);
    }
    take();
    if(end-left<20){
        // The star stands on a thicker outline. The card's own dark edge touches it on the right:
        // take that side from the left one, the star is the same on both.
        for(int step=0;step<4;++step){
            for(int y=Sign::top;y<=low;++y)for(int x=std::max(0,left-3);x<=(left+end)/2;++x)if(sign.at(x,y)==2)grow(x,y,false);
            for(auto [x,y]:todo)if(2*x<=left+end)sign.at(x,y)=2;
            todo.clear();
        }
        for(int y=Sign::top;y<=low;++y)for(int x=0;2*x<=left+end;++x){
            const int other=left+end-x;
            if(other<=right && sign.at(x,y)==2 && !sign.at(other,y) && is(other,y,dark))sign.at(other,y)=2;
        }
    }
    for(int y=Sign::top;y<=low;++y)for(int x=0;x<=right;++x)if(sign.at(x,y)){
        sign.x0=std::min(sign.x0,x);sign.x1=std::max(sign.x1,x);sign.y0=std::min(sign.y0,y);sign.y1=std::max(sign.y1,y);
    }
    sign.found=true;
    return sign;
}
constexpr uint32_t modal_ground=0x963c2c;
// The inside of the game's box, without its border.
inline Rect inside_of(const Rect& box){return {box.x+2,box.y+2,box.w-4,box.h-4};}

inline Page page_of(viewer_slot_pages::Kind kind){
    switch(kind){
        case viewer_slot_pages::Kind::save:return Page::save;
        case viewer_slot_pages::Kind::load:return Page::load;
        default:return Page::none;
    }
}

// Forget the page, but not what memory said for the picture to come.
inline void leave_page(State& s){
    const auto memory=s.memory;
    s={};
    s.memory=memory;
}

inline void keep_whole_page(State& s,const uint32_t* lower,const uint32_t* wide,int stride){
    s.cards.assign(lower,lower+256*192);
    s.corner.clear();
    if(!wide || stride<256)return;
    s.corner.assign(256*192,0);
    for(int y=168;y<192;++y)std::copy_n(wide+y*stride+stride-256,256,s.corner.data()+y*256);
}

// Behind an open box: takes over what lies beside it, e.g. the newer time after a successful save. A slot that was empty
// until now has other parts everywhere, so its card stays as it was until the box covers none of it.
inline void keep_page_beside(State& s,const uint32_t* lower,const Rect& box){
    constexpr int first_card=33,card_rows=70; // the rows of a card with the gap above it, in every language
    const int box_end=box.y+box.h;
    bool is_kept[2]{};
    for(int n=0;n<2;++n){
        const bool is_empty=!s.memory.now.has_game[static_cast<size_t>(n)];
        const int top=first_card+card_rows*n;
        is_kept[n]=is_empty!=s.empty[n] && box.y<top+card_rows && box_end>top;
        if(!is_kept[n])s.empty[n]=is_empty;
    }
    for(int y=0;y<192;++y){
        const int n=(y-first_card)/card_rows;
        if(y>=first_card && n<2 && is_kept[n])continue;
        auto* dest=s.cards.data()+y*256;
        const auto* src=lower+y*256;
        if(y<box.y || y>=box_end){
            std::copy_n(src,256,dest);
            continue;
        }
        std::copy_n(src,box.x,dest);
        std::copy(src+box.x+box.w,src+256,dest+box.x+box.w);
    }
}

// The rail for messages ends where our page ends. The game's messages of up to four lines fit (68 rows).
inline bool fits_into_rail(const viewer_message_windows::MessageWindow& window){
    constexpr int rail_top=137,frame=2;
    return window.has_answers || rail_top+inside_of(window.box).h+frame<=viewer_clan::height;
}

// Which part of our page the game's message or question fills in this picture. `margin`: how much further right the DS
// picture's columns stand in the 16:9 picture; 0 without one.
inline void show_window(State& s,const viewer_message_windows::MessageWindow& window,int margin){
    const Rect inside=inside_of(window.box);
    s.stage=Stage::message;
    s.dimmed=window.darkens_page;
    s.dialog={};
    if(window.takes_an_answer() || (window.has_answers && window.is_whole() && window.phase==viewer_message_windows::phase_question_closing)){
        s.stage=Stage::confirm;
        s.dialog=inside;
        s.answer_was_chosen=!window.takes_an_answer();
    }else if(!window.has_answers && window.shows_words()){
        constexpr int one_line=20;
        s.dialog=inside;
        s.wide_message=margin>0 && inside.h>one_line;
        if(s.wide_message)s.dialog.x+=margin; // it is copied from the 16:9 picture
    }
    // Otherwise the box is on its way, or stands without its words: the bar is empty.
}

inline void update(State& s,const uint32_t* lower,const uint32_t* wide=nullptr,int stride=0,viewer_shop::Ram ram={}){
    s.memory.step(viewer_slot_pages::read_page(ram));
    const auto& page=s.memory.now;
    const Page kind=page_of(page.kind);
    if(!lower || kind==Page::none || kind!=s.page)leave_page(s);
    if(!lower || kind==Page::none)return;
    s.page=kind;
    s.selected=page.chosen;
    s.visible=false;s.wide_message=false;s.dimmed=false;s.answer_was_chosen=false;
    if(!page.is_fully_lit())return; // dev_system_transition.hpp draws the page while it fades
    if(!page.window.is_open()){
        keep_whole_page(s,lower,wide,stride);
        for(int n=0;n<2;++n)s.empty[n]=!page.has_game[static_cast<size_t>(n)];
        s.stage=Stage::pick;s.dialog={};s.visible=true;
        return;
    }
    if(s.cards.empty())return; // what lies under the box was never seen: the game's own picture stays
    if(!fits_into_rail(page.window))return;
    if(!page.window.darkens_page)keep_page_beside(s,lower,page.window.box); // a dark page is not taken over
    show_window(s,page.window,wide?(stride-256)/2:0);
    s.visible=true;
}
inline uint32_t directions(const State& s,uint32_t held){
    if(!active(s) || s.stage==Stage::message)return held;
    uint32_t out=held&~(DEV_BUTTON_LEFT|DEV_BUTTON_RIGHT);
    if(held&DEV_BUTTON_LEFT)out|=DEV_BUTTON_UP;
    if(held&DEV_BUTTON_RIGHT)out|=DEV_BUTTON_DOWN;
    return out;
}
template<class Keep>
inline void ink(const uint32_t* src,Canvas& c,Rect r,int dx,int dy,Keep keep){
    for(int j=0;j<r.h;++j)for(int i=0;i<r.w;++i){
        const auto v=pixel(src,r.x+i,r.y+j);if(keep(v))picture_limits::set_page_pixel(c,dx+i,dy+j,v);
    }
}
inline bool header_ink(uint32_t v){return v!=0x864534 && v!=0xbe653c && v!=0xc78655;}
inline bool name_ink(uint32_t v){return v!=0xbe653c && v!=0xd77555 && v!=0xe78e5d && v!=0xc78655;}
inline bool stat_ink(uint32_t v){return v!=0xbe653c && v!=0x8e342c && v!=0xb66555 && v!=0xffffe7;}
inline bool modal_ink(uint32_t v){return v!=modal_ground;}
// Where the parts of a slot card stand on the DS screen. The labels have other widths in other languages.
struct Parts {
    int heading=19,heading_w=36,difficulty=62,difficulty_w=34; // SLOT 1 / Normal
    int icon[2]{30,122};                                       // Clan Members / Quests Completed
};
inline Parts find_parts(const uint32_t* src,int sy,bool empty){
    Parts found;
    // The difficulty follows the heading after a wide gap (10 columns or more; 7 at most inside the heading).
    int first=-1,last=-1,next=-1,end=-1;
    for(int x=17;x<164;++x){
        bool marked=false;
        for(int y=39+sy;y<50+sy && !marked;++y){
            const auto v=pixel(src,x,y);
            marked=empty?v==0x1c242c || v==0x4d1c24:header_ink(v);
        }
        if(!marked)continue;
        if(first<0)first=x;
        if(next<0 && last>=0 && x-last>9)next=x;
        if(next<0)last=x;else end=x;
    }
    if(first>=0){found.heading=std::max(17,first-1);found.heading_w=last-found.heading+2;}
    if(next>=0){found.difficulty=next-1;found.difficulty_w=std::min(end-next+3,50);}
    // Both icons have the cream fill; the second one is the sword.
    int at[2]{-1,-1};
    for(int x=30;x<181 && at[1]<0;++x)for(int y=74+sy;y<89+sy;++y)if(pixel(src,x,y)==0xe7e7ae){
        if(at[0]<0)at[0]=x;else if(x>at[0]+40)at[1]=x;
        break;
    }
    if(at[0]>=0 && at[1]>=0){found.icon[0]=at[0]-3;found.icon[1]=at[1]-4;}
    return found;
}
inline void draw_slot(const State& s,Canvas& c,int n,int x){
    using namespace viewer_clan;
    const auto* src=s.cards.data();constexpr int y=50,w=174,h=86;
    const bool selected=n==s.selected;const int drop=card_drop(src,n,selected,s.light),sy=70*n+drop;
    // Below a finished game's sign the heading's tab goes on: read every other part from a card without it.
    const Sign sign=find_sign(src,n,drop,s.light);
    Canvas plain;
    if(sign.found){
        plain=s.cards;
        for(int j=sign.y0;j<=sign.y1;++j)for(int i=sign.x0;i<=sign.x1;++i)if(sign.at(i,j))plain[(sy+j)*256+i]=0x864534;
        src=plain.data();
    }
    rounded(c,x,y,w,h,5,selected?0x693828:0xa47752);
    rounded(c,x+1,y+1,w-2,h-2,4,selected?0xffb441:0xe0be85);
    rounded(c,x+3,y+3,w-6,h-6,3,s.empty[n]?0x4d3c34:0xbe653c);
    rounded(c,x+4,y+4,w-8,17,2,s.empty[n]?0x866d55:0xca8761);
    if(selected){
        constexpr int edge[]={3,2,1,0,0,0,0,0,1,2,3};
        if(!sign.found)for(int j=0;j<11;++j){const int e=edge[j];copy(src,{{5+e,35+sy+j,11-2*e,1},x+9+e,y+7+j},c);}
        else for(int j=0;j<11;++j)for(int i=edge[j];i<11-edge[j];++i){
            // The dot under the sign, drawn: rings around its middle; on the right it runs into the card's gold edge.
            const int across=2*i-11,down=2*j-9,ring=across*across+down*down;
            if(ring>=146)continue;
            const bool rim=across>0 && j<10;
            c[(y+7+j)*width+x+9+i]=ring<=10?0xffefbe:ring<=18?0xff9e0c:ring<=34?0xff6500:rim || ring<=82?0xff9e0c:
                                   ring<=98?0xbe5d24:0x141414;
        }
    }
    if(sign.found){
        // Over the card's upper edge, as on the DS: above the heading and clear of the dot, the star at the corner.
        const int left=sign.x1-sign.x0<24?x-6:x+23;
        const auto* live=s.cards.data();
        for(int j=sign.y0;j<=sign.y1;++j)for(int i=sign.x0;i<=sign.x1;++i)
            if(sign.at(i,j))picture_limits::set_page_pixel(c,left+i-sign.x0,y-4+j-sign.y0,pixel(live,i,sy+j));
    }
    const Parts part=find_parts(src,sy,s.empty[n]);
    if(s.empty[n]){
        ink(src,c,{part.heading,39+sy,part.heading_w,11},x+23,y+7,[](uint32_t v){return v==0x1c242c || v==0x4d1c24;});
        // Preserve the game's own centred "No data." glyphs at native size (107 wide in Spanish).
        ink(src,c,{70,58+sy,117,24},x+(w-116)/2,y+42,[](uint32_t v){return v==0x3c1c1c || v==0xdfd7cf;});
        return;
    }
    ink(src,c,{part.heading,39+sy,part.heading_w,11},x+23,y+7,header_ink);
    // A long custom name may occupy the whole native name strip. Move the
    // clock into the header only when it would overlap the name.
    bool long_name=false;
    for(int j=56+sy;j<71+sy && !long_name;++j)for(int i=95;i<175;++i)
        if(name_ink(pixel(src,i,j))){long_name=true;break;}
    // Beside a longer heading there is no room for the difficulty and the clock: it then ends the name's row.
    const bool below=long_name && part.heading_w>36;
    ink(src,c,{part.difficulty,38+sy,part.difficulty_w,12},below?x+w-9-part.difficulty_w:x+(long_name?60:w-46),y+(below?26:7),header_ink);
    ink(src,c,{20,56+sy,155,15},x+11,y+26,name_ink);
    ink(src,c,{164,38+sy,75,13},x+w-80,y+(long_name?7:26),header_ink);
    rounded(c,x+7,y+44,w-14,38,3,0x8e342c);
    for(int row=0;row<2;++row){
        const int left=part.icon[row],top=74+sy,dy=y+47+17*row;
        ink(src,c,{left,top,row?87:72,15},x+13,dy,stat_ink);
        const int start=row?209:left+70,end=row?238:part.icon[1]-2;
        int right=-1;
        for(int i=start;i<end;++i)for(int j=top;j<top+15;++j)
            if(pixel(src,i,j)==0xffffe7)right=i;
        if(right>=start)ink(src,c,{start,top,right-start+1,15},x+w-17-(right-start),dy,
                            [](uint32_t v){return v==0xffffe7;});
    }
}
inline void slot_hits(Layout& hits,int n,int x){
    // Every point inside the rebuilt card maps into its original file row.
    for(int dy=0;dy<86;dy+=40){
        int h=std::min(40,86-dy);
        hits.map({37,44+70*n,174,h},x,50+dy);
    }
}
// The B button is a pill: how far each of its rows stands in from the button's sides.
constexpr int back_button_inset[]={7,5,4,3,2,1,1,0,0,0,0,0,0,1,1,2,3,4,5,7};
inline void footer(const uint32_t* wide,int stride,Canvas& c,Layout& hits){
    // The native B control is moved to the true bottom-right in the game's wide
    // buffer. Recover its rightmost 40 columns and reuse the Clan rim builder.
    if(!wide || stride<256)return;
    int y=168;while(y<192 && (wide[y*stride+stride-6]&0xffffffu)!=0x652c0c)++y;
    if(y==192)return;
    const auto at=[&](int sx,int sy){return wide[sy*stride+stride-256+sx];};

    constexpr int x=331,dy=174,w=39;
    int first=250;while(first>216 && (at(first-1,y)&0xffffffu)==0x652c0c)--first;
    if(first<228 || first>233)return;
    const int left=first-7;
    for(int j=0;j<20;++j){
        const int e=back_button_inset[j],sy=y+j;
        for(int i=e;i<w-e;++i){
            const int r=std::min(i,w-1-i),sx=i>=w-1-e-3?left+r:std::min(left+i,255);
            uint32_t color=0;
            if(sy<192)color=at(sx,sy);
            else if(r!=e && j!=19 && !(j==18 && r==e+1))color=j==18 || r==e+1?0xae5d14:0xe7a634;
            c[(dy+j)*viewer_clan::width+x+i]=color;
        }
        const int count=std::min(w-e,256-left)-e;
        hits.map({left+e,std::min(sy,191),count,1},x+e,dy+j);
        if(int tip=w-2*e-count;tip>0)hits.map({256-tip,std::min(sy,191),tip,1},x+e+count,dy+j);
    }
}
// A question that does not fit on one line with its answers: its lines (0..2) and the two answers (3, 4).
struct Span { int x=0,w=0; };
struct Tall { int lines=0; std::array<Span,5> span{}; };
inline Tall tall_question(const uint32_t* lower,const Rect& r){
    Tall t;const int lines=r.h==84?3:r.h==68?2:0;
    if(!lines)return t; // one line and two answers always fit
    for(int n=0;n<lines+2;++n){
        int first=256,last=-1;const bool answer=n>=lines;
        for(int j=0;j<14;++j)for(int i=r.x+(answer?15:3);i<r.x+r.w-3;++i)
            if(modal_ink(pixel(lower,i,r.y+3+16*n+j))){first=std::min(first,i);last=std::max(last,i);}
        if(last>=first)t.span[static_cast<size_t>(answer?3+n-lines:n)]={first,last-first+1};
    }
    // The one-line rail holds 228 columns of question, then an answer of up to 110 columns and one of 46.
    const int end=22+t.span[0].w+4+t.span[1].w,first_answer=std::max(150,end+4)+5+18+t.span[3].w;
    if(lines==3 || end>250 || first_answer>285 || t.span[4].w>46)t.lines=lines;
    return t;
}
inline void compose(const State& s,const uint32_t*,const uint32_t* lower,Canvas& c,
                    const uint32_t* parchment,const DrawData& data,Layout& hits,
                    const uint32_t* wide=nullptr,int stride=0){
    using namespace viewer_clan;
    hits.pieces.clear();system_paper(parchment,c);
    rounded(c,7,19,370,178,7,0x795637);card(c,7,17,370,178);
    const bool load=s.page==Page::load;
    rounded(c,11,21,362,24,5,load?0x385852:0x813e2c);
    band(c,16,43,352,1,load?0x73917c:0xb77b48);
    label(c,data,21,24,data.word(load?viewer_words::load:viewer_words::save),0x402823,0x85432e,0xffe5ba);
    draw_slot(s,c,0,15);draw_slot(s,c,1,195);
    rounded(c,15,141,354,30,4,load?0x92a792:0xb77955);
    rounded(c,16,142,352,28,3,load?0x48695e:0x884931);
    const auto message=[&]{
        const Rect r=s.dialog;
        if(s.wide_message && wide && stride>256){
            // Rasterise the game's two or three lines uncut into a taller message rail.
            rounded(c,15,137,354,r.h+2,4,load?0x48695e:0x884931);
            for(int j=2;j<r.h-1;++j)for(int i=3;i<r.w-2;++i){
                const auto rgb=wide[(r.y+j)*stride+r.x+i]&0xffffffu;
                // The box spans the centre: one DS column wider than in the old picture. width+1
                // keeps its left part where it was (runtime/dev_wide_clip.hpp).
                if(rgb!=modal_ground)picture_limits::set_page_pixel(c,(width+1-r.w)/2+i,137+j,rgb);
            }
        }else if(r.w){
            // As above: the box is one DS column wider; width+1 keeps its left part in place.
            ink(lower,c,{r.x+3,r.y+2,r.w-6,r.h-4},(width+1-r.w+6)/2,148,modal_ink);
            hits.map({r.x+3,r.y+2,r.w-6,r.h-4},(width+1-r.w+6)/2,148);
        }
    };
    const Tall tall=s.stage==Stage::confirm?tall_question(lower,s.dialog):Tall{};
    if(s.stage==Stage::pick || s.dimmed){
        // Behind a message the page stays as it was: its strip is dark now, so read the kept one.
        const auto* strip=s.dimmed?s.cards.data():lower;
        // Cut only the original live glyphs; select the full text, in the
        // player's supported language, by its native contrasting ink.
        const auto line_ink=[](uint32_t v){return v!=0x964534;};
        int first=256,last=-1;
        const int top=9+std::max(0,strip_drop(strip));
        for(int i=15;i<241;++i)for(int j=top;j<top+12;++j)
            if(line_ink(pixel(strip,i,j))){first=std::min(first,i);last=std::max(last,i);}
        if(last>=first)ink(strip,c,{first,top,last-first+1,12},23,151,line_ink);
        if(!s.dimmed){slot_hits(hits,0,15);slot_hits(hits,1,195);}
    }else if(tall.lines){
        // Too long for one line ("If you return to the title screen without saving, ..."): the tall rail of "Saving data",
        // the question as the game breaks it, both answers side by side below.
        const Rect r=s.dialog;
        rounded(c,15,137,354,54,4,load?0x48695e:0x884931);
        int x=22,row=0;
        for(int n=0;n<tall.lines;++n){
            const Span& t=tall.span[static_cast<size_t>(n)];
            // A third line goes behind the second one (Spanish).
            if(n>1 && x+4+t.w<=362)x+=4;else if(n){x=22;++row;}
            ink(lower,c,{t.x,r.y+3+16*n,t.w,14},x,140+16*row,modal_ink);x+=t.w;
        }
        band(c,17,170,350,1,load?0x80978c:0xb77b48);
        constexpr int right=329; // the B button stands from here on
        const int w0=tall.span[3].w,w1=tall.span[4].w,gap=std::clamp(right-22-28-w0-w1,4,28);
        for(int n=0,left=22;n<2;left+=14+w0+gap,++n){
            const int sy=r.y+3+16*(tall.lines+n),w=n?w1:w0;
            ink(lower,c,{r.x+3,sy,12,14},left,172,modal_ink);
            ink(lower,c,{tall.span[static_cast<size_t>(3+n)].x,sy,w,14},left+14,172,modal_ink);
            const int target_w=14+w;
            for(int i=0;i<target_w;i+=40)hits.map({r.x+5,sy,std::min(40,target_w-i),14},left+i,172);
        }
    }else if(s.stage==Stage::confirm){
        const Rect r=s.dialog;
        // The question on one line, also when the game broke it in two; the divider and the first answer
        // move right only for a question that needs the room (the French ones).
        int end=22;
        const int lines=r.h==68?2:1;
        for(int line=0;line<lines;++line){
            int first=256,last=-1;
            for(int j=0;j<14;++j)for(int i=r.x+3;i<r.x+r.w-3;++i)
                if(modal_ink(pixel(lower,i,69+16*line+j))){first=std::min(first,i);last=std::max(last,i);}
            if(last<first)continue;
            if(!line)first=r.x+3;
            const int dx=line?end+4:22,w=std::min(last-first+1,250-dx);
            if(w<=0)continue;
            ink(lower,c,{first,69+16*line,w,14},dx,149,modal_ink);
            end=dx+w;
        }
        const int split=std::max(150,end+4);
        band(c,split,145,1,21,load?0x80978c:0xb77b48);
        for(int row=0;row<2;++row){
            const int left=row?289:split+5,sy=84+16*(row+lines-1);
            ink(lower,c,{r.x+3,sy,12,14},left+4,149,modal_ink);
            // Save uses the live answer glyphs, including the orange ink
            // that follows the game's cursor. Load keeps its neutral labels.
            const int action_w=std::min({row?46:110,r.w-18,row?46:266-left});
            for(int j=0;j<14;++j)for(int i=0;i<action_w;++i){
                auto rgb=pixel(lower,r.x+15+i,sy+j);
                if(rgb==modal_ground)continue;
                if(load && rgb==0xff4d0c)rgb=0x3c1c1c;
                if(load && rgb==0xffcf6d)rgb=0xdfd7cf;
                picture_limits::set_page_pixel(c,left+18+i,149+j,rgb);
            }
            const int target_w=row?63:277-left;
            // Both choices are vertical in the original dialog.
            for(int i=0;i<target_w;i+=40)hits.map({r.x+5,sy,std::min(40,target_w-i),14},left+i,149);
        }
    }else message();
    if((!s.wide_message && !tall.lines) || s.dimmed)band(c,17,172,350,1,0xc39f66);
    if(!s.dimmed){footer(wide,stride,c,hits);return;}
    // The page darkens like the DS one; the message stands bright in the rail, as its box does there.
    for(auto& v:c)v=dim(v);
    if(s.dialog.w){
        rounded(c,16,142,352,28,3,load?0x48695e:0x884931);
        message();
    }
    if(!s.corner.empty()){
        const Canvas before=c;Layout none;
        footer(s.corner.data(),256,c,none);
        for(size_t i=0;i<c.size();++i)if(c[i]!=before[i])c[i]=dim(c[i]);
    }
}
} // namespace viewer_system_slots

