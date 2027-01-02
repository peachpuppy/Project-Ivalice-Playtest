#pragma once
// How far the game has opened one of its own message boxes, for the prompts drawn over our cards.
// Every message window keeps its size in +0x1A8 (4096 = full): it opens by 768 a picture
// (768, 1536 ... 3840, 4096; Fitting Room 4165-4170, Unit Menu Help 2163-2167) and closes by 768
// (3328, 2560 ... 256, then gone; Fitting Room 4324-4328, Item List hint 2604-2608). Drawing the box and
// the dimming at that size makes a prompt grow and shrink with the game, with no timer of our own.
// The rectangle at +0x10 is the window's; the teal inside it starts 2,2 further in and is 4,4
// smaller (hint 158x24 -> 154x20, sort question 233x72 -> 229x68, Optimize 226x72 -> 222x68,
// Fitting Room 184x24 -> 180x20).
#include "dev_window_clan.hpp"
#include "dev_window_shop.hpp"
#include <algorithm>

namespace viewer_prompt {
using viewer_clan::Rect;
constexpr int full=4096,step=768; // step: a window's growth per picture
inline int scale(const viewer_shop::Ram& r,uint32_t node){
    return std::clamp<int>(static_cast<int16_t>(r.u16(node+0x1a8)),0,full);
}
struct Prompt {int scale=0;Rect box{};uint32_t window=0;bool operator==(const Prompt&)const=default;}; // scale 0: none; window: its address
// The one open message window (a node that points at itself; kinds seen: Fitting Room 0x6, hint 0x106,
// sort question 0x166, Help 0x1066; the last digit is 6 while it opens and stands, 6 or 7 while it closes,
// and 0 once it is closed, which it can be with its old size). Only where viewer_item_cards::message_box would find it once it is
// full. The caller knows that the page on screen is its own.
inline Prompt find(const viewer_shop::Ram& r){
    const uint32_t manager=r.u32(0x021299ec);
    if(manager%4 || !r.ok(manager,4))return {};
    Prompt found;
    uint32_t previous=0,node=r.u32(manager);
    for(unsigned count=0;node;++count){
        if(count>=128 || node%4 || !r.ok(node,8) || r.u32(node)!=previous)return {};
        if(r.ok(node,0x28c) && r.u32(node+0x274)==node){
            const Rect box{r.u16(node+0x10)+2,r.u16(node+0x12)+2,r.u16(node+0x14)-4,r.u16(node+0x16)-4};
            const uint32_t mode=r.u32(node+0x270)&15;
            const int size=mode==6 || mode==7?scale(r,node):0;
            if(size && box.w>51 && box.h>13 && box.x+box.w<=255 && box.y<42 && box.y+box.h<=112){
                if(found.scale)return {}; // two at once: no answer rather than the wrong one
                found={size,box,node};
            }
        }
        previous=node;node=r.u32(node+4);
    }
    return found;
}
// Whether to draw the box without words: while it moves, and for the few pictures until a full one has its
// words (2 in the Fitting Room, 4170-4172). A full window that never gets any is not ours to show.
struct Waiting {
    static constexpr int limit=12;
    int pictures=0;
    bool box(const Prompt& p,bool words){
        if(p.scale<full || words){pictures=0;return p.scale && p.scale<full;}
        if(pictures<=limit)++pictures;
        return pictures<=limit;
    }
};
// `final` at this size, about its own middle, as the game draws it.
inline Rect grown(Rect final,int size){
    const int w=final.w*size/full,h=final.h*size/full;
    return {final.x+(final.w-w)/2,final.y+(final.h-h)/2,w,h};
}
// Part of the way from the clear picture to the dimmed one; exactly `dimmed` at full size.
inline uint32_t toward(uint32_t clear,uint32_t dimmed,int size){
    uint32_t out=0;
    for(int shift=0;shift<24;shift+=8){
        const int a=(clear>>shift)&255,b=(dimmed>>shift)&255;
        out|=static_cast<uint32_t>(a+(b-a)*size/full)<<shift;
    }
    return out;
}

// The DS's darkening of a screen behind some of its messages: black over it, 15/32 of each colour's six bits stay.
inline uint32_t darkened(uint32_t colour) {
    uint32_t result = 0;
    for (int shift = 0; shift < 24; shift += 8) {
        const uint32_t six_bits = ((colour >> (shift + 2)) & 63) * 15 / 32;
        result |= (six_bits << 2 | six_bits >> 4) << shift;
    }
    return result;
}

} // namespace viewer_prompt
