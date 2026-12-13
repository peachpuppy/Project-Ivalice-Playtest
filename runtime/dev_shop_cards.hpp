#pragma once
#include "dev_window_clan.hpp"
#include "dev_window_shop.hpp"

// The merchant still owns selection, inventory, prices, and all transactions.
// These pieces use that frame's real text and icons in the common Clan frame.
namespace viewer_shop_cards {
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
inline void text(Canvas& c,const DrawData& d,int x,int y,const std::string& s,bool on_paper=false){
    if(on_paper)viewer_clan::label(c,d,x,y,s,0xe8cc90,0xb38c5f,0x492923);
    else viewer_clan::label(c,d,x,y,s,0x502728,0x994e30,0xffebc2);
}
inline int advance(const DrawData& d,const std::string& s){
    int w=0;
    if(d.assets)for(char k:s)w+=d.assets->font.advance(d.assets->font.index(viewer_law::codepoint(k)));
    return w;
}
template<class Accept>
inline void ink(const uint32_t* src,Canvas& c,Rect r,int x,int y,Accept ok){
    const int nx=std::min({r.w,256-r.x,width-x}),ny=std::min({r.h,192-r.y,height-y});
    for(int j=std::max({0,-r.y,-y});j<ny;++j)for(int i=std::max({0,-x,-r.x});i<nx;++i){
        const uint32_t v=px(src,r.x+i,r.y+j);
        if(ok(v))c[(y+j)*width+x+i]=v;
    }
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
    for(int j=s0;j<s1;++j)for(int i=124;i<235;++i){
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
inline int gil_y(const uint32_t* l){
    for(int y=89;y<=158;++y)
        if(px(l,200,y)==0xcf6d55 && px(l,254,y)==0xcf6d55 && px(l,253,y+1)==0x9e3424)return y;
    return -1;
}
inline void balance(const uint32_t* l,Canvas& c,int right,int y){
    const int gy=gil_y(l);if(gy<0)return;
    int first=242;
    for(int i=177;i<242;++i)for(int j=1;j<=10;++j)
        if(px(l,i,gy+j)==0xffe7a6)first=std::min(first,i);
    const int start=right-(256-first);
    const auto glyph=[](uint32_t v){return v!=0x9e3424 && v!=0xcf6d55 && v!=0;};
    ink(l,c,{first,gy+1,256-first,10},start,y+3,glyph);
    ink(l,c,{162,gy+1,11,10},start-14,y+3,glyph);
}
inline void button_body(Canvas& c,int x,int y,int w){
    rounded(c,x,y,w,16,6,0x652c0c);rounded(c,x+1,y+1,w-2,14,5,0xffcf55);
    rounded(c,x+2,y+2,w-4,12,4,0xe7a634);
}
inline void action(Canvas& c,const DrawData& d,int x,int y,const char* title){
    button_body(c,x,y,23+advance(d,title));
    rounded(c,x+5,y+2,12,12,4,0x201c18);rounded(c,x+6,y+3,10,10,3,0xffffef);
    viewer_clan::label(c,d,x+7,y,"A",0xffffef,0xbbb8a0,0x201c18);
    viewer_clan::label(c,d,x+20,y,title,0xe7a634,0xcf8e3c,0x382818);
}
inline void shoulders(const uint32_t* l,Canvas& c,Layout& h,int x,int y){
    button_body(c,x,y,94);
    // Original white shoulder caps and lettering. Original panel edges and
    // shadows outside those glyphs must not appear in the new rounded pill.
    ink(l,c,{2,178,32,12},x+4,y+2,[](uint32_t v){return v==0xffffef || v==0 || v==0x6d6d5d;});
    ink(l,c,{34,178,54,12},x+37,y+2,lettering);
    h.map({0,177,90,14},x+2,y+1);
}
inline void back(const uint32_t* l,Canvas& c,Layout& h,int x,int y){
    button_body(c,x,y,38);
    int sy=168;while(sy<187 && px(l,250,sy)!=0x652c0c)++sy;
    if(sy+15>192)return;
    int first=250;while(first>216 && px(l,first-1,sy)==0x652c0c)--first;
    if(first<227 || first>233)return;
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
inline bool row_selected(const uint32_t* l,int sy){
    for(int y=sy+2;y<sy+14;++y)if(px(l,110,y)==0xff7d4d)return true;
    return false;
}
inline bool row_present(const uint32_t* l,int sy){
    for(int y=sy;y<sy+16;++y)for(int x=29;x<84;++x)
        if(px(l,x,y)==0xdfd7cf || px(l,x,y)==0x6d6965)return true;
    return false;
}
inline bool stock_letter(uint32_t v){return lettering(v) || v==0x6d6965 || v==0x1c0c0c;}
inline void stock_row(const uint32_t* l,Canvas& c,Layout& h,const viewer_law::Assets& a,int sy,int dy,bool selected){
    if(selected)rounded(c,12,dy,194,16,4,0xd47a4a);
    ink(l,c,{13,sy,16,16},14,dy,[&](uint32_t v){return palette_pixel(a,v);});
    // Long stock names get the full space before the first price digit.
    int last=107;
    bool overflow=false;
    for(int j=0;j<16;++j)for(int x=107;x<136;++x)overflow|=stock_letter(px(l,x,sy+j));
    if(overflow){
        // Stop between letters. The detail pane shows the entire selected name.
        last=101;
        for(int x=101;x>92;--x){
            bool blank=true;
            for(int j=0;j<16;++j)blank&=!stock_letter(px(l,x,sy+j));
            if(blank){last=x;break;}
        }
        for(int x=last+2;x<last+7;x+=2)c[(dy+11)*width+x]=0xdfd7cf;
    }
    ink(l,c,{29,sy,last-29,16},30,dy,stock_letter);
    ink(l,c,{136,sy,40,16},106,dy,number);
    ink(l,c,{182,sy,27,16},145,dy,number);
    ink(l,c,{213,sy,28,16},172,dy,number);
    h.map({13,sy,196,16},12,dy);
}
inline bool quantity(const uint32_t* l){
    return px(l,0,66)==0xe7a655 && px(l,250,66)==0xe7a655 &&
           px(l,0,100)==0xe7a655 && px(l,250,101)==0xae652c;
}
inline bool quantity_sliding(const uint32_t* l){
    for(int y=68;y<101;y+=2)if(px(l,6,y)==0xe7a655 && px(l,248,y)==0xe7a655)return true;
    return false;
}
constexpr int quantity_total_right=202; // last TOTAL ink column; the card's inner border is x 206
inline void quantity_card(const uint32_t* l,Canvas& c,Layout& h,const DrawData& d,int y){
    rounded(c,11,y,197,41,4,0xf2d394);rounded(c,12,y+1,195,39,3,0xa6623e);
    band(c,15,y+3,189,13,0x75412f);
    text(c,d,17,y+1,"ITEM");text(c,d,100,y+1,"PRICE");text(c,d,164,y+1,"TOTAL");
    ink(l,c,{5,77,96,16},14,y+18,[&](uint32_t v){return lettering(v) || palette_pixel(*d.assets,v);});
    ink(l,c,{112,79,44,13},80,y+17,[](uint32_t v){return v==0xf7b665 || v==0x4d140c;});
    ink(l,c,{156,68,17,33},127,y+6,[](uint32_t v){return v==0 || v==0xd76d14 ||
        v==0xffffef || v==0xffefae || v==0x5d1c14 || v==0x96342c;});
    // TOTAL: the game right-aligns the amount near its own box edge, which lands on the card's border here
    // (Codex Dec 10: "80" touched the outline). Keep it right-aligned, ending 4 pixels inside the inner border.
    const auto total_ink=[](uint32_t v){return v==0x4d140c || v==0x5d1c14 || v==0xffefae;};
    int total_right=-1;
    for(int x=237;x>=174 && total_right<0;--x)
        for(int sy=79;sy<92;++sy)if(total_ink(px(l,x,sy))){total_right=x;break;}
    ink(l,c,{174,79,64,13},total_right<0?147:std::min(147,quantity_total_right-(total_right-174)),y+17,total_ink);
    h.map({156,68,17,33},127,y+6);
}
struct Description {
    std::array<Rect,5> lines{};
    int count=0;
};
inline Description find_description(const uint32_t* l,int gy){
    Description result;
    int first=-1;
    for(int y=gy+12;y<=175;++y){
        bool has_ink=false;
        if(y<175)for(int x=4;x<249 && !has_ink;++x)has_ink=px(l,x,y)==0xdfd7cf;
        if(has_ink && first<0)first=y;
        if(!has_ink && first>=0){
            if(result.count<static_cast<int>(result.lines.size()))
                result.lines[result.count++]={4,first-1,245,y-first+2};
            first=-1;
        }
    }
    return result;
}
struct FooterLines {
    std::array<Rect,10> lines{};
    int count=0;
    void append(const uint32_t* lower,Rect r,bool narrow){
        constexpr int column_width=190;
        auto column_has_ink=[&](int x){
            for(int j=0;j<r.h;++j)if(lettering(px(lower,x,r.y+j)))return true;
            return false;
        };
        while(r.w && !column_has_ink(r.x+r.w-1))--r.w;
        if(narrow && r.w>column_width){
            // Break at a word space if possible. A native line is at most 245
            // pixels, so the remainder always fits the second line.
            int gap=0,split=column_width,between_letters=column_width;
            bool word=false;
            for(int i=0;i<column_width;++i){
                if(column_has_ink(r.x+i))gap=0;
                else{
                    ++gap;between_letters=i+1;
                    if(gap>=3 && i>=r.w-column_width){word=true;split=i+1;}
                }
            }
            if(!word)split=std::max(r.w-column_width,between_letters);
            lines[count++]={r.x,r.y,split,r.h};
            r.x+=split;r.w-=split;
            while(r.w && !column_has_ink(r.x)){++r.x;--r.w;}
        }
        if(r.w)lines[count++]=r;
    }
};
inline bool affinity_ink(uint32_t v){
    const int r=v>>16,g=v>>8&255,b=v&255;
    return b>r+8 || g>r+16 || (r>178 && (g>112 || b>92)) || v==0x4d1c3c || v==0x14140c;
}
inline void paper_line(const uint32_t* l,Canvas& c,Rect r,int dx,int dy,bool element=false){
    // The elemental symbol has a shorter or taller ascent than adjacent letters.
    // Only this first line has artwork; the remaining description is plain text.
    if(element){--r.y;++r.h;}
    for(int j=0;j<r.h && j+dy<height;++j)for(int i=0;i<r.w && dx+i<width;++i){
        const auto v=px(l,r.x+i,r.y+j);
        if(lettering(v))c[(dy+j)*width+dx+i]=v==0xdfd7cf?0x492923:0xe8cc90;
        else if(element && i<145 && affinity_ink(v))c[(dy+j)*width+dx+i]=v;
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
        if(px(u,26+i,sy+12+j)==0xfbfbeb)c[(y+j+1)*width+x+i+1]=0xb38c5f;
    for(int j=0;j<11;++j)for(int i=0;i<26;++i)
        if(px(u,26+i,sy+12+j)==0xfbfbeb)c[(y+j)*width+x+i]=0x492923;
}
inline void details(const uint32_t* u,const uint32_t* rows,const uint32_t* l,Canvas& c,const DrawData& d,
                    const viewer_shop::Item& it,int row,int y,const Description& desc,bool info=false,bool compact=false){
    if(row>=0)ink(rows,c,{13,37+17*row,16,16},215,y,[&](uint32_t v){return palette_pixel(*d.assets,v);});
    if(it.name[0])text(c,d,row>=0?234:216,y,it.name,true);
    else if(row>=0)ink(rows,c,{29,37+17*row,117,16},234,y,lettering);
    band(c,216,y+17,154,1,0xc39f66);y+=19;
    const int stats=stat_count(it),columns=compact || stats>3?2:1,stat_step=compact?12:13;
    int n=0;
    for(int k=0;k<viewer_shop::stat_count;++k)if(it.stat[k]){
        const int col=n%columns,yy=y+stat_step*(n/columns),x=216+col*78;
        const std::string val="+"+std::to_string(it.stat[k]);
        text(c,d,x,yy,viewer_shop::stat_label[k],true);
        text(c,d,(columns==1?370:x+77)-advance(d,val),yy,val,true);++n;
    }
    y+=stat_step*((n+columns-1)/columns);
    if(it.element && desc.count){
        paper_line(l,c,desc.lines[0],216,y+1,true);y+=14;
    }
    if(it.effect && desc.count>1){
        paper_line(l,c,desc.lines[1],216,y+1);y+=14;
    }
    if(!it.ability_count){
        if(it.ok && !it.plain && !info)text(c,d,216,y,"Teaches none",true);
        return;
    }
    text(c,d,216,y,"ABILITIES",true);text(c,d,356,y,"AP",true);y+=compact?13:15;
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
inline bool help_box(const uint32_t* l){
    return px(l,8,8)==0x963c2c && px(l,245,45)==0x963c2c;
}
inline void help_button(const uint32_t* lower,Canvas& c,Layout& hits){
    // The Y control slides independently of the blue card: its first two
    // bright pixels at y=178 lie eight pixels inside the native medallion.
    int first=145;
    while(first<247 && !(px(lower,first,178)==0xffffef && px(lower,first+1,178)==0xffffef))++first;
    if(first>=247)return;
    const int x=first-8;
    button_body(c,309,195,60);
    ink(lower,c,{x,176,40,13},317,196,[](uint32_t v){return lettering(v) || v==0xffffef || v==0 || v==0x6d6d5d;});
    hits.map({x,176,std::min(50,256-x),16},313,195);
}
inline void stock_heading(const uint32_t* l,Canvas& c,int y){
    const auto label=[](uint32_t v){return v==0xc78665;};
    ink(l,c,{6,25,48,10},12,y,label);
    ink(l,c,{146,25,22,10},110,y,label);
    ink(l,c,{174,25,37,10},140,y,label);
    ink(l,c,{216,25,17,10},185,y,label);
}
inline void scroll(const uint32_t* l,Canvas& c,Layout& h,int y,int count){
    if(!count)return;
    for(int n=0;n<count*17;++n)for(int i=0;i<14;++i){
        const uint32_t v=px(l,236+i,37+n);
        if(v==0xf7961c || v==0xffef6d || v==0x552424)
            c[(y+n*16/17)*width+196+i]=v;
    }
    for(int n=0;n<count;++n)h.map({236,37+n*17,14,16},196,y+n*16);
}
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
struct State {
    bool visible=false;
    Canvas canvas;
    Layout hits;
    bool confirm_at(int x,int y)const {
        return confirm_width && x>=267 && x<267+confirm_width && y>=195 && y<211;
    }
    void reset(){
        visible=false;canvas.clear();hits.pieces.clear();visit={};room.clear();stock.clear();
        background.clear();sheet.clear();stock_face.clear();opening=true;sliding=false;confirm_width=0;
    }
    void update(const uint32_t* upper,const uint32_t* lower,const uint32_t* wide,int stride,
                const viewer_shop::Tracker& shop,const viewer_law::Assets& assets){
        if(!upper || !lower || !assets.font.ok() || shop.unit_list || !shop.visit.list){
            if(visible)reset();
            return;
        }
        const bool list=viewer_shop::buy_list(lower);
        const bool changed=shop.visit.list!=visit.list || shop.visit.mode!=visit.mode;
        if(changed){
            opening=true;sliding=false;sheet.clear();stock_face.clear();
            background.assign(width*height,0x162334);
            if(!list && !viewer_shop::item_info(lower)){
                const bool is_wide=wide && stride>=256;
                const uint32_t* scene=is_wide?wide:lower;
                const int sw=is_wide?stride:256;
                // Preserve the room's original proportions on the first and last frames.
                const int scene_w=std::min(width,(sw*height+96)/192);
                const int margin=(width-scene_w)/2;
                for(int y=0;y<height;++y)for(int x=0;x<scene_w;++x)
                    background[y*width+margin+x]=scene[(y*192/height)*sw+x*sw/scene_w];
            }
        }
        const int blue=info_left(lower);
        if(blue>0 && stock_face.empty() && !stock.empty())stock_face=sheet;
        if(blue<0 && !stock_face.empty()){
            sheet.swap(stock_face);
            stock_face.clear();
        }
        canvas.swap(sheet);
        draw_card(upper,lower,shop,assets,blue);
        canvas.swap(sheet);
        const int list_top=list?24:moving_list_top(lower);
        if(list || blue>0){opening=false;sliding=false;}
        if(!opening && !list && !stock.empty() && shop.stock_info_open){
            // This is a page change inside one merchant card. Keep the stock
            // underneath while the native side panel enters or leaves. The
            // game also keeps this control alive while neither page is drawn.
            canvas=sheet;
            constexpr int settled_left=113;
            if(blue>settled_left && !stock_face.empty()){
                // Slide both page interiors across the same stationary frame.
                // Moving the source origin keeps letters intact at the join.
                constexpr int left=8,inside=width-2*left;
                const int incoming=(256-blue)*inside/(256-settled_left);
                const int outgoing=inside-incoming;
                for(int y=stock_top+4;y<height-4;++y){
                    const int row=y*width+left;
                    std::copy_n(stock_face.data()+row+incoming,outgoing,canvas.data()+row);
                    std::copy_n(sheet.data()+row,incoming,canvas.data()+row+outgoing);
                }
            }
            if(blue<0 || blue>settled_left){hits.pieces.clear();confirm_width=0;}
            return;
        }
        if(list_top>24){sliding=true;}
        if(!opening && !sliding){canvas=sheet;return;}
        // Both the room and the merchant list remain lit while the separate
        // upper item screen changes. Follow the lower list's actual travel.
        canvas=background;hits.pieces.clear();confirm_width=0;
        if(list_top<0)return;
        const int offset=(list_top-24)*height/192;
        frame_room(canvas,background,offset);
        if(opening){
            // The first visit has no old stock to display. Use only the complete
            // item rows that have actually arrived on the moving lower screen.
            const int shift=list_top-24;
            card(sheet,8,stock_body,204,80);
            rounded(sheet,10,stock_body+2,200,76,4,0xa25e41);
            Layout inactive;
            for(int n=0;n<4;++n){
                const int sy=37+shift+17*n;
                if(sy+16>192)break;
                if(row_present(lower,sy))stock_row(lower,sheet,inactive,assets,sy,stock_body+17+16*n,row_selected(lower,sy));
            }
        }
        for(int y=0;y+offset<height;++y)for(int x=0;x<width;++x){
            const int src=y*width+x;
            if(sheet[src]!=room[src])canvas[src+offset*width]=sheet[src];
        }
    }
private:
    void draw_card(const uint32_t* upper,const uint32_t* lower,
                   const viewer_shop::Tracker& shop,const viewer_law::Assets& assets,int blue){
        const bool list=viewer_shop::buy_list(lower);
        const DrawData draw{&assets};
        const char* verb=shop.visit.mode==viewer_shop::Mode::sell?"Sell":"Buy";
        if(shop.visit.list!=visit.list || shop.visit.mode!=visit.mode){
            visible=true;visit=shop.visit;stock.clear();
            room=background;
            frame_room(room,background,0);
            canvas=room;card(canvas,3,stock_top,378,214-stock_top);
            rounded(canvas,7,stock_top+4,370,21,4,0x813e2c);text(canvas,draw,12,stock_top+6,verb);
        }
        // A held page never enables touch controls from the preceding layout.
        hits.pieces.clear();confirm_width=0;
        if(blue>0){
            if(!shop.detail_ready || !viewer_shop::item_top(upper))return;
            canvas=room;card(canvas,3,stock_top,378,214-stock_top);
            rounded(canvas,7,stock_top+4,370,21,4,0x813e2c);text(canvas,draw,12,stock_top+6,"Item Info");
            card(canvas,9,stock_body,198,190-stock_body);text(canvas,draw,16,stock_body+4,"ABILITIES",true);
            if(!shop.item.ability_count && shop.item.ok)text(canvas,draw,17,stock_body+23,"Teaches none",true);
            // Keep each real Info row's selection, sprites and lettering from
            // the lower page at the original pixel size and touch coordinates.
            else for(int n=0;n<3;++n){
                const Rect r{blue,63+n*35,std::min(188,256-blue),32};
                if(n<shop.item.ability_count){
                    band(canvas,14,stock_body+21+n*35,188,32,0x2496a6);
                    ink(lower,canvas,r,14,stock_body+21+n*35,[](uint32_t v){return v!=0x2496a6;});
                }
                hits.map(r,14,stock_body+21+n*35);
            }
            const auto* item_screen=stock.empty()?lower:stock.data();
            const int gy=gil_y(item_screen);
            const auto desc=gy>=0?find_description(item_screen,gy):Description{};
            details(upper,item_screen,item_screen,canvas,draw,shop.item,-1,stock_body,desc,true,
                    detail_height(draw,shop.item,false)>192-stock_body);
            shoulders(lower,canvas,hits,10,195);
            help_button(lower,canvas,hits);
            if(help_box(lower)){
                rounded(canvas,60,73,264,58,5,0x653425);rounded(canvas,61,74,262,56,4,0x963c2c);
                ink(lower,canvas,{7,8,242,45},70,80,lettering);
                hits.pieces.clear();hits.map({6,6,244,49},69,79);
            }
            return;
        }
        const int gy=gil_y(lower);
        const bool qty=quantity(lower);
        if(!list || gy<0 || (quantity_sliding(lower) && !qty))return;
        // The thin red strip travels independently from the list. Wait for its
        // coin and the right-hand currency lettering to reach their normal positions.
        const bool wallet_ready=px(lower,166,gy+5)==0xffcf55 && px(lower,250,gy+5)==0x551400;
        if(!wallet_ready && !stock.empty())return;
        const Description desc=find_description(lower,gy);
        int foot_lines=0;
        for(int n=0;n<desc.count;++n)if(!moves_to_detail(n,shop.item))++foot_lines;
        constexpr int top=stock_top,body=stock_body;
        const int available=192-13*foot_lines-body-3;
        const bool compact=detail_height(draw,shop.item,false)>available;
        const bool narrow=compact && detail_height(draw,shop.item,true)>available;
        FooterLines footer;
        for(int n=0;n<desc.count;++n)
            if(!moves_to_detail(n,shop.item))footer.append(lower,desc.lines[n],narrow);
        const int desc_top=192-13*footer.count;
        const int stock_rows=std::clamp((gy-viewer_shop::list_icon_y)/viewer_shop::list_row_h,0,viewer_shop::list_rows);
        const int capacity=std::max(0,(desc_top-body-20)/16);
        const uint32_t* stock_pixels=qty && !stock.empty()?stock.data():lower;
        if(!qty)stock.assign(lower,lower+256*192);
        canvas=room;
        card(canvas,3,top,378,214-top);rounded(canvas,7,top+4,370,21,4,0x813e2c);
        text(canvas,draw,12,top+6,verb);
        category(lower,canvas,hits,44,top+6);balance(lower,canvas,370,top+6);
        card(canvas,8,body,204,desc_top-body-2);
        rounded(canvas,10,body+2,200,desc_top-body-6,4,0xa25e41);
        band(canvas,13,body+3,194,13,0x75412f);
        stock_heading(lower,canvas,body+5);
        int selected=-1;
        for(int n=0;n<stock_rows;++n)if(row_selected(stock_pixels,37+17*n))selected=n;
        // On the first frame after loading straight into a quantity dialog the
        // second native row may already be covered. Show only intact pixels.
        const int max_qty_rows=stock.empty()?1:2;
        const int shown=std::min(stock_rows,qty?std::min(max_qty_rows,std::max(0,(desc_top-body-64)/16)):capacity);
        const int first=std::clamp(selected-shown+1,0,std::max(0,stock_rows-shown));
        for(int n=first;n<first+shown;++n){
            const int sy=37+17*n;
            if(row_present(stock_pixels,sy))
                stock_row(stock_pixels,canvas,hits,assets,sy,body+17+16*(n-first),n==selected);
        }
        if(qty){
            hits.pieces.clear();quantity_card(lower,canvas,hits,draw,body+18+16*shown);
        }else scroll(lower,canvas,hits,body+17,shown);
        if(shop.detail_ready && (shop.item.ok || selected>=0)){
            const int light=viewer_shop::item_top_light(upper);
            if(light>=248)details(upper,stock_pixels,lower,canvas,draw,shop.item,selected,body,desc,false,compact);
            else if(light>0){
                const Canvas paper=canvas;
                details(upper,stock_pixels,lower,canvas,draw,shop.item,selected,body,desc,false,compact);
                for(int y=body;y<(narrow?195:desc_top);++y)for(int x=215;x<375;++x){
                    const int i=y*width+x;
                    if(canvas[i]==paper[i])continue;
                    uint32_t mixed=0;
                    for(int shift=0;shift<24;shift+=8)
                        mixed|=(((canvas[i]>>shift&255)*light+(paper[i]>>shift&255)*(256-light)+128)>>8)<<shift;
                    canvas[i]=mixed;
                }
            }
        }
        band(canvas,13,desc_top-1,narrow?195:358,1,0xc39f66);
        int dy=desc_top;
        for(int n=0;n<footer.count;++n){
            paper_line(lower,canvas,footer.lines[n],15,dy);dy+=13;
        }
        if(!qty)shoulders(lower,canvas,hits,10,195);
        action(canvas,draw,267,195,verb);
        if(shop.detail_ready && (selected>=0 || qty))confirm_width=23+advance(draw,verb);
        back(lower,canvas,hits,332,195);
    }
private:
    static bool moves_to_detail(int line,const viewer_shop::Item& it){
        return (it.element && line==0) || (it.effect && line==1);
    }
    viewer_shop::Visit visit{};
    int confirm_width=0;
    Canvas room,stock,background,sheet,stock_face;
    bool opening=true,sliding=false;
};
} // namespace viewer_shop_cards
