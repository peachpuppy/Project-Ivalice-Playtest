// v0.4.3: the one presentation rule that retires the old widescreen draft panels
// (dev_window_card_owner.hpp). Pure logic: no game data, no window.
#include "dev_window_card_owner.hpp"
#include <cstdio>
#include <cstdlib>

static void check(bool value,int line){
    if(!value){std::fprintf(stderr,"card owner check failed at line %d\n",line);std::exit(1);}
}
#define CHECK(value) check((value),__LINE__)

using namespace viewer_card_owner;

static Frame widescreen(){Frame f;f.hud=true;f.merchant=true;return f;}

int main(){
    // 1. A ready card always wins, in every family; nothing is drawn under it.
    for(int fam=0;fam<3;++fam){
        Frame f=widescreen();f.card=true;f.card_family=static_cast<Family>(fam);
        f.shop_visit=true;f.fitting_room=fam==2;
        for(int h=0;h<3;++h){
            CHECK(decide(f,static_cast<Family>(h))==Show::card);
            CHECK(!shows_battle_panel(decide(f,static_cast<Family>(h))));
        }
    }

    // 2. Shop visit: the card drops out (fade, page change, the unit tracker taking over) for any
    //    number of frames. Its last picture stays while guest memory says the visit is open.
    {
        Family held=Family::none;
        Frame f=widescreen();f.shop_visit=true;f.card=true;f.card_family=Family::shop;
        held=next_held(f,held);CHECK(held==Family::shop);
        f.card=false;f.card_family=Family::none;
        for(int frame=0;frame<10000;++frame){
            CHECK(decide(f,held)==Show::held);
            held=next_held(f,held);
        }
        // The game closes the visit: the hold ends at once (no stale card over the next screen).
        f.shop_visit=false;f.merchant=false;
        held=next_held(f,held);CHECK(held==Family::none);
        CHECK(decide(f,held)==Show::normal);
    }

    // 3. Shop visit before its first card picture (no card yet, e.g. fonts still loading):
    //    the game's own screen, never the old detail panel.
    {
        Frame f=widescreen();f.shop_visit=true;
        CHECK(decide(f,Family::none)==Show::native);
        CHECK(!shows_battle_panel(decide(f,Family::none)));
    }

    // 4. Fitting Room: held while its guest owner flag stays set, native without a picture,
    //    never the brown fitting panel even though the unit tracker is active.
    {
        Frame f=widescreen();f.fitting_room=true;
        CHECK(decide(f,Family::none)==Show::native);
        f.card=true;f.card_family=Family::fitting;
        Family held=next_held(f,Family::none);CHECK(held==Family::fitting);
        f.card=false;f.card_family=Family::none;
        CHECK(decide(f,held)==Show::held);
        // A Fitting Room hold does not outlive the Fitting Room into the shop's Buy visit.
        f.fitting_room=false;f.shop_visit=true;
        held=next_held(f,held);CHECK(held==Family::none);
        CHECK(decide(f,held)==Show::native);
        // The fitting card's opening frames ask to keep their parent: inside the shop that parent
        // is the game's own screen, not the drawn Unit Info page.
        f.fitting_room=true;
        CHECK(decide(f,Family::none)==Show::native);
    }

    // 5. Item List (item tracker outside a visit) without its card: native, never the old panel.
    {
        Frame f=widescreen();
        CHECK(decide(f,Family::none)==Show::native);
        // The Item List card is never held (its own bridge covers its gaps; its end is the roster).
        f.card=true;f.card_family=Family::none;
        CHECK(next_held(f,Family::none)==Family::none);
    }

    // 6. Party Unit Info (roster, Unit Menu, Equipment, Jobs, Set Abilities): cards own these pages; a frame without
    //    a card shows the game's own 16:9 screen, never the old drawn Unit Info page (owner, Dec 12).
    {
        Frame f=widescreen();
        CHECK(decide(f,Family::none)==Show::native && !shows_battle_panel(Show::native));
        // Change Jobs: its card is not held, so the class-change animation shows the game's own screen.
        f.card=true;f.card_family=Family::none;
        CHECK(next_held(f,Family::none)==Family::none);
        f.card=false;
        CHECK(decide(f,Family::none)==Show::native);
    }

    // 7. Battle Unit Info is unchanged.
    {
        Frame f=widescreen();f.battle=true;
        CHECK(decide(f,Family::none)==Show::battle);
        f.card=true;f.card_family=Family::shop;
        CHECK(next_held(f,Family::none)==Family::none);
    }

    // 8. R3 / I classic view: only the two DS screens, whatever is open, and no hold survives it.
    {
        Frame f=widescreen();f.classic=true;f.shop_visit=true;f.card=true;f.card_family=Family::shop;
        CHECK(decide(f,Family::shop)==Show::classic);
        CHECK(next_held(f,Family::shop)==Family::none);
        f.card=false;
        CHECK(decide(f,Family::shop)==Show::classic);
    }

    // 9. Exhaustive: a held picture only appears while its own family is open; the drawn-page
    //    geometry only for battle Unit Info.
    for(unsigned bits=0;bits<(1u<<7);++bits){
        for (int pair = 0; pair < 9; ++pair) {
            Frame f;
            f.hud = bits & 64;
            f.classic=bits&1;f.card=bits&2;f.merchant=bits&4;f.battle=bits&8;
            f.shop_visit=bits&16;f.fitting_room=bits&32;
            f.card_family = static_cast<Family>(pair / 3);
            const Family held = static_cast<Family>(pair % 3);
            const Show s=decide(f,held);
            if (f.classic) CHECK(s == Show::classic);
            if (!f.classic && f.card) CHECK(s == Show::card);
            if(s==Show::held)CHECK(owned(f,held) && !f.card && !f.classic);
            if(shows_battle_panel(s))CHECK(s==Show::battle);
            const Family next=next_held(f,held);
            if (!f.hud || f.classic || f.battle) CHECK(next == Family::none);
            if(next!=Family::none)CHECK(!f.classic && !f.battle && (f.card || owned(f,next)));
        }
    }

    // 10. The standard (stacked) window has no HUD: the usual drawing, nothing held.
    {
        Frame f;f.merchant=true;f.shop_visit=true;f.card_family=Family::shop;
        CHECK(decide(f,Family::none)==Show::normal);
        CHECK(next_held(f,Family::shop)==Family::none);
    }

    // 11. QA drop ranges (IVALICE_DEV_CARD_DROP): strict parsing, inclusive ranges.
    {
        const Drops d=parse_drops("3545-3565,3895-3918");
        CHECK(d.count==2 && d.has(3545) && d.has(3565) && d.has(3900) && !d.has(3544) && !d.has(3566) && !d.has(3919));
        CHECK(parse_drops("7-7").count==1 && parse_drops("7-7").has(7));
        CHECK(parse_drops("1-2,3-4,5-6,7-8").count==4);
        const char* bad[]={nullptr,"","5","5-","-5","9-3","1-2,","1-2;3-4","a-b","1-2,3-4,5-6,7-8,9-10"," 1-2","1-2 ","99999999999-99999999999"};
        for(const char* text:bad)CHECK(parse_drops(text).count==0);
    }

    std::printf("dev_window_card_owner: PASS\n");
    return 0;
}
