// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// What the DS's 2D side lays over a full-screen picture (dev_full_picture.hpp), kept in its 16:9 version.
//
// The title's gold flash over "A2" is six half-transparent sprites, not 3D pieces: a picture made of the 3D
// pieces alone loses it. Here each pixel of the DS picture says what lies on it:
//   the 3D picture alone -> the wide picture's pixel;
//   a sprite this file can read, whose mix with the DS's 3D pixel gives exactly the DS pixel -> the same mix
//   with the wide picture's pixel;
//   anything else -> the DS pixel itself, so nothing the DS shows can disappear. Those are counted.
// 3D and mixed colours are 6 bits per channel in bytes 0..2 (r,g,b), as in the 2D engine.
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace full_over {
struct Sprite {uint32_t color=0;uint8_t priority=4;bool drawn=false,mixed=false;}; // mixed: a half-transparent sprite

// The sprites of one finished picture, for columns -margin..255+margin. Only sprites that touch the DS screen
// are read beyond its edges: a game may park unused ones just outside.
class Sprites {
    std::vector<Sprite> cell_;int margin_=0;bool any_=false;
public:
    bool any() const {return any_;}
    const Sprite& at(int x,int y) const {return cell_[static_cast<size_t>(y*(256+2*margin_)+x+margin_)];}
    // oam: 1024 bytes; palette: the 256 sprite colours; tile(address): one byte of sprite memory.
    // front: the 3D picture's own priority; sprites behind it are not seen.
    // Turned, bitmap and window sprites are left out (their pixels then stay as the DS drew them).
    template<class Tile> void read(uint32_t dispcnt,const uint8_t* oam,const uint16_t* palette,Tile&& tile,unsigned front,int margin){
        static constexpr uint8_t wide[3][4]={{8,16,32,64},{16,32,32,64},{8,8,16,32}},high[3][4]={{8,16,32,64},{8,8,16,32},{16,32,32,64}};
        margin_=margin;any_=false;cell_.assign(static_cast<size_t>(256+2*margin)*192u,Sprite{});
        if(!(dispcnt&0x1000u))return;
        for(int i=0;i<128;++i){
            const auto half=[&](int k){const uint8_t* p=oam+8*i+2*k;return static_cast<unsigned>(p[0]|(p[1]<<8));};
            const unsigned a=half(0),b=half(1),c=half(2),mode=(a>>10)&3u,shape=a>>14;
            if((a&0x300u) || mode>1u || shape==3u || ((c>>10)&3u)>front)continue;
            const int w=wide[shape][b>>14],h=high[shape][b>>14];
            int left=static_cast<int>(b&511u),top=static_cast<int>(a&255u);
            if(left>=256)left-=512;
            if(top>=192)top-=256;
            if(left+w<=0 || top+h<=0)continue;
            const bool deep=(a&0x2000u)!=0;   // 256 colours
            if(deep && (dispcnt&0x80000000u))continue;   // extended palettes: not read here
            const unsigned size=deep?64u:32u;
            for(int y=std::max(0,top);y<std::min(192,top+h);++y)for(int x=std::max(-margin,left);x<std::min(256+margin,left+w);++x){
                const unsigned u=static_cast<unsigned>((b&0x1000u)?w-1-(x-left):x-left),v=static_cast<unsigned>((b&0x2000u)?h-1-(y-top):y-top);
                unsigned at=(dispcnt&0x10u)?(c&1023u)*(32u<<((dispcnt>>20)&3u))+(v/8u*static_cast<unsigned>(w)/8u+u/8u)*size
                                           :((c&1023u)+v/8u*32u)*32u+u/8u*size;
                at+=(v&7u)*size/8u;
                const unsigned index=deep?tile(at+(u&7u)):(tile(at+(u&7u)/2u)>>((u&1u)*4u))&15u;
                if(!index)continue;
                Sprite& s=cell_[static_cast<size_t>(y*(256+2*margin_)+x+margin_)];
                const uint8_t priority=static_cast<uint8_t>((c>>10)&3u);
                if(s.drawn && s.priority<=priority)continue;   // the earlier sprite wins a tie
                const unsigned rgb=palette[deep?index:(c>>12)*16u+index];
                s={((rgb&31u)<<1)|((rgb&0x3e0u)<<4)|((rgb&0x7c00u)<<7),priority,true,mode==1u};any_=true;
            }
        }
    }
};
// The 2D engine's mix of two colours, eva and evb in sixteenths.
inline uint32_t mix(uint32_t a,uint32_t b,unsigned eva,unsigned evb){
    uint32_t out=0;
    for(unsigned k=0;k<24u;k+=8u)out|=std::min(63u,(((a>>k)&63u)*eva+((b>>k)&63u)*evb+8u)>>4)<<k;
    return out;
}
// A sprite over a 3D colour. blend: BLDCNT | BLDALPHA<<16.
inline uint32_t over(const Sprite& s,uint32_t below,uint32_t blend){
    return s.mixed && (blend&0x100u)?mix(s.color,below&0x3f3f3fu,std::min(16u,(blend>>16)&31u),std::min(16u,(blend>>24)&31u)):s.color;
}
// The 2D engine's fades of a 6-bit colour, step for step: a fade in 8 bits rounds differently, and then no
// pixel of a fading picture would be recognised.
inline uint32_t fade(uint32_t c,bool up,unsigned f,unsigned bias){
    uint32_t out=0;
    for(unsigned k=0;k<24u;k+=8u){const uint32_t v=(c>>k)&63u;out|=(up?std::min(63u,v+(((63u-v)*f+bias)>>4)):v-((v*f+bias)>>4))<<k;}
    return out;
}
// A finished mix as the screen shows it (MASTER_BRIGHT), 0x00RRGGBB.
inline uint32_t plain_rgb(uint32_t c,uint32_t master){
    const unsigned mode=(master>>14)&3u,f=std::min(16u,master&31u);
    if(mode==1u)c=fade(c,true,f,0);else if(mode==2u)c=fade(c,false,f,15);
    const auto wide=[](uint32_t v){v&=63u;return (v<<2)|(v>>4);};
    return (wide(c)<<16)|(wide(c>>8)<<8)|wide(c>>16);
}
// The same for a pixel of the 3D picture, which also has BLDY's fade when it is a first target.
inline uint32_t shown_rgb(uint32_t c,uint32_t blend,uint32_t evy,uint32_t master){
    const unsigned mode=(blend>>6)&3u,f=std::min(16u,evy&31u);
    if((blend&1u) && mode==2u)c=fade(c,true,f,8);else if((blend&1u) && mode==3u)c=fade(c,false,f,7);
    return plain_rgb(c,master);
}
// shown_rgb() for many pixels of one picture. The fades treat red, green and blue alike and each for itself, so a table
// of the 64 levels is enough.
class ShownColours {
public:
    ShownColours(uint32_t blend, uint32_t evy, uint32_t master) {
        for (uint32_t i = 0; i < 64u; ++i) {
            level[i] = shown_rgb(i | i << 8 | i << 16, blend, evy, master) & 255u;
        }
    }
    uint32_t operator()(uint32_t c) const {
        return level[c & 63u] << 16 | level[(c >> 8) & 63u] << 8 | level[(c >> 16) & 63u];
    }

private:
    uint32_t level[64];
};
// How much of a DS picture its 3D rows do not explain: pixels in all, and in the 8 columns at each edge, where
// a layer drawn by the 2D side would stop short of the wide picture's side strips.
struct Unexplained {unsigned all=0,left=0,right=0;};
template<class Shown> void unexplained_row(const uint32_t* native,const uint32_t* own,Unexplained& u,Shown&& shown){
    for(unsigned x=0;x<256u;++x)if((shown(own[x],x)&0xffffffu)!=(native[x]&0xffffffu)){++u.all;u.left+=x<8u;u.right+=x>=248u;}
}
struct Counts {uint64_t sprite=0,kept=0;};
// One row. `own`: the DS picture's 3D row (256); `wide`: the 16:9 one (256+2*margin); `native`: the DS picture.
// shown(c,column): a 3D colour as the window shows it; plain(c): the same for a finished mix (no 3D effects).
template<class Shown,class Plain>
void write_row(uint32_t* dst,const uint32_t* native,const uint32_t* own,const uint32_t* wide,unsigned margin,int y,
               const Sprites& sprites,uint32_t blend,Counts& counts,Shown&& shown,Plain&& plain){
    for(unsigned col=0;col<256u+2u*margin;++col){
        const int x=static_cast<int>(col)-static_cast<int>(margin);
        const uint32_t w=wide[col];const bool inside=x>=0 && x<256;
        const uint32_t n=inside?native[x]&0xffffffu:0u;
        if(!(w>>24)){if(inside)dst[col]=native[x];continue;}   // outside, the caller's own colour stays
        const Sprite* const s=sprites.any() && sprites.at(x,y).drawn?&sprites.at(x,y):nullptr;
        if(!inside){
            dst[col]=s?plain(over(*s,w,blend)):shown(w,col);
            continue;
        }
        if(s && (plain(over(*s,own[x],blend))&0xffffffu)==n){dst[col]=plain(over(*s,w,blend));++counts.sprite;}
        else if((shown(own[x],col)&0xffffffu)==n)dst[col]=shown(w,col);
        else{dst[col]=native[x];++counts.kept;}
    }
}
} // namespace full_over
