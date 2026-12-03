#pragma once
#include "dev_window_clan.hpp"

namespace viewer_system_config {
using namespace viewer_clan;
constexpr uint32_t ground=0x963c2c;

inline bool matches(const uint32_t* lower){
    if(!lower)return false;
    const auto rgb=[&](int x,int y){return lower[y*256+x]&0xffffffu;};
    // Two independent window outlines and the gold CONFIG lettering.
    return rgb(36,26)==0xef6545 && rgb(221,54)==0 && rgb(100,103)==0 &&
           rgb(38,32)==0xe7963c && rgb(40,30)==0xe7963c &&
           rgb(150,101)==ground && rgb(100,130)==0xef6545 && rgb(100,166)==0;
}

enum class Ink {original,row,detail,heading};
inline void ink(const uint32_t* src,int stride,Rect r,std::vector<uint32_t>& c,int x,int y,Ink style){
    for(int j=0;j<r.h;++j)for(int i=0;i<r.w;++i){
        uint32_t p=src[(r.y+j)*stride+r.x+i]&0xffffffu;
        if(p==ground)continue;
        if(style==Ink::row){
            if(p==0xffcf6d)p=0xdfd7cf;
            else if(p==0xff4d0c)p=0x3c1c1c;
        }else if(style==Ink::detail || style==Ink::heading){
            // Keep the DS letter shapes and inline icons, changing only the
            // ink and outline of the text to the clan parchment colours.
            if(p==0xdfd7cf || p==0xffcf6d)p=style==Ink::detail?0x573b2e:0x834634;
            else if(p==0x3c1c1c || p==0xff4d0c)p=0xe0c483;
        }
        c[(y+j)*width+x+i]=p;
    }
}

// With widescreen active the game's lower capture loses the beginning of a
// sentence. Take the complete live help from the wide plane, retaining the
// actual text and inline direction icon when the player changes a value.
inline void help(const uint32_t* src,int stride,std::vector<uint32_t>& c){
    const auto marked=[&](int x,int y){return (src[y*stride+x]&0xffffffu)!=ground;};
    bool two_lines=false;
    for(int x=8;x<stride-8 && !two_lines;++x)
        for(int y=132;y<140;++y)if(marked(x,y) || marked(x,y+24)){two_lines=true;break;}
    constexpr int left=222,right=367;
    int dx=left,dy=75;
    for(int row=0;row<(two_lines?2:1);++row){
        const int sy=two_lines?132+16*row:140;
        const auto occupied=[&](int x){
            for(int j=0;j<16;++j)if(marked(x,sy+j))return true;
            return false;
        };
        int last_end=-1,x=8;
        while(x<stride-8){
            while(x<stride-8 && !occupied(x))++x;
            if(x>=stride-8)break;
            const int start=x;
            int end=x+1;
            while(++x<stride-8 && x-end<3)if(occupied(x))end=x+1;
            const int word_width=end-start;
            // Preserve the inter-word spacing of the live line.
            const int gap=dx==left?0:last_end<0?3:start-last_end;
            if(dx!=left && dx+gap+word_width>right){dx=left;dy+=16;}
            else dx+=gap;
            if(word_width<=right-left && dy+16<=176)
                ink(src,stride,{start,sy,word_width,16},c,dx,dy,Ink::detail);
            dx+=word_width;
            last_end=end;
        }
    }
}

inline void back(const uint32_t* wide,int stride,std::vector<uint32_t>& c,Layout& hits){
    // The top-right native B control is flush with the display edge. Mirror
    // the left rim to finish its cap while preserving its B and return arrow.
    constexpr int dx=331,dy=174,w=39;
    constexpr int inset[]={7,5,4,3,2,1,1,0,0,0,0,0,0,1,1,2,3,4,5,7};
    const int left=stride-33;
    for(int j=0;j<20;++j){
        const int edge=inset[j];
        for(int i=edge;i<w-edge;++i){
            const int sx=i>=w-1-edge-3?left+w-1-i:std::min(left+i,stride-1);
            c[(dy+j)*width+dx+i]=wide[j*stride+sx]&0xffffffu;
        }
        const int n=std::min(w-edge,33)-edge;
        hits.map({223+edge,j,n,1},dx+edge,dy+j);
        const int tip=w-2*edge-n;
        if(tip>0)hits.map({256-tip,j,tip,1},dx+edge+n,dy+j);
    }
}

inline void change_hint(std::vector<uint32_t>& c,const viewer_law::Font& font,int x,int y,uint32_t codepoint){
    const int glyph=font.index(codepoint);
    constexpr uint32_t palette[]={0,0x8a432c,0x98482d,0xffe6ac};
    for(int j=0;j<16;++j)for(int i=0;i<16;++i){
        const int level=font.level(glyph,i,j);
        if(level)c[(y+j)*width+x+i]=palette[level];
    }
}

inline void config_card(const uint32_t* parchment,const DrawData& data,std::vector<uint32_t>& c){
    system_paper(parchment,c);
    // Match the clan card with a shorter footer under this four-row list.
    rounded(c,7,19,370,178,7,0x795637);
    card(c,7,17,370,178);
    rounded(c,11,21,362,24,5,0x813e2c);
    band(c,16,43,352,1,0xb77b48);
    band(c,17,172,350,1,0xc39f66);
    label(c,data,23,23,"CONFIG MENU",0x532b23,0x8b4630,0xffdda2);
    card(c,12,48,203,121);
    rounded(c,16,51,195,115,3,0x985234);
}

inline bool compose(const uint32_t* lower,const uint32_t* parchment,const DrawData& data,
                    std::vector<uint32_t>& c,Layout& hits,const uint32_t* wide,int wide_w){
    if(!matches(lower) || !wide || wide_w<256 || wide_w>512 || !data.assets || !data.assets->font.ok())return false;
    int selected=-1;
    for(int row=0;row<4;++row)
        if((lower[(44+16*row)*256+40]&0xffffffu)==0xffffa6)selected=row;
    if(selected<0 || (wide[wide_w-1]&0xffffffu)!=0x652c0c)return false;
    hits.pieces.clear();
    config_card(parchment,data,c);
    for(int row=0;row<4;++row){
        const int sy=38+16*row,dy=58+24*row;
        if(row==selected){
            rounded(c,17,dy,192,16,3,0xcf653c);
            rounded(c,19,dy+1,188,14,2,0xff7d4d);
            // This game's font contains the fullwidth angle glyphs.
            change_hint(c,data.assets->font,138,dy,0xff1c);
            change_hint(c,data.assets->font,203,dy,0xff1e);
        }
        ink(lower,256,{37,sy,9,16},c,20,dy,Ink::original);
        ink(lower,256,{47,sy,105,16},c,32,dy,Ink::row);
        ink(lower,256,{162,sy,56,16},c,146,dy,Ink::row);
        // Preserve each control's native input, including the value column.
        hits.map({35,sy,126,16},17,dy);
        hits.map({161,sy,58,16},143,dy);
        hits.map({209,sy,9,16},201,dy);
    }
    ink(lower,256,{47,38+16*selected,105,16},c,222,51,Ink::heading);
    band(c,222,66,145,1,0xc3a268);
    band(c,222,67,145,1,0xf7e1a4);
    help(wide,wide_w,c);
    back(wide,wide_w,c,hits);
    return true;
}
} // namespace viewer_system_config
