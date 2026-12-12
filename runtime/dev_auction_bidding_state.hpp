#pragma once

#include <array>
#include <cstdint>
#include "dev_window_shop.hpp"

namespace viewer_auction_bidding {

// `preview` (v0.4.3, gap 8): the lot preview before a round, decided by the viewer from game
// memory (dev_auction_preview.hpp); State::update never returns it.
enum class Presentation { native,live,hold,black,modal,closing_modal,preview };
struct Sample {unsigned x,y;uint32_t color;};
// The board frame, its striped background and six fixed row labels are independent
// of bids, clan names, the number of participants and the moving bonus markers.
constexpr std::array<Sample,6> board_samples{{
    {0,0,0xc7cf9e},{27,3,0x1c143c},{80,10,0x7db69e},
    {120,10,0x65a6a6},{244,170,0xe7efa6},{252,140,0xc7cf9e}
}};
constexpr std::array<Sample,7> ledger_samples{{
    {125,81,0x389acb},{125,97,0xaa4949},{125,113,0xc37138},
    {125,129,0xb29241},{125,145,0x829251},{125,161,0x518a61},
    {235,181,0x493879}
}};
inline uint32_t sample(const uint32_t* screen,unsigned x,unsigned y){return screen[y*256+x]&0xffffff;}

// The same original auction controller was observed through the six-clan
// intro, multiple bid intervals, round call and winner, before disposal.
// Inventory alone stays populated in the auction lobby and skipped rounds.
inline bool guest_owner(const uint8_t* ram){
    const viewer_shop::Ram r{ram};
    constexpr uint32_t widgets=0x02130fc8,count_addr=0x021310a8,bidding=0x02135ca4;
    const unsigned count=r.u32(count_addr);
    if(count==0 || count>28)return false;
    for(unsigned i=0;i<count;++i){
        const uint32_t p=r.u32(widgets+4*i);
        if(!(p&3) && r.ok(p,4) && r.u32(p)==bidding)return true;
    }
    return false;
}

// The board is already bright before the round introduction and remains
// bright after the winner is announced. Follow the game's auction task in
// the scheduler's live list to tell which part of the round is executing.
inline uint32_t round_resume(const uint8_t* ram){
    const viewer_shop::Ram r{ram};
    uint32_t task=r.u32(0x02125a28);
    for(unsigned n=0;n<64 && task && !(task&3) && r.ok(task,0x54);++n){
        if(r.u32(task+0x0c)==0x0201de9c && r.u32(task+0x48)==0x0213659c){
            constexpr uint32_t stack_size=0x2000;
            if(r.u32(task+0x50)!=stack_size || !r.ok(task,stack_size+0x60))return 0;
            // At the main routine's stack depth the saved PC is current.
            // While a nested animation is suspended it has pushed its
            // caller into the word just below that depth. After unwinding,
            // that word is stale and must not stand in for the saved PC.
            const uint32_t sp=r.u32(task+0x3c),main_sp=task+stack_size-4;
            if((sp&3) || sp<task+0x64 || sp>main_sp)return 0;
            const uint32_t resume=sp==main_sp?r.u32(task+0x40):r.u32(main_sp-4);
            return (resume&3)?0:resume;
        }
        task=r.u32(task+0x14);
    }
    return 0;
}
inline bool bidding_loop(const uint8_t* ram){
    const uint32_t resume=round_resume(ram);
    return resume>=0x0213d5e8 && resume<=0x0213d87c;
}

constexpr uint32_t faded_color(uint32_t color,int light){
    uint32_t result=0;
    for(unsigned shift:{0u,8u,16u}){
        const uint32_t channel=((((color>>shift)&255u)>>2)*light+8)>>4;
        result|=((channel<<2)|(channel>>4))<<shift;
    }
    return result;
}
template<std::size_t N>
inline int page_light(const uint32_t* screen,const std::array<Sample,N>& layout){
    const auto matches=[&](const Sample& p,int level){
        return sample(screen,p.x,p.y)==(level==16?p.color:faded_color(p.color,level));
    };
    // Test the normal fully lit board first. Only the first swatch is examined
    // for most unrelated menus, even when the card feature is enabled.
    for(int level=16;level>0;--level){
        if(!matches(layout[0],level))continue;
        unsigned matched=1;
        for(std::size_t i=1;i<N;++i)if(matches(layout[i],level))++matched;
        if(matched>=N-1)return level;
    }
    return -1;
}
inline bool black_screen(const uint32_t* screen){
    if(sample(screen,0,0) || sample(screen,128,96) || sample(screen,252,140))return false;
    for(unsigned i=0;i<256*192;++i)if(screen[i]&0xffffff)return false;
    return true;
}
inline bool announcement_blocks_buttons(const uint32_t* upper){
    // Native intro, called-round and winner notices darken the whole strip.
    // The bright 'Place your bids!' message is part of the bidding interval.
    const uint32_t middle=sample(upper,252,96),margin=sample(upper,252,140);
    return (middle>>16)<(margin>>16) && sample(upper,252,91)==middle &&
           sample(upper,252,101)==middle;
}
// Start opens a separate native dialog on black. Its frame appears before
// its lettering and cursor. Preserve this exact rectangle in every phase.
constexpr viewer_layout::Rect retire_rect{72,70,111,52};
inline bool retire_dialog(const uint32_t* lower){
    return sample(lower,71,70)==0 && sample(lower,183,71)==0 &&
           sample(lower,127,69)==0 && sample(lower,127,122)==0 &&
           sample(lower,75,70)==0xef6545 && sample(lower,180,70)==0xef6545 &&
           sample(lower,75,71)==0x963c2c && sample(lower,180,120)==0x963c2c;
}

struct State{
    int light=0,upper_light=0,lower_light=0;
    bool input_ready=false;
    void reset(){*this={};}
    Presentation update(const uint32_t* upper,const uint32_t* lower,const uint8_t* ram=nullptr){
        input_ready=false;
        const bool was_retiring=retiring;
        retiring=false;
        if(!upper || !lower){reset();return Presentation::native;}
        const bool active=ram && guest_owner(ram);
        if(ram && !active && !owned){reset();return Presentation::native;}
        upper_light=page_light(upper,board_samples);
        lower_light=page_light(lower,ledger_samples);
        if(upper_light>0 && lower_light>0){
            owned=true;
            light=lower_light;
            if(upper_light==16 && lower_light==16){
                input_ready=active && bidding_loop(ram) && !announcement_blocks_buttons(upper);
                return Presentation::live;
            }
            return Presentation::hold;
        }
        if(owned || active){
            const bool top_black=upper_light<0 && black_screen(upper);
            const bool bottom_black=lower_light<0 && black_screen(lower);
            if(top_black)upper_light=0;
            if(bottom_black)lower_light=0;
            if(top_black && retire_dialog(lower)){
                owned=retiring=true;
                lower_light=light=16;
                return Presentation::modal;
            }
            // The game moves the actual dialog to the upper LCD for its
            // closing frame. Its selection pixels can still change. A cold
            // restore identifies the same original Retire call on the stack.
            if(bottom_black && retire_dialog(upper) &&
               (was_retiring || (active && round_resume(ram)==0x0213d860))){
                owned=retiring=true;
                upper_light=light=16;
                return Presentation::closing_modal;
            }
            if(top_black && bottom_black){light=0;return Presentation::black;}
            if((top_black && lower_light>0) || (bottom_black && upper_light>0)){
                light=top_black?lower_light:upper_light;
                return Presentation::hold;
            }
            // Only bridge a partial redraw while the actual bid controller is
            // still active. The lower inventory may persist into other pages.
            if(active && lower_light>0 && owned){
                light=lower_light;
                return Presentation::hold;
            }
        }
        // The inventory can also be displayed on the upper screen before the
        // auction or on the lower screen during a skipped lot. Neither owns a bid.
        reset();return Presentation::native;
    }
private:
    bool owned=false,retiring=false;
};
}
