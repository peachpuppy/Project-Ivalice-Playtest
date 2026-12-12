#pragma once
// v0.4.3 (owner, Dec 6): retire the old widescreen draft panels.
//
// Before: under every merchant card (Shop Buy/Sell/Item Info, Item List, Fitting Room) the
// window still drew the older widescreen draft (the game's list moved left and a drawn detail
// panel at the right: viewer_shop::render, the brown viewer_fitting_room::render). Whenever a
// card was not ready for a frame, that draft showed through; a bounded 6-frame hold of the last
// card picture only hid short gaps.
//
// Now one rule, decided once per frame from game state (no pixel matching, no frame counts):
//  - a card that is ready is drawn (Show::card);
//  - once a Shop or Fitting Room card has been shown, its last picture stays up while the game
//    says that visit is still open (merchant visit / Fitting Room owner in guest memory); it never
//    times out into an old draft (Show::held);
//  - a merchant visit, Fitting Room or Item List without a card picture shows the game's own
//    screen in the normal 16:9 place (Show::native), never the old draft panel;
//  - only the party Unit Info pages (roster, Unit Menu, Change Equipment, and the moments the
//    Jobs / Set Abilities cards hand back to it) keep the drawn Unit Info page: it is that
//    menu's current widescreen design and no card replaces it yet (Show::unit_page);
//  - battles keep the battle Unit Info panel exactly as before (Show::battle);
//  - the R3 / I classic view shows the two DS screens only (Show::classic);
//  - the non-widescreen single-screen layout (opt-in, not shipped) keeps its own panels
//    (Show::old_panel). In widescreen no path returns old_panel.
// Pure logic (no Win32), so tests/dev_window_card_owner_test.cpp checks every case.
#include <cstdint>

namespace viewer_card_owner {

// The card families whose open/closed state is read from guest memory.
enum class Family : uint8_t { none, shop, fitting };

enum class Show : uint8_t {
    normal,     // no merchant / unit tracker: the usual drawing
    classic,    // R3 / I: the two original screens side by side
    card,       // a redesigned card is ready and drawn
    held,       // the last card picture of a still-open Shop / Fitting Room visit
    native,     // the game's own screen in the normal 16:9 place (no old panel)
    unit_page,  // party Unit Info: the drawn Unit Info page beside the game's list (current design)
    battle,     // battle Unit Info (unchanged)
    old_panel,  // non-widescreen single-screen layout only
};

struct Frame {
    bool hud=false;            // single-screen HUD layout
    bool wide=false;           // widescreen (IVALICE_DEV_WIDE) on top of the HUD layout
    bool classic=false;        // R3 / I classic view
    bool card=false;           // a card picture is ready this frame (menu cards, Auction, Clan)
    Family card_family=Family::none; // which family that card belongs to (none: no hold)
    bool merchant=false;       // merchant_layout: shop panel tracker or unit tracker active
    bool battle=false;         // inside a battle (battle Unit Info layout)
    bool holding_parent=false; // a card asked to keep its parent page while it gets ready
    bool shop_visit=false;     // guest memory: a merchant Buy/Sell visit is open
    bool fitting_room=false;   // guest memory: the shop's Fitting Room owns the menu
    bool shop_list=false;      // the item tracker outside a visit: the Item List (or its pixel fallback)
    bool unit_page=false;      // the unit tracker (Unit Info family) is showing a unit
};

inline bool owned(const Frame& f,Family family){
    switch(family){
        case Family::shop:return f.shop_visit;
        case Family::fitting:return f.fitting_room;
        case Family::none:break;
    }
    return false;
}

inline Show decide(const Frame& f,Family held){
    if(f.classic)return Show::classic;
    if(f.card)return Show::card;
    if(!f.hud || !f.merchant)return Show::normal;
    if(!f.wide)return Show::old_panel;
    if(f.battle)return Show::battle;
    if(held!=Family::none && owned(f,held))return Show::held;
    // Item List entering from the roster: the roster (Unit Info page) stays until the card is ready.
    if(f.holding_parent && f.unit_page && !f.shop_visit && !f.fitting_room)return Show::unit_page;
    if(f.shop_visit || f.fitting_room || f.shop_list)return Show::native;
    if(f.unit_page)return Show::unit_page;
    return Show::native;
}

// Once per game frame, after the cards have updated: which card picture to keep.
inline Family next_held(const Frame& f,Family held){
    if(!f.hud || !f.wide || f.classic || f.battle)return Family::none;
    if(f.card)return f.card_family;
    if(held!=Family::none && !owned(f,held))return Family::none;
    return held;
}

// The game's list moved left with a drawn panel beside it (and the Unit Info A tab).
inline bool legacy_geometry(Show s){return s==Show::unit_page || s==Show::battle || s==Show::old_panel;}
// The older Shop / Item List detail panel (viewer_shop::render) may be drawn.
inline bool shop_panel_allowed(Show s){return s==Show::old_panel;}

// QA only (IVALICE_DEV_CARD_DROP, off unless set): up to four game-frame ranges "from-to,from-to"
// in which a ready Shop / Fitting Room card is treated as not ready, so a spare-laptop run can
// show the held picture (and the end of a visit) on purpose. Nothing else changes.
struct Drops{
    uint64_t from[4]{},to[4]{};int count=0;
    bool has(uint64_t frame)const{
        for(int i=0;i<count;++i)if(frame>=from[i] && frame<=to[i])return true;
        return false;
    }
};
// Malformed text (empty range, from > to, more than four ranges, other characters) disables it.
inline Drops parse_drops(const char* text){
    Drops d;
    if(!text)return d;
    const char* s=text;
    while(*s){
        if(d.count==4)return {};
        uint64_t v[2]{};
        for(int part=0;part<2;++part){
            if(*s<'0' || *s>'9')return {};
            while(*s>='0' && *s<='9'){
                if(v[part]>100000000ull)return {};
                v[part]=v[part]*10+static_cast<uint64_t>(*s-'0');++s;
            }
            if(part==0){if(*s!='-')return {};++s;}
        }
        if(v[0]>v[1])return {};
        d.from[d.count]=v[0];d.to[d.count]=v[1];++d.count;
        if(*s==','){++s;if(!*s)return {};}
        else if(*s)return {};
    }
    return d;
}
inline const char* name(Show s){
    switch(s){
        case Show::normal:return "normal";
        case Show::classic:return "classic";
        case Show::card:return "card";
        case Show::held:return "held";
        case Show::native:return "native";
        case Show::unit_page:return "unit_page";
        case Show::battle:return "battle";
        case Show::old_panel:return "old_panel";
    }
    return "?";
}
inline const char* name(Family f){
    switch(f){
        case Family::none:return "none";
        case Family::shop:return "shop";
        case Family::fitting:return "fitting";
    }
    return "?";
}

} // namespace viewer_card_owner
