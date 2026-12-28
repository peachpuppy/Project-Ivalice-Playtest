#pragma once
// Shop and Fitting Room keep their last card while the same visit is open.
// Other menus handle their own transitions before this choice. Classic view always wins.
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
    battle,     // battle Unit Info (unchanged)
};

struct Frame {
    bool hud=false;            // the single-screen (widescreen) HUD layout
    bool classic=false;        // R3 / I classic view
    bool card=false;           // a card picture is ready this frame (menu cards, Auction, Clan)
    Family card_family=Family::none; // which family that card belongs to (none: no hold)
    bool merchant=false;       // merchant_layout: shop panel tracker or unit tracker active
    bool battle=false;         // inside a battle (battle Unit Info layout)
    bool shop_visit=false;     // guest memory: a merchant Buy/Sell visit is open
    bool fitting_room=false;   // guest memory: the shop's Fitting Room owns the menu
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
    if(f.battle)return Show::battle;
    if(held!=Family::none && owned(f,held))return Show::held;
    return Show::native;
}

// Once per game frame, after the cards have updated: which card picture to keep.
inline Family next_held(const Frame& f,Family held){
    if(!f.hud || f.classic || f.battle)return Family::none;
    if(f.card)return f.card_family;
    if(held!=Family::none && !owned(f,held))return Family::none;
    return held;
}

// The panel over the battlefield (battle Unit Info) is up.
inline bool shows_battle_panel(Show s){return s==Show::battle;}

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
        case Show::battle:return "battle";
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
