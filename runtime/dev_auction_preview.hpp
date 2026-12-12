#pragma once
// v0.4.3 (top-screen audit, gap 8): the auction lot preview in widescreen.
//
// Before each round the game shows the lot preview on its lower screen (the area map, the CHAMP
// blurb, then "The auction is about to begin. Round 1: Camoa" Take Part / Skip, or "Skip this
// round?") and this round's board on its upper screen: ROUND 1/3, the area, the token each button
// bids, R PASS and the TOKEN LIST with every clan's tokens. Widescreen used to show only the lower
// screen, 4:3 between black bars. Now the existing bidding card (dev_auction_bidding.hpp) presents
// it: the lower screen in the card's arena, the board beside it (Card::draw_preview).
//
// Game state decides, not pixels: the game's auction task (the same scheduler entry the bidding
// card follows, round_resume) is paused inside its lot-preview call (resume 0x0213d3b8) and the
// preview's own widget 0x021381f0 is in the widget list. Measured with game-memory snapshots on
// the spare laptop (Camoa auction save, rounds taken and skipped; report v043-gaps-678): from the
// fade-in (4450) through the Take Part / Skip box, "Skip this round?" and the fade-out after Take
// Part (4645); the bidding widget 0x02135ca4 replaces it from the black frame on (4660). The
// pixels only give the board's brightness (the game fades both screens together).
// Pure logic (no Win32): tests/dev_window_auction_preview_test.cpp.
#include "dev_auction_bidding_state.hpp"

namespace viewer_auction_preview {

constexpr uint32_t preview_resume=0x0213d3b8u; // auction task: inside the lot-preview call
constexpr uint32_t preview_widget=0x021381f0u; // the lot preview's first widget (map page)

inline bool widget_open(const uint8_t* ram,uint32_t vtable){
    const viewer_shop::Ram r{ram};
    constexpr uint32_t widgets=0x02130fc8,count_addr=0x021310a8;
    const unsigned count=r.u32(count_addr);
    if(count==0 || count>28)return false;
    for(unsigned i=0;i<count;++i){
        const uint32_t p=r.u32(widgets+4*i);
        if(!(p&3) && r.ok(p,4) && r.u32(p)==vtable)return true;
    }
    return false;
}
inline bool guest_preview(const uint8_t* ram){
    return ram && viewer_auction_bidding::round_resume(ram)==preview_resume && widget_open(ram,preview_widget);
}

// The board's brightness on the DS upper screen: 1..16 while it is drawn (the same art and
// samples as the bidding ledger), 0 while the screen is black (fades), -1 otherwise.
inline int board_light(const uint32_t* upper){
    if(!upper)return -1;
    const int light=viewer_auction_bidding::page_light(upper,viewer_auction_bidding::ledger_samples);
    if(light>0)return light;
    return viewer_auction_bidding::black_screen(upper)?0:-1;
}

// This frame's answer: -1 = not the lot preview (the window keeps its usual drawing), else the
// board brightness for Card::draw_preview.
inline int decide(const uint32_t* upper,const uint32_t* lower,const uint8_t* ram){
    if(!upper || !lower || !guest_preview(ram))return -1;
    return board_light(upper);
}

} // namespace viewer_auction_preview
