#pragma once
#include "dev_window_clan.hpp"

// The map remains live behind the three System commands. Read both labels and
// selection from the current lower screen, including disabled command colours.
namespace viewer_system_menu {
using namespace viewer_clan;
constexpr uint32_t transparent=0xffffffffu;
constexpr Rect bounds{246,2,125,87};
inline bool matches(const uint32_t* lower){
    auto rgb=[&](int x,int y){return lower[y*256+x]&0xffffffu;};
    constexpr uint32_t ground=0x963c2c;
    // Frame corners, open space beyond the three labels and a glyph in every row.
    if(rgb(181,10)!=0xef6545 || rgb(200,59)!=0 || rgb(237,15)!=ground ||
       rgb(237,33)!=ground || rgb(237,50)!=ground)return false;
    return rgb(197,15)!=ground && rgb(196,31)!=ground && rgb(196,49)!=ground;
}
inline void quick_card(const DrawData& data,std::vector<uint32_t>& c){
    c.assign(width*height,transparent);
    rounded(c,246,4,125,85,6,0x795637);
    card(c,246,2,125,85);
    rounded(c,249,5,119,22,4,0x813e2c);
    band(c,254,25,109,1,0xb77b48);
    label(c,data,254,6,"System",0x532b23,0x8b4630,0xffdda2);
    rounded(c,250,29,117,53,4,0xa35b3c);
}
inline void compose(const uint32_t* lower,const DrawData& data,std::vector<uint32_t>& c,Layout& hits){
    hits.pieces.clear();quick_card(data,c);
    for(int row=0;row<3;++row){
        const int sy=8+16*row,dy=30+17*row;
        if((lower[(sy+8)*256+189]&0xffffffu)==0xffffa6)
            rounded(c,252,dy,113,17,3,0x954a2a);
        for(int y=0;y<16;++y)for(int x=0;x<52;++x){
            const uint32_t ink=lower[(sy+y)*256+184+x]&0xffffffu;
            if(ink!=0x963c2c)c[(dy+y)*width+255+x]=ink;
        }
        // Both halves of the wider command are the same native button.
        hits.map({184,sy,56,16},252,dy);
        hits.map({184,sy,56,16},308,dy);
    }
}
}
