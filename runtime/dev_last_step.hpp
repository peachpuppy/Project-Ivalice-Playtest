#pragma once
// The last step before a picture is shown, for every page and for both windows (Windows and Linux).
//
// Each page decides for itself whether it is up, waits or gives way, and the window shows that in the same picture. One
// picture of doubt is then one wrong picture on the screen. This file looks at what is really shown, picture by picture,
// whatever page it comes from.
//
// This file only WATCHES what the pages want: it changes nothing on the screen (dev_page_guard.hpp does) and writes one
// line for each of these:
//   back     a view stood for a few pictures only, and the one before it came back
//   passing  a view stood for a few pictures only on the way from one to another
//   both     both DS screens came up although the player did not ask for them
//   still    the window repeated one picture for longer than a page needs to open
//   bare     no page was up for up to a second between two pages: to be looked at, it can be the player's own pause
//   gap      the bare scene stood between two parts of one page for longer than the game needs from one to the next
// A view that stands while the game's own screens are black or white is no fault: nothing can be seen of it.
// Pure logic, no window and no game data (tests/dev_last_step_test.cpp).
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace viewer_last_step {

enum class Kind : uint8_t {none,scene,card,both,white,system,title};
enum class Page : uint8_t {none,bazaar,dispatch,auction,fitting,jobs,abilities,equipment,clan,shop,items,unit,trials,house,roster,pub,new_item,unit_view,held,other,
                           system}; // Save, Load, Config and the other pages of dev_system_transition.hpp
constexpr int page_count = static_cast<int>(Page::system) + 1; // the last one

inline const char* name(Kind k){
    static const char* const n[]={"none","scene","card","both","white","system","title"};
    return n[static_cast<size_t>(k)];
}
inline const char* name(Page p){
    static const char* const n[]={"none","bazaar","dispatch","auction","fitting","jobs","abilities","equipment","clan","shop","items",
                                  "unit","trials","house","roster","pub","new_item","unit_view","held","other","system"};
    static_assert(sizeof(n) / sizeof(n[0]) == page_count);
    return n[static_cast<size_t>(p)];
}

struct View {
    Kind kind=Kind::none;
    Page page=Page::none; // of a card, or the page that asks for both DS screens
    bool user=false;      // the player chose it (R3 / I)
    // The game itself shows the bare scene here for a few pictures, from one part of `page` to the next. Only a page that
    // reads this from game memory may say so, never one that merely found nothing to draw: that is the fault looked for.
    bool between=false;
    bool operator==(const View& o)const{return kind==o.kind && page==o.page && user==o.user && between==o.between;}
    bool operator!=(const View& o)const{return !(*this==o);}
};

// One finished stay of a view.
struct Stay {
    View view;
    uint64_t from=0;
    int pictures=0;
    int seen=0;     // of them, those in which the DS screens were neither black nor white
};

enum class What : uint8_t {none,back,passing,both,still,gap,bare};
inline const char* name(What w){
    static const char* const n[]={"none","back","passing","both","still","gap","bare"};
    return n[static_cast<size_t>(w)];
}
struct Finding {
    What what=What::none;
    Stay stay;      // the view the line is about
    View before,after;
};

// Both DS screens in one look: black or white all over, and how many of 1000 pixels changed since the last picture.
class Screens {
public:
    void read(const uint32_t* px,size_t n){
        uint32_t any=0,all=0xffffffu;size_t other=0;
        const bool known=last_.size()==n;
        for(size_t i=0;i<n;++i){
            any|=px[i];all&=px[i];
            if(known)other+=((px[i]^last_[i])&0xffffffu)!=0;
        }
        blank=!(any&0xe0e0e0u) || (all&0xe0e0e0u)==0xe0e0e0u;
        changed=known?static_cast<int>(other*1000/(n?n:1)):0;
        last_.resize(n);
        if(n)std::memcpy(last_.data(),px,n*sizeof(uint32_t));
    }
    void forget(){last_.clear();blank=false;changed=0;}
    bool blank=false;
    int changed=0;
private:
    std::vector<uint32_t> last_;
};

class Watch {
public:
    static constexpr int few=12;         // a stay this short between two others is no page
    static constexpr int long_bare=60;   // the scene alone between two pages for up to this long is told as "bare"
    static constexpr int long_still=30;  // half a second: the longest wait any page is given today
    void reset(){now_={};before_={};still_=0;frame_=0;}

    // Once per game picture, after every page has decided. `still`: the window repeats its last picture. Returns how many
    // findings were put into `out` (at most two).
    int see(uint64_t frame,View view,bool still,bool blank,Finding (&out)[2]){
        int n=0;
        if(frame==frame_ && now_.pictures)return 0; // the same picture once more
        if(frame<frame_)reset();                    // a loaded state
        frame_=frame;
        // A repeated picture is still the view before it, whatever the page says of itself.
        if(still && now_.pictures){
            view=now_.view;
            if(!blank && ++still_==long_still+1)out[n++]={What::still,{now_.view,frame-static_cast<uint64_t>(long_still),long_still+1,long_still+1},before_.view,now_.view};
        }else still_=0;
        if(!now_.pictures || view!=now_.view){
            if(now_.pictures){
                if(const What w=judge(before_,now_,view);w!=What::none)out[n++]={w,now_,before_.view,view};
                before_=now_;
            }
            now_={view,frame,0,0};
        }
        ++now_.pictures;
        if(!blank)++now_.seen;
        if(view.between && now_.pictures==few+1 && now_.seen)out[n++]={What::gap,now_,before_.view,view};
        // Both DS screens are told at once, not when they leave: the game may be closed on them.
        if(view.kind==Kind::both && !view.user && now_.seen==1 && !blank)out[n++]={What::both,now_,before_.view,view};
        return n;
    }
    const Stay& now()const{return now_;}

    // The game's own picture between two white screens: a summon that fades to white in steps, with none of our pages in it.
    static bool is_scene_in_the_white(const Stay& before, const Stay& stay, const View& after) {
        const bool is_plain_scene = stay.view == View{Kind::scene, Page::none};
        return is_plain_scene && before.view.kind == Kind::white && after.kind == Kind::white;
    }

    static What judge(const Stay& before,const Stay& stay,const View& after){
        if(!before.pictures || !stay.seen || stay.pictures>long_bare)return What::none;
        if(stay.pictures>few)
            return stay.view.kind==Kind::scene && !stay.view.between && before.view.kind==Kind::card && after.kind==Kind::card?What::bare:What::none;
        if(stay.view.user || before.view.user || after.user)return What::none;          // the player's own switch
        if(stay.view.between)return What::none;                                         // the game's own bare pictures
        if (is_scene_in_the_white(before, stay, after)) {
            return What::none;
        }
        if(stay.view.kind==Kind::both || stay.view.kind==Kind::white)return What::none; // told already, or the game's own reset
        return before.view==after?What::back:What::passing;
    }
private:
    Stay now_,before_;
    int still_=0;
    uint64_t frame_=0;
};

inline void print(std::FILE* f,const Finding& x,uint64_t frame,int changed){
    std::fprintf(f,"DEV_LAST_STEP what=%s view=%s:%s before=%s:%s after=%s:%s from=%llu pictures=%d ds_changed=%d frame=%llu\n",name(x.what),
                 name(x.stay.view.kind),name(x.stay.view.page),name(x.before.kind),name(x.before.page),name(x.after.kind),name(x.after.page),
                 static_cast<unsigned long long>(x.stay.from),x.stay.pictures,changed,static_cast<unsigned long long>(frame));
}

// Which page a picture belongs to, from the canvas it is drawn from. Both windows name their pages alike.
template<class Window>
Page page_of(const Window& w,const std::vector<uint32_t>* canvas){
    if(!canvas)return Page::none;
    if(canvas==&w.unit_view.out)return Page::unit_view;
    if(canvas==&w.held_card)return Page::held;
    if(canvas==&w.bazaar_cards.canvas)return Page::bazaar;
    if(canvas==&w.dispatch.canvas)return Page::dispatch;
    if(canvas==&w.bidding_card.canvas || canvas==&w.bidding_fade)return Page::auction;
    if(canvas==&w.fitting_cards.canvas)return Page::fitting;
    if(canvas==&w.jobs_cards.canvas)return Page::jobs;
    if(canvas==&w.ability_cards.picture())return Page::abilities;
    if(canvas==&w.party_equipment.canvas)return Page::equipment;
    if(canvas==&w.clan_transition.canvas)return Page::clan;
    if(canvas==&w.shop_cards.canvas)return Page::shop;
    if(canvas==&w.item_cards.canvas)return Page::items;
    if(canvas==&w.selected_unit.canvas)return Page::unit;
    if(canvas==&w.trials_card.canvas)return Page::trials;
    if(canvas==&w.house_card.canvas)return Page::house;
    if(canvas==&w.plain_roster.canvas)return Page::roster;
    return Page::other;
}
} // namespace viewer_last_step
