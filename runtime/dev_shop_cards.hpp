#pragma once
#include "dev_window_clan.hpp"
#include "dev_list_with_jobs.hpp"
#include "dev_money_line.hpp"
#include "dev_picture_limits.hpp"
#include "dev_text_flow.hpp"
#include "dev_window_shop.hpp"

// The merchant still owns selection, inventory, prices, and all transactions.
// These pieces use that frame's real text and icons in the common Clan frame.
namespace viewer_shop_cards {
// Lower-screen columns here are the game's own DS columns in the corrected 16:9 picture (runtime/
// dev_wide_clip.hpp, tools/prepare_dev_soft3d_source.py). The shop's 3D-drawn panels, text and icons right
// of the screen centre arrive one column further right than in the old picture these cards were first
// measured on (PRICE label 146 -> 147, scroll bar 236 -> 237, Gil coin 162 -> 163); everything left of
// the centre stays. A copy that spans the centre now shows the DS columns the old picture squeezed out.
using Canvas=std::vector<uint32_t>;
using viewer_clan::Layout;
using viewer_clan::DrawData;
using viewer_clan::width;
using viewer_clan::height;
using viewer_clan::band;
using viewer_clan::card;
using viewer_clan::rounded;
using viewer_shop::px;
using viewer_layout::Rect;
constexpr int stock_top=36, stock_body=stock_top+26;

inline bool lettering(uint32_t v){return v==0x3c1c1c || v==0xdfd7cf;}
inline bool number(uint32_t v){return v==0xffffe7 || v==0xaaa69e;}
// An element's icon inside a text ("Absorb: Ice"), as on the law card, with a line round it.
constexpr int icon_advance=11,icon_left=2;
inline void text(Canvas& c,const DrawData& d,int x,int y,const std::string& s,bool on_paper=false){
    for(size_t at=0;at<s.size();){
        if(viewer_law::is_icon(s[at])){
            const auto& icon=viewer_shop::element_icon[s[at]-0x10];
            const auto put=[&](int px,int py,uint32_t v){if(px>=0 && px<width && py>=0 && py<height)c[static_cast<size_t>(py*width+px)]=v;};
            // A dark line round it first: ice and holy are nearly as light as the paper.
            for(int pass=0;pass<2;++pass)for(int j=0;j<7;++j)for(int i=0;icon.row[j][i];++i){
                const char p=icon.row[j][i];const int px=x+icon_left+i,py=y+5+j;
                if(p=='.')continue;
                if(pass){put(px,py,p=='a'?icon.a:p=='b'?icon.b:icon.c);continue;}
                for(const auto& [dx,dy]:{std::pair{1,0},std::pair{-1,0},std::pair{0,1},std::pair{0,-1}})put(px+dx,py+dy,on_paper?0x492923:0x502728);
            }
            x+=icon_advance;++at;continue;
        }
        size_t end=at;
        while(end<s.size() && !viewer_law::is_icon(s[end]))++end;
        const std::string part=s.substr(at,end-at);
        x=on_paper?viewer_clan::label(c,d,x,y,part,0xe8cc90,0xb38c5f,0x492923):
                   viewer_clan::label(c,d,x,y,part,0x502728,0x994e30,0xffebc2);
        at=end;
    }
}
inline int advance(const DrawData& d,const std::string& s){
    int w=0;
    if(d.assets)for(char k:s)w+=viewer_law::is_icon(k)?icon_advance:d.assets->font.advance(d.assets->font.index(viewer_law::codepoint(k)));
    return w;
}
// "Teaches none" is ours: the DS leaves its list empty. In another language the game's own "None", behind the word
// ABILITIES where that is not the heading over it already.
inline std::string teaches_none(const DrawData& d,bool headed){
    const std::string none=d.word(viewer_words::nothing,"");
    if(none.empty())return "Teaches none";
    if(headed)return none;
    return std::string(d.word(viewer_words::abilities))+(d.language()==dev_game_language::Language::french?" : ":": ")+none;
}
// A stat's word in the game's language.
inline const char* stat_word(const DrawData& d,int stat){
    using namespace viewer_words;
    constexpr Word words[viewer_shop::stat_count]={move,jump,evasion,speed,attack,defense,magick,resistance};
    return d.word(words[stat],viewer_shop::stat_label[stat]);
}
template<class Accept>
inline void ink(const uint32_t* src,Canvas& c,Rect r,int x,int y,Accept ok){
    const int nx=std::min({r.w,256-r.x,width-x}),ny=std::min({r.h,192-r.y,height-y});
    for(int j=std::max({0,-r.y,-y});j<ny;++j)for(int i=std::max({0,-x,-r.x});i<nx;++i){
        const uint32_t v=px(src,r.x+i,r.y+j);
        if(ok(v))picture_limits::set_page_pixel(c,x+i,y+j,v);
    }
}
// The columns of the DS picture that hold a word: from x, up to its last letter (a word space is at most 5 columns).
// English copies fixed columns; French and Spanish words have other lengths.
template<class Accept>
inline int word_width(const uint32_t* src,int x,int y,int h,Accept letter){
    int last=x-1;
    for(int i=x;i<256 && i-last<=7;++i)for(int j=0;j<h;++j)if(letter(px(src,i,y+j))){last=i;break;}
    return last+1-x;
}
// The game's category strip (Shop / Fitting Room lower screen): a textured brown ground on rows 5..19 (blue 0x24..0x30;
// row 4 is a full-width black rule, row 20 the strip's black border) with the category name, the D-pad arrows and the
// category icons drawn on it. The icons' own dark shading (6d341c, 96451c: blue 0x1c) is close to the ground, so the
// ground is told apart by colour AND by touching the strip's edge (a flood fill): a ground-coloured hole inside a shape
// is copied too. Measured on the real frame 966 Shop 3595 (owner Dec 12: icons and the D-pad were cut off).
constexpr int category_top=5,category_rows=15;
inline bool category_ground(uint32_t v){
    const int r=v>>16,g=(v>>8)&255,b=v&255;
    return r>=100 && r<=168 && g>=42 && g<=83 && b>=33 && b<=55;
}
// Where the strip is this frame: the game slides it down into place when the menu opens (Shop route 3455-3460: its
// black bottom border on rows 13, 15, ... 20; at rest rule row 4, border row 20, Shop and Fitting Room alike). Returns
// how far it sits above its resting place (0 at rest, negative while sliding in), or 1 when no border is on screen
// (no strip this frame: nothing is copied).
constexpr int category_border=20;
inline int category_offset(const uint32_t* l){
    // The border row is mostly pure black (198..254 of 256 measured; the sliding list can cover part of it) and the row
    // above it is the strip's ground.
    for(int r=10;r<=24;++r){
        int black=0,ground=0;
        for(int i=0;i<256;++i){black+=px(l,i,r)==0;ground+=category_ground(px(l,i,r-1));}
        if(black>=180 && ground>=100)return r-category_border;
    }
    return 1;
}
// Which pixels of the strip are the open ground (true) rather than something the game drew on it; `off` from
// category_offset. Rows above the screen (while sliding in) are neither ground nor copied.
inline std::array<bool,256*category_rows> category_ground_mask(const uint32_t* l,int off=0){
    std::array<bool,256*category_rows> open{};
    std::vector<int> todo;
    auto push=[&](int i,int j){
        if(i<0 || i>=256 || j<0 || j>=category_rows || category_top+off+j<0 || open[j*256+i] ||
           !category_ground(px(l,i,category_top+off+j)))return;
        open[j*256+i]=true;todo.push_back(j*256+i);
    };
    for(int i=0;i<256;++i){push(i,0);push(i,category_rows-1);}
    for(int j=0;j<category_rows;++j){push(0,j);push(255,j);}
    while(!todo.empty()){
        const int k=todo.back();todo.pop_back();const int i=k%256,j=k/256;
        push(i+1,j);push(i-1,j);push(i,j+1);push(i,j-1);
    }
    return open;
}
// Everything the strip draws spans game rows 2..19 (the selected sprite from row 2); game row r goes to card row
// y-3+r, so in the Shop card's 21-row header bar (y-2..y+18) there is 1 row above and 2 below (window check, build 40:
// with row r at y-1+r the icons sat on the bar's bottom edge).
constexpr int category_shift=-3;
inline void category(const uint32_t* l,Canvas& c,Layout& h,int x,int y){
    h.map({0,1,256,19},x,y+category_shift+1); // taps follow the strip: game rows 1..19 where they are drawn
    // No strip on this frame (no border, or no ground: e.g. the game already shows the roster, Fitting Room raw frame
    // 4830): nothing is copied rather than a block of whatever is there (review, Dec 12).
    const int off=category_offset(l);
    if(off>0)return;
    const auto open=category_ground_mask(l,off);
    if(std::count(open.begin(),open.end(),true)<int(open.size())/4)return;
    // The strip's rows go where the game has them, so it slides in with the game's own slide, clipped to the header
    // bar (card rows y-2..); the game's black border below it and the scene behind are never copied (window check,
    // build 46: a fixed row window showed them as a dark line while the strip slid in, frames 3456-3460).
    const int bar_top=y+category_shift+1;
    for(int j=0;j<category_rows;++j){
        const int sy=category_top+off+j,cy=y+category_shift+sy;
        if(sy<0 || cy<bar_top || cy>=height)continue;
        for(int i=0;i<256;++i){const int cx=x+i;
            if(!open[j*256+i] && cx>=0 && cx<width)c[cy*width+cx]=px(l,i,sy);}
    }
    // The selected category's sprite rises above the strip (game rows 2..4: Shop 3595, Fitting Room 4760), over the
    // Shop's dark scene / the Fitting Room's parchment and the black rule. Its orange box marks its columns: inside them
    // copy everything that is not dark (the scene, the rule); in the column right of it only the sprite's shadow
    // (96451c, row 4) - the Fitting Room's parchment sits there and left of the box (main PC build 43 copied it as a
    // grey patch). Only rows 2..4 and only a box as narrow as a category icon (review, Dec 12).
    constexpr int sprite_top=2,sprite_widest=16;
    int left=256,right=-1;
    const int s0=std::max(0,sprite_top+off),s1=category_top+off; // the sprite's rows this frame
    for(int j=s0;j<s1;++j)for(int i=124;i<236;++i){
        const uint32_t v=px(l,i,j);
        if((v>>16)>170 && ((v>>8)&255)>65 && (v&255)<110){left=std::min(left,i);right=std::max(right,i);}
    }
    const int t0=std::max(s0,bar_top-(y+category_shift)); // clipped to the header bar
    if(right>=0 && right-left+1<=sprite_widest && t0<s1){
        ink(l,c,{left,t0,right-left+1,s1-t0},x+left,y+category_shift+t0,[](uint32_t v){
            return std::max({v>>16,(v>>8)&255u,v&255u})>=0x40u;});
        ink(l,c,{right+1,t0,1,s1-t0},x+right+1,y+category_shift+t0,[](uint32_t v){
            return v==0x96451cu;});
    }
}
using viewer_money::coin_left;
using viewer_money::currency_at;
using viewer_money::gil_y;
inline void button_body(Canvas& c,int x,int y,int w){
    rounded(c,x,y,w,16,6,0x652c0c);rounded(c,x+1,y+1,w-2,14,5,0xffcf55);
    rounded(c,x+2,y+2,w-4,12,4,0xe7a634);
}
inline void action(Canvas& c,const DrawData& d,int x,int y,const char* title){
    button_body(c,x,y,23+advance(d,title));
    viewer_clan::draw_badge(c,d,x+5,y+2,"A");
    viewer_clan::label(c,d,x+20,y,title,0xe7a634,0xcf8e3c,0x382818);
}
inline void shoulders(const uint32_t* l,Canvas& c,Layout& h,int x,int y,bool english=true){
    const int word=english?0:word_width(l,34,178,12,lettering);
    if(word>8){
        button_body(c,x,y,word+45);
        ink(l,c,{2,178,32,12},x+4,y+2,[](uint32_t v){return v==0xffffef || v==0 || v==0x6d6d5d;});
        ink(l,c,{34,178,word,12},x+37,y+2,lettering);
        h.map({0,177,word+41,14},x+2,y+1);
        return;
    }
    button_body(c,x,y,94);
    // Original white shoulder caps and lettering. Original panel edges and
    // shadows outside those glyphs must not appear in the new rounded pill.
    ink(l,c,{2,178,32,12},x+4,y+2,[](uint32_t v){return v==0xffffef || v==0 || v==0x6d6d5d;});
    ink(l,c,{34,178,54,12},x+37,y+2,lettering);
    h.map({0,177,90,14},x+2,y+1);
}
inline void back(const uint32_t* l,Canvas& c,Layout& h,int x,int y){
    button_body(c,x,y,38);
    int sy=168;while(sy<187 && px(l,251,sy)!=0x652c0c)++sy;
    if(sy+15>192)return;
    int first=251;while(first>217 && px(l,first-1,sy)==0x652c0c)--first;
    if(first<228 || first>234)return;
    // Use only the interior B medallion and return arrow. The source meets the
    // screen edge; it cannot provide a complete rim for a floating control.
    ink(l,c,{first-4,sy+3,256-(first-4),12},x+4,y+2,[](uint32_t v){
        return v==0 || v==0xffffef || v==0x6d6d5d || v==0xaeae96 || v==0xae5d14 ||
               v==0x7d2c14 || v==0xc75d24 || v==0xdf7d14 || v==0xbe6514;
    });
    h.map({227,175,29,16},x,y);
    h.map({240,175,9,16},x+29,y);
}
inline bool palette_pixel(const viewer_law::Assets& a,uint32_t v){
    for(size_t n=0;n<a.icons.rgb.size();++n)
        if(n%16 && !((a.icons.rgb[n]^v)&0xf8f8f8u))return true;
    return false;
}
// The game's "!" before a row of Buy and of the Fitting Room: the bazaar made this item, and none was bought since. The game
// keeps one bit for each item, bit (id & 7) of byte 0x0212DA35 + id / 8, and draws the sign when it is set (0x02107E14;
// never in Sell). The sign is copied with its row: memory has the next rows before the screen does.
struct NewItemSign {
    static constexpr int ds_x = 6; // seven columns before the picture, and its shadow on the first of the picture's
    static constexpr int columns_before_picture = 7;
    static constexpr Rect place{ds_x, 1, 8, 13}; // from the first row of the picture

    static bool is_before(const uint32_t* list, int ds_y) {
        constexpr uint32_t yellow = 0xffbe3c;
        return px(list, 10, ds_y + 4) == yellow;
    }
    static bool is_sign_pixel(uint32_t pixel) {
        return pixel == 0x14140c || pixel == 0xffbe3c || pixel == 0xa62c24 || pixel == 0xff7d34 || pixel == 0xd7553c;
    }
    static void draw(const uint32_t* list, Canvas& canvas, int ds_y, int picture_x, int y) {
        if (is_before(list, ds_y)) {
            ink(list, canvas, {place.x, ds_y + place.y, place.w, place.h}, picture_x - columns_before_picture,
                y + place.y, is_sign_pixel);
        }
    }
};
// The picture of the item in a row of a stock list, without the "!" before it.
inline void stock_icon(const uint32_t* list, Canvas& canvas, const viewer_law::Assets& assets, int ds_y, int to_x,
                       int to_y) {
    const int covered = NewItemSign::is_before(list, ds_y) ? 1 : 0; // by the shadow of the sign
    ink(list, canvas, {viewer_shop::list_icon_x + covered, ds_y, 16 - covered, 16}, to_x + covered, to_y,
        [&](uint32_t pixel) { return palette_pixel(assets, pixel); });
}
// The chosen row has a light ground. All of the row is searched: a letter can cover a whole column of it, as the "p" of
// the French "Crosse de purification" does.
inline bool row_selected(const uint32_t* lower, int row_y) {
    constexpr uint32_t light_ground = 0xff7d4d;
    constexpr int left = 29; // right of the item's picture
    constexpr int right = 200;
    for (int y = row_y + 2; y < row_y + 14; ++y) {
        for (int x = left; x < right; ++x) {
            if (px(lower, x, y) == light_ground) {
                return true;
            }
        }
    }
    return false;
}
inline bool row_present(const uint32_t* l,int sy){
    for(int y=sy;y<sy+16;++y)for(int x=29;x<84;++x)
        if(px(l,x,y)==0xdfd7cf || px(l,x,y)==0x6d6965)return true;
    return false;
}
inline bool stock_letter(uint32_t v){return lettering(v) || v==0x6d6965 || v==0x1c0c0c;}
// The name in a row of a stock list: the DS columns before `end`. A longer name stops between two letters, with two dots.
inline void stock_name(const uint32_t* l,Canvas& c,int sy,int x0,int dy,int end){
    constexpr int price_begin=137,first_letter=29;
    // Long stock names get the full space before the first price digit.
    int last=end;
    bool overflow=false;
    for(int j=0;j<16;++j)for(int x=end;x<price_begin;++x)overflow|=stock_letter(px(l,x,sy+j));
    if(overflow){
        // Stop between letters. The detail pane shows the entire selected name.
        last=end-6;
        for(int x=end-6;x>end-15;--x){
            bool blank=true;
            for(int j=0;j<16;++j)blank&=!stock_letter(px(l,x,sy+j));
            if(blank){last=x;break;}
        }
        for(int x=last+2;x<last+7;x+=2)picture_limits::set_page_pixel(c,x0+x-first_letter-1,dy+11,0xdfd7cf);
    }
    ink(l,c,{first_letter,sy,last-first_letter,16},x0,dy,stock_letter);
}
inline bool quantity(const uint32_t* l){
    return px(l,0,66)==0xe7a655 && px(l,250,66)==0xe7a655 &&
           px(l,0,100)==0xe7a655 && px(l,250,101)==0xae652c;
}
inline bool quantity_sliding(const uint32_t* l){
    for(int y=68;y<101;y+=2)if(px(l,6,y)==0xe7a655 && px(l,248,y)==0xe7a655)return true;
    return false;
}
constexpr int quantity_equals_x=175;     // the "=" on the lower screen: four columns, then the box of the total from 180 on
constexpr int quantity_total_x=180;
inline bool is_quantity_arrow(uint32_t pixel) { // or the number between the two arrows
    return pixel == 0 || pixel == 0xd76d14 || pixel == 0xffffef || pixel == 0xffefae || pixel == 0x5d1c14 ||
           pixel == 0x96342c;
}
constexpr int quantity_total_right=202; // last TOTAL ink column; the card's inner border is x 206
// The box that asks how many covers the last two rows, as on the DS screen. The table leaves it half the width: the
// total stands under the price.
inline void quantity_beside_jobs(const uint32_t* lower, Canvas& canvas, Layout& hits, const DrawData& draw) {
    constexpr Rect box{9, 96, 109, 55};
    constexpr int word_x = 14;
    constexpr int number_end_x = 98;
    constexpr int price_y = box.y + 9;
    constexpr int total_y = box.y + 27;
    constexpr Rect ds_price{113, 79, 44, 13};
    constexpr Rect ds_arrows{157, 68, 17, 33};
    constexpr Rect ds_total{quantity_total_x, 79, 59, 13}; // without the "=": the word stands before the total here
    rounded(canvas, box.x, box.y, box.w, box.h, 4, 0xf2d394);
    rounded(canvas, box.x + 1, box.y + 1, box.w - 2, box.h - 2, 3, 0xa6623e);
    text(canvas, draw, word_x, price_y, draw.word(viewer_words::price));
    text(canvas, draw, word_x, total_y, draw.word(viewer_words::total));
    ink(lower, canvas, ds_price, number_end_x - ds_price.w, price_y,
        [](uint32_t pixel) { return pixel == 0xf7b665 || pixel == 0x4d140c; });
    const auto is_total = [](uint32_t pixel) { return pixel == 0x4d140c || pixel == 0x5d1c14 || pixel == 0xffefae; };
    ink(lower, canvas, ds_total, number_end_x - ds_total.w, total_y, is_total);
    ink(lower, canvas, ds_arrows, number_end_x + 1, box.y + 11, is_quantity_arrow);
    hits.pieces.clear();
    hits.map(ds_arrows, number_end_x + 1, box.y + 11);
}
// lift: how many rows a line starts above the usual capital letter. Accents, brackets and quotes begin one or two rows
// higher, a line without tall letters one row lower; the row the letters stand on is what lines are set by.
struct Description {
    std::array<Rect,5> lines{};
    std::array<int,5> lift{};
    int count=0;
    int lift_of(const viewer_text_flow::Piece& piece) const { return lift[static_cast<size_t>(piece.ds_line)]; }
};
// `end`: the first row that cannot be seen. `follows`: the page's rows are known (15 after the first line, then 13), so
// a line still cut by that end can be placed by the line above it.
inline Description find_description(const uint32_t* l,int gy,int end=175,bool follows=false){
    Description result;
    int first=-1,base=-1,drop=0,above=0;
    std::array<int,192> ink{};
    for(int y=gy+12;y<=175;++y){
        if(y<175)for(int x=4;x<249;++x)ink[static_cast<size_t>(y)]+=px(l,x,y)==0xdfd7cf;
        const int now=ink[static_cast<size_t>(y)];
        if(now && first<0){first=y;drop=above=0;}
        if(first>=0){
            if(y>first && above-now>drop){drop=above-now;base=y-1;} // most letters end here
            above=now;
        }
        if(!now && first>=0){
            if(result.count<static_cast<int>(result.lines.size())){
                const size_t n=static_cast<size_t>(result.count++);
                const bool whole=y<end;
                if(!whole)base=follows && n?result.lines[n-1].y+1+result.lift[n-1]+8+(n==1?15:13):first+8;
                result.lift[n]=std::clamp(base-first-8,-2,3);
                result.lines[n]={4,first-1,245,y-first+2};
            }
            first=-1;
        }
    }
    return result;
}
inline bool affinity_ink(uint32_t v){
    const int r=v>>16,g=v>>8&255,b=v&255;
    return b>r+8 || g>r+16 || (r>178 && (g>112 || b>92)) || v==0x4d1c3c || v==0x14140c;
}
inline void paper_line(const uint32_t* l,Canvas& c,Rect r,int dx,int dy,bool element=false,bool effect=false,int lift=0){
    dy-=lift;
    // The elemental symbol has a shorter or taller ascent than adjacent letters.
    // Only this first line has artwork, and in French the line of the effect ("Absorption: * Element"); the remaining
    // description is plain text.
    if(element || effect)for(int j=-1;j<r.h;++j)for(int i=0;i<std::min(r.w,145);++i){
        const auto v=px(l,r.x+i,r.y+j);
        if(j+dy>=0 && j+dy<height && dx+i<width && !lettering(v) && affinity_ink(v))c[(dy+j)*width+dx+i]=v;
    }
    for(int j=std::max(0,-dy);j<r.h && j+dy<height;++j)for(int i=0;i<r.w && dx+i<width;++i){
        const auto v=px(l,r.x+i,r.y+j);
        if(lettering(v))picture_limits::set_page_pixel(c,dx+i,dy+j,v==0xdfd7cf?0x492923:0xe8cc90);
    }
}
inline int stat_count(const viewer_shop::Item& it){
    return static_cast<int>(std::count_if(it.stat.begin(),it.stat.end(),[](int v){return v!=0;}));
}
inline bool separate_job(const DrawData& d,const viewer_shop::Item& it,int j){
    return advance(d,it.ability_name[j].data())+advance(d,it.job_name[j].data())>105;
}
inline int detail_height(const DrawData& d,const viewer_shop::Item& it,bool compact){
    const int stats=stat_count(it),cols=compact || stats>3?2:1;
    int h=19+((stats+cols-1)/cols)*(compact?12:13)+14*((it.element!=0)+(it.effect!=0));
    if(!it.ability_count)return h+15;
    h+=compact?13:15;
    for(int j=0;j<it.ability_count;++j)h+=compact?13*(1+separate_job(d,it,j)):24;
    return h;
}
// Two columns of stats side by side in `w` pixels: a clear gap between the first column's numbers and the second one's
// words. Halves when they fit; the wider column (what its longest word and number need) takes room from the other.
struct StatColumns {int first=0,second=0;}; // width of the first column, start of the second
constexpr int stat_gap=10,stat_word_gap=4;
constexpr StatColumns stat_columns(int w,int need_first,int need_second){
    const int half=(w-stat_gap)/2,first=std::max(std::min(half,w-stat_gap-need_second),need_first);
    return {first,std::max(first+stat_word_gap,std::min(first+stat_gap,w-need_second))};
}
// The ability page prints AP with the small value sprites from the player's
// own page art. Match the complete ink mask before using the card text font.
inline int ap_value(const uint32_t* u,int sy,const viewer_shop::PageArt& art){
    if(!art.ok())return -1;
    int value=-1;
    for(int col=0;col<4;++col){
        uint64_t source=0;
        for(int j=0;j<6;++j)for(int i=0;i<7;++i)
            if(px(u,22+col*7+i,sy+15+j)==0xfbfbeb)source|=uint64_t{1}<<(7*j+i);
        if(!source){if(value>=0)return -1;continue;}
        int digit=0;
        for(;digit<10;++digit){
            const int tile=digit==9?2:177+digit;
            bool same=true;
            for(int j=0;j<6 && same;++j)for(int i=0;i<7 && same;++i)
                same=((source>>(7*j+i)&1u)!=0)==(art.at(tile,8,i,j+1)==13);
            if(same)break;
        }
        if(digit==10)return -1;
        value=std::max(0,value)*10+digit;
    }
    return value;
}
inline void paper_ap(const uint32_t* u,Canvas& c,const DrawData& d,int sy,int x,int y){
    const int value=ap_value(u,sy,d.assets->page_art);
    if(value>=0){
        const auto s=std::to_string(value);
        text(c,d,x+23-advance(d,s),y,s,true);
        return;
    }
    // An older asset pack or unfamiliar source font still displays its
    // exact live numerals, with paper-coloured ink instead of a blue box.
    for(int j=0;j<11;++j)for(int i=0;i<26;++i)
        if(px(u,26+i,sy+12+j)==0xfbfbeb)picture_limits::set_page_pixel(c,x+i+1,y+j+1,0xb38c5f);
    for(int j=0;j<11;++j)for(int i=0;i<26;++i)
        if(px(u,26+i,sy+12+j)==0xfbfbeb)picture_limits::set_page_pixel(c,x+i,y+j,0x492923);
}
inline void details(const uint32_t* u,const uint32_t* rows,const uint32_t* l,Canvas& c,const DrawData& d,
                    const viewer_shop::Item& it,int row,int y,const Description& desc,bool info=false,bool compact=false){
    if(row>=0)stock_icon(rows,c,*d.assets,37+17*row,215,y);
    if(it.name[0])text(c,d,row>=0?234:216,y,it.name,true);
    else if(row>=0)ink(rows,c,{29,37+17*row,117,16},234,y,lettering);
    band(c,216,y+17,154,1,0xc39f66);y+=19;
    const int stats=stat_count(it),columns=compact || stats>3?2:1,stat_step=compact?12:13;
    int n=0,need[2]={0,0};
    for(int k=0;k<viewer_shop::stat_count;++k)if(it.stat[k]){
        int& widest=need[n++%columns];
        widest=std::max(widest,advance(d,stat_word(d,k))+stat_word_gap+advance(d,"+"+std::to_string(it.stat[k])));
    }
    const StatColumns split=stat_columns(154,need[0],need[1]);
    n=0;
    for(int k=0;k<viewer_shop::stat_count;++k)if(it.stat[k]){
        const int col=n%columns,yy=y+stat_step*(n/columns);
        const std::string val="+"+std::to_string(it.stat[k]);
        text(c,d,216+col*split.second,yy,stat_word(d,k),true);
        text(c,d,(columns==1 || col?370:216+split.first)-advance(d,val),yy,val,true);++n;
    }
    y+=stat_step*((n+columns-1)/columns);
    if(it.element && desc.count){
        paper_line(l,c,desc.lines[0],216,y+1,true,false,desc.lift[0]);y+=14;
    }
    if(it.effect && desc.count>1){
        paper_line(l,c,desc.lines[1],216,y+1,false,true,desc.lift[1]);y+=14;
    }
    if(!it.ability_count){
        if(it.ok && !it.plain && !info)text(c,d,216,y,teaches_none(d,false),true);
        return;
    }
    text(c,d,216,y,d.word(viewer_words::abilities),true);text(c,d,356,y,d.word(viewer_words::ap),true);y+=compact?13:15;
    for(int j=0;j<it.ability_count;++j){
        const int sy=96+32*j;
        if(!viewer_shop::item_top(u))return;
        ink(u,c,{24,sy,15,13},216,y,[](uint32_t v){return v!=0x10baaa;});
        text(c,d,233,y,it.ability_name[j].data(),true);
        const bool stacked=!compact || separate_job(d,it,j);
        const int job_x=stacked?233:343-advance(d,it.job_name[j].data());
        text(c,d,job_x,y+(stacked?12:0),it.job_name[j].data(),true);
        paper_ap(u,c,d,sy,347,y);
        y+=compact?13*(1+stacked):24;
    }
}
inline int info_left(const uint32_t* l){
    // The blue page slides in from the right. Its width changes while the
    // game's Item Info and Help are open, even when no ability is available.
    for(int x=3;x<240;++x)if(px(l,x,82)==0x2496a6 && px(l,x,148)==0x2496a6 &&
            px(l,x+4,82)==0x2496a6)return x;
    return -1;
}
constexpr int settled_info_left=113; // where that page comes to rest
inline bool help_box(const uint32_t* l){
    return px(l,8,8)==0x963c2c && px(l,245,45)==0x963c2c;
}
inline void help_button(const uint32_t* lower,Canvas& c,Layout& hits,bool english=true){
    // The Y control slides independently of the blue card: its first two
    // bright pixels at y=178 lie eight pixels inside the native medallion.
    int first=145;
    while(first<247 && !(px(lower,first,178)==0xffffef && px(lower,first+1,178)==0xffffef))++first;
    if(first>=247)return;
    const int x=first-8;
    const int word=english?0:word_width(lower,x+13,176,13,lettering);
    if(word>4 && x+13+word<255){ // the whole word is on the screen
        const int w=std::max(60,word+29);
        button_body(c,369-w,195,w);
        ink(lower,c,{x,176,13+word,13},377-w,196,[](uint32_t v){return lettering(v) || v==0xffffef || v==0 || v==0x6d6d5d;});
        hits.map({x,176,std::min(w-10,256-x),16},373-w,195);
        return;
    }
    button_body(c,309,195,60);
    ink(lower,c,{x,176,40,13},317,196,[](uint32_t v){return lettering(v) || v==0xffffef || v==0 || v==0x6d6d5d;});
    hits.map({x,176,std::min(50,256-x),16},313,195);
}
// The four words over a stock list (name, price, equipped, held), as the DS picture has them. In French and Spanish they
// have other places and lengths: found by the free columns between them, and set to end over their numbers.
struct StockWords {
    static constexpr int top=22,rows=13;
    int count=0;
    std::array<Rect,5> word{};
    explicit StockWords(const uint32_t* l){
        int first=-1,last=-1;
        for(int x=4;x<=250;++x){
            bool used=false;
            for(int j=0;j<rows && x<243;++j)used|=px(l,x,top+j)==0xc78665;
            if(used){if(first<0)first=x;last=x;}
            else if(first>=0 && x-last>5){
                if(count<static_cast<int>(word.size()))word[count++]={first,top,last+1-first,rows};
                first=-1;
            }
        }
    }
    bool ok()const{return count==4;}
};
// Where the four words begin: the first at `left`, the others end over their numbers.
inline std::array<int,4> stock_word_places(const StockWords& found,int left,int price_end,int worn_end,int held_end,int gap){
    const auto& w=found.word;
    const int held=held_end-w[3].w,worn=std::min(worn_end,held-gap)-w[2].w,price=std::min(price_end,worn-gap)-w[1].w;
    return {left,price,worn,held};
}
// The same for the narrow list beside the jobs table. Where the words are too long to end over their numbers (Spanish),
// they share the free columns of the band: "Nombre" and "Precio" lay on each other (Dec 23).
inline std::array<int, 4> stock_word_places_beside_jobs(const StockWords& found) {
    constexpr int left = 13, price_end = 59, worn_end = 88, held_end = 116, gap = 3;
    const std::array<int, 4> places = stock_word_places(found, left, price_end, worn_end, held_end, gap);
    const auto& words = found.word;
    if (left + words[0].w + gap <= places[1]) {
        return places;
    }
    const Rect& band = viewer_list_with_jobs::open.heading_band;
    constexpr int gap_count = 3;
    const int free_columns = std::max(0, band.w - words[0].w - words[1].w - words[2].w - words[3].w);
    std::array<int, 4> shared{band.x};
    for (size_t i = 1; i < shared.size(); ++i) {
        const int one_more = static_cast<int>(i) <= free_columns % gap_count ? 1 : 0;
        shared[i] = shared[i - 1] + words[i - 1].w + free_columns / gap_count + one_more;
    }
    return shared;
}
inline void stock_words(const uint32_t* l,Canvas& c,int left,int y,int price_end,int worn_end,int held_end){
    const StockWords found(l);
    if(!found.ok())return;
    const auto at=stock_word_places(found,left,price_end,worn_end,held_end,5);
    for(size_t i=0;i<4;++i)ink(l,c,found.word[i],at[i],y-3,[](uint32_t v){return v==0xc78665;});
}
// The game's window that asks how many, on the page of the Shop and of the Fitting Room. On the DS the row of the item
// stays above it. We often have no room for that row, so the card has all of it: the name on a line of its own, and the
// numbers for EQUIPPED and HELD under their small words. Columns count from the Shop's place, `shift` moves the card.
struct PurchaseCard {
    static constexpr int height = 52;
    const uint32_t* lower; // the window itself, and the heading of the list above it
    const uint32_t* list;  // the list from before the window; `lower` where no picture of it is known
    const DrawData& draw;
    int shift = 0;
    bool (*is_name)(uint32_t) = lettering; // the colours of the item's name differ in the Fitting Room

    void draw_at(Canvas& canvas, Layout& hits, int y) const {
        rounded(canvas, 11 + shift, y, 197, height, 4, 0xf2d394);
        rounded(canvas, 12 + shift, y + 1, 195, height - 2, 3, 0xa6623e);
        band(canvas, 15 + shift, y + 3, 189, 13, 0x75412f);
        text(canvas, draw, 17 + shift, y + 1, draw.word(viewer_words::name));
        text(canvas, draw, 100 + shift, y + 1, draw.word(viewer_words::price));
        text(canvas, draw, 164 + shift, y + 1, draw.word(viewer_words::total));
        draw_sum(canvas, y + 17);
        draw_name(canvas, y + 28);
        draw_equipped_and_held(canvas, y + 30);
        constexpr Rect arrows{157, 68, 17, 33}; // and the number between them
        ink(lower, canvas, arrows, 127 + shift, y + 6, is_quantity_arrow);
        hits.map(arrows, 127 + shift, y + 6);
    }

private:
    void draw_sum(Canvas& canvas, int y) const {
        ink(lower, canvas, {113, 79, 44, 13}, 80 + shift, y, [](uint32_t v) { return v == 0xf7b665 || v == 0x4d140c; });
        // The game right-aligns the total to its own box, which ends farther right than our card.
        const auto is_total = [](uint32_t v) { return v == 0x4d140c || v == 0x5d1c14 || v == 0xffefae; };
        int total_right = -1;
        for (int x = 238; x >= 175 && total_right < 0; --x) {
            for (int ds_y = 79; ds_y < 92; ++ds_y) {
                if (is_total(px(lower, x, ds_y))) {
                    total_right = x;
                    break;
                }
            }
        }
        // The "=" stays behind the number, wherever the total ends.
        ink(lower, canvas, {quantity_equals_x, 79, 4, 13}, 127 + quantity_equals_x - 157 + shift, y, is_total);
        constexpr int most_x = 152;
        const int fitting_x = quantity_total_right - (total_right - quantity_total_x);
        const int total_x = total_right < 0 ? most_x : std::min(most_x, fitting_x);
        ink(lower, canvas, {quantity_total_x, 79, 59, 13}, total_x + shift, y, is_total);
    }
    // In the DS window long names run under a price of five digits ("Corsage of Corruption"). In the list it is whole.
    void draw_name(Canvas& canvas, int y) const {
        const int picture_x = 13 + shift;
        const int ds_y = chosen_row();
        if (ds_y < 0) {
            ink(lower, canvas, {5, 77, 96, 16}, picture_x, y,
                [&](uint32_t v) { return is_name(v) || palette_pixel(*draw.assets, v); });
            return;
        }
        constexpr int name_x = 29, name_columns = 107;
        stock_icon(list, canvas, *draw.assets, ds_y, picture_x, y);
        ink(list, canvas, {name_x, ds_y, name_columns, 16}, picture_x + name_x - viewer_shop::list_icon_x, y, is_name);
        if (NewItemSign::is_before(list, ds_y)) {
            // Over the picture, for beside it there is no room; so without its last column, the shadow on the picture.
            constexpr Rect sign = NewItemSign::place;
            constexpr int rows_up = 13;
            ink(list, canvas, {sign.x, ds_y + sign.y, sign.w - 1, sign.h}, picture_x, y - rows_up + sign.y,
                NewItemSign::is_sign_pixel);
        }
    }
    void draw_equipped_and_held(Canvas& canvas, int y) const {
        const int ds_y = chosen_row();
        if (ds_y < 0) {
            return;
        }
        const auto is_label = [](uint32_t v) { return v == 0xc78665; };
        const int equipped_x = 146 + shift, end_x = 204 + shift;
        band(canvas, 145 + shift, y, 60, 9, 0x75412f);
        if (draw.language() == dev_game_language::Language::english) {
            ink(lower, canvas, {174, 25, 38, 10}, equipped_x, y, is_label);
            ink(lower, canvas, {216, 25, 18, 10}, 186 + shift, y, is_label);
        } else if (const StockWords words(lower); words.ok()) {
            constexpr int rows_up = 3; // for the accents
            ink(lower, canvas, words.word[2], equipped_x, y - rows_up, is_label);
            ink(lower, canvas, words.word[3], end_x - words.word[3].w, y - rows_up, is_label);
        }
        constexpr int number_rows_down = 6;
        ink(list, canvas, {180, ds_y, 32, 14}, 153 + shift, y + number_rows_down, number);
        ink(list, canvas, {212, ds_y, 25, 14}, 181 + shift, y + number_rows_down, number);
    }
    // The first DS row of the chosen item in the list, -1: no row is marked.
    int chosen_row() const {
        for (int row = 0; row < viewer_shop::list_rows; ++row) {
            const int ds_y = viewer_shop::list_icon_y + viewer_shop::list_row_h * row;
            if (row_selected(list, ds_y)) {
                return ds_y;
            }
        }
        return -1;
    }
};
inline int moving_list_top(const uint32_t* l){
    // The opaque text bar moves with the native list. The rim immediately
    // above it is translucent and varies with the room behind the panel.
    for(int y=24;y<186;++y){
        if(!viewer_shop::close_to(px(l,60,y+6),0x4d1c1c,5) ||
           !viewer_shop::close_to(px(l,128,y+6),0x4d1c1c,5))continue;
        if(viewer_shop::close_to(px(l,12,y),0xb66141,20) &&
           viewer_shop::close_to(px(l,245,y),0xb66141,20) &&
           viewer_shop::close_to(px(l,24,y+6),0x4d1c1c,5))return y;
    }
    return -1;
}
inline void frame_room(Canvas& dest,const Canvas& scene,int card_offset){
    // Pan the original room by half the card's travel. The overview meets
    // the sliding card smoothly, then the counter stays framed above it.
    constexpr int travel=height-stock_top,margin=8;
    const int progress=std::clamp(travel-card_offset-margin,0,travel-2*margin);
    const int shift=(travel/2*progress)/(travel-2*margin);
    if(shift>0)std::copy(scene.begin()+shift*width,scene.end(),dest.begin());
}
constexpr int action_x=267; // Buy or Sell
// The picture of the chosen item, from the stock list as it was before Item Info covered it.
inline void copy_chosen_icon(const Canvas& stock, Canvas& canvas, const DrawData& draw, int to_x, int to_y) {
    for (int row = 0; !stock.empty() && row < viewer_shop::list_rows; ++row) {
        const int ds_y = viewer_shop::list_icon_y + viewer_shop::list_row_h * row;
        if (row_selected(stock.data(), ds_y)) {
            stock_icon(stock.data(), canvas, *draw.assets, ds_y, to_x, to_y);
        }
    }
}
// The rows of a stock list in the narrow panel of dev_list_with_jobs.hpp. The Shop's page has that panel all the time; the
// Fitting Room only beside its jobs table, and says itself where its rows stand without it (`places`, closed_...).
class StockRows {
public:
    // `stock_screen` has the list, also while the quantity box covers it on `lower`.
    StockRows(const uint32_t* stock_screen, const uint32_t* lower, const DrawData& draw_data,
              const viewer_list_with_jobs::Motion& card_motion)
        : screen(stock_screen), heading_screen(lower), draw(draw_data), motion(card_motion),
          is_english(draw_data.language() == dev_game_language::Language::english) {
        place_headings();
        open_number_x = {35, is_english ? 74 : 68, 91};
    }

    // `count` rows stand on the DS screen. Beside the table there is room for four: the chosen one is among them.
    void set_rows(int count, int chosen) {
        constexpr int rows_shown = viewer_list_with_jobs::list_rows;
        row_count = count;
        ds_scroll_bar.h = viewer_shop::list_row_h * count;
        open_first_row = std::clamp(chosen - rows_shown + 1, 0, std::max(0, count - rows_shown));
    }

    // The box of quantity_beside_jobs covers the last two of the four rows.
    void keep_chosen_row_above_quantity(int count, int chosen) {
        open_first_row = std::clamp(chosen - 1, 0, std::max(0, count - 2));
    }

    bool has_row(int row) const { return row < row_count && row_present(screen, ds_row_y(row)); }
    bool is_chosen(int row) const { return row_selected(screen, ds_row_y(row)); }
    Rect ds_row(int row) const { return {13, ds_row_y(row), 196, 16}; }

    void draw_name(Canvas& canvas, int row, int x, int y) const {
        constexpr int room_end = 107; // before the price, which stands on the same line without the table
        constexpr int name_end = 137;
        stock_name(screen, canvas, ds_row_y(row), x, y, motion.late(room_end, name_end));
    }
    void draw_picture(Canvas& canvas, int row, int x, int y) const {
        stock_icon(screen, canvas, *draw.assets, ds_row_y(row), x, y);
        constexpr int below_name = 2; // beside the table the name stands above the picture and its edge would cover the sign
        NewItemSign::draw(screen, canvas, ds_row_y(row), x, y + motion.late(0, below_name));
    }
    void draw_number(Canvas& canvas, int row, int column, int x, int y) const {
        constexpr std::array<Rect, 3> ds_numbers{{{137, 0, 40, 16}, {183, 0, 27, 16}, {214, 0, 28, 16}}};
        Rect area = ds_numbers[static_cast<size_t>(column)];
        area.y = ds_row_y(row);
        ink(screen, canvas, area, x, y, number);
    }
    void draw_heading(Canvas& canvas, int heading, int x, int y) const {
        constexpr uint32_t ds_letter = 0xc78665;
        constexpr uint32_t open_letter = 0xe0a883; // clearer on the darker band
        const Rect& word = ds_headings[static_cast<size_t>(heading)];
        for (int row = 0; row < word.h; ++row) {
            for (int column = 0; column < word.w; ++column) {
                if (px(heading_screen, word.x + column, word.y + row) == ds_letter) {
                    canvas[static_cast<size_t>((y + row) * width + x + column)] =
                        motion.late_colour(ds_letter, open_letter);
                }
            }
        }
    }

    const uint32_t* screen;
    viewer_list_with_jobs::Places places;
    int row_count = 0;
    int first_row = 0;
    int open_first_row = 0;
    static constexpr viewer_list_with_jobs::Colours colours{
        .panel = 0xa25e41,
        .heading_band = 0x75412f,
        .mark = 0xd47a4a,
        .scroll_thumb = 0xffef6d,
        .scroll_track = 0x552424,
    };
    Rect ds_scroll_bar{238, viewer_shop::list_icon_y, 12, 0};
    std::array<int, 4> closed_heading_x{};
    std::array<int, 4> open_heading_x{};
    int closed_heading_y = 0;
    int open_heading_y = 0;
    std::array<int, 3> closed_number_x{};
    std::array<int, 3> open_number_x{};

protected:
    static int ds_row_y(int row) { return viewer_shop::list_icon_y + viewer_shop::list_row_h * row; }

    void place_headings() {
        if (is_english) {
            ds_headings = {{{17, 25, 37, 10}, {147, 25, 22, 10}, {175, 25, 37, 10}, {217, 25, 17, 10}}};
            open_heading_x = {11, 34, 59, 99};
            open_heading_y = 31;
            return;
        }
        const StockWords found(heading_screen);
        if (!found.ok()) {
            return;
        }
        std::copy_n(found.word.begin(), ds_headings.size(), ds_headings.begin());
        open_heading_x = stock_word_places_beside_jobs(found);
        open_heading_y = 28;
    }

    const uint32_t* heading_screen;
    const DrawData draw;
    const viewer_list_with_jobs::Motion& motion;
    const bool is_english;
    std::array<Rect, 4> ds_headings{};
};
} // namespace viewer_shop_cards
