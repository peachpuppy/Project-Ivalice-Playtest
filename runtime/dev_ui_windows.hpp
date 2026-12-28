#pragma once
/* Where the game's text windows will stand once open. A window opens and closes by growing from,
 * and shrinking to, its centre, but its list entry holds the final box all the time. The 16:9 view
 * moves a card to the widened edge when it touches the DS edge; a growing box does not touch it
 * yet, so the Main Menu opened one side width too far in and jumped to the edge when full (story
 * file 1, frames 1827-1832). Read-only; plain memory, no melonDS or window types. */
#include "dev_area_map_panel.hpp"
#include "dev_ui_card.hpp"
#include <cstdint>
#include <cstring>

namespace dev_ui {
constexpr int max_windows=16;
struct Window {int x=0,y=0,w=0,h=0;bool centre=false;}; // centre: stays at its DS place
constexpr uint32_t window_list=0x021299ec; // -> manager -> first node; node: previous, next, +10 box, +270 mode

// The System menu's command list (Save, Load, Config: messages 9029, 9030, 9032). It stays in the centre: our own card
// stands there and reads the box on its DS columns, also while it opens and closes (dev_system_menu.hpp).
constexpr bool is_system_menu(uint32_t first_two,uint32_t third){return first_two==0x23462345u && (third&0xffffu)==0x2348u;}
inline int read_windows(const uint8_t* ram,Window* out,int cap=max_windows){
    constexpr uint32_t base=0x02000000u,size=0x400000u;
    auto ok=[&](uint32_t a,uint32_t n){return a%4==0 && a>=base && a-base<=size-n;};
    auto word=[&](uint32_t a){uint32_t v=0;for(int i=0;i<4;++i)v|=static_cast<uint32_t>(ram[a-base+static_cast<uint32_t>(i)])<<(8*i);return v;};
    if(!ram)return 0;
    const uint32_t manager=word(window_list);
    if(!ok(manager,4))return 0;
    int n=0;uint32_t previous=0,node=word(manager);
    for(int count=0;node;++count){
        if(count>=128 || !ok(node,0x28c) || word(node)!=previous)return 0;
        const uint32_t at=word(node+0x10),box=word(node+0x14);
        const bool system=ok(node,0x6a4) && is_system_menu(word(node+0x69c),word(node+0x6a0));
        const Window w{static_cast<int16_t>(at&0xffffu),static_cast<int16_t>(at>>16),
                       static_cast<int16_t>(box&0xffffu),static_cast<int16_t>(box>>16),system};
        if(word(node+0x270) && w.w>0 && w.h>0 && n<cap)out[n++]=w;
        previous=node;node=word(node+4);
    }
    return n;
}
// The side (-1 left, +1 right, 0 none) of the window a group is opening into or closing from: the
// group is concentric with the window's box and not larger (box 172,4 80x65: drawn 172..251 x 4..68).
// Four columns from the DS edge is an edge window, as the open Main Menu is: its last letter cell
// reaches column 254.
inline int window_side(const Card& g,const Window* windows,int n){
    for(int k=0;k<n;++k){
        const Window& w=windows[k];
        if(w.centre)continue;
        const int x0=w.x,x1=w.x+w.w-1,y0=w.y,y1=w.y+w.h-1;
        if(g.x0<x0-1 || g.x1>x1+1 || g.y0<y0-1 || g.y1>y1+1)continue;
        const int cx=(g.x0+g.x1)-(x0+x1),cy=(g.y0+g.y1)-(y0+y1); // twice the distance
        if(cx<-4 || cx>4 || cy<-4 || cy>4)continue;
        const bool left=x0<=5,right=x1>=251;
        return left==right?0:left?-1:1;
    }
    return 0;
}
// A group that is the System menu's window, growing, shrinking or open. The open one is wider than its box: the letter
// cells have empty columns at their right, and in French the longest word's last cell touches the DS edge.
inline bool stays(const Card& g,const Window* windows,int n){
    for(int k=0;k<n;++k){
        const Window& w=windows[k];
        const int x0=w.x,x1=w.x+w.w-1,y0=w.y,y1=w.y+w.h-1;
        if(!w.centre || g.x0<x0-1 || g.x1>x1+panel_cell_size || g.y0<y0-1 || g.y1>y1+1)continue;
        const int cx=(g.x0+g.x1)-(x0+x1),cy=(g.y0+g.y1)-(y0+y1);
        if((cx>=-4 && cx<=4 && cy>=-4 && cy<=4) || (g.x0<=x0+1 && g.y0<=y0+1 && g.y1>=y1-1))return true;
    }
    return false;
}
// After plan(): the System menu's window stays; groups that are opening or closing windows and do not touch the DS edge yet take the
// shift of the open window.
inline void place_windows(const Card* cards,int n,int extra,Result& r,const Window* windows,int windows_n){
    n=std::min(n,max_cards);
    if(windows_n<=0)return;
    for(int k=0;k<n;++k){
        const size_t u=static_cast<size_t>(k);
        if(r.bar[u] || cards[k].pointer || r.group[u]!=k)continue;
        const Card g=group_box(cards,n,r,k);
        const int side=window_side(g,windows,windows_n);
        const bool stay=!side && stays(g,windows,windows_n);
        if(stay || (side && !r.dx[u]))for(int j=k;j<n;++j)if(r.group[static_cast<size_t>(j)]==k && !r.bar[static_cast<size_t>(j)])
            r.dx[static_cast<size_t>(j)]=stay?0:side*extra;
    }
}
}
