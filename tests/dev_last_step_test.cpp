// The last step before a picture is shown (dev_last_step.hpp), step 1: it watches. Authored views only, no game data.
#include "dev_last_step.hpp"
#include <cstdio>
#include <cstdlib>
#include <vector>

static void check(bool value,int line){
    if(!value){std::fprintf(stderr,"last step check failed at line %d\n",line);std::exit(1);}
}
#define CHECK(value) check((value),__LINE__)

using namespace viewer_last_step;

static const View room{Kind::scene,Page::none,false},pub{Kind::card,Page::dispatch,false},shop{Kind::card,Page::shop,false},
                  both{Kind::both,Page::dispatch,false},chosen{Kind::both,Page::none,true},reset_white{Kind::white,Page::none,false};

struct Run {
    Watch watch;uint64_t frame=100;std::vector<Finding> all;
    void show(View v,int pictures,bool blank=false,bool still=false){
        for(int i=0;i<pictures;++i){
            Finding f[2];const int n=watch.see(++frame,v,still,blank,f);
            CHECK(n>=0 && n<=2);
            for(int k=0;k<n;++k)all.push_back(f[k]);
        }
    }
};

int main(){
    {   // A page that opens, stands and closes is no finding, however often.
        Run r;for(int i=0;i<4;++i){r.show(room,70);r.show(pub,60);}
        CHECK(r.all.empty());
    }
    {   // One wrong picture in between: the view before it comes back.
        Run r;r.show(pub,50);r.show(room,1);r.show(pub,50);
        CHECK(r.all.size()==1 && r.all[0].what==What::back);
        CHECK(r.all[0].stay.view==room && r.all[0].stay.pictures==1 && r.all[0].stay.from==151);
        CHECK(r.all[0].before==pub && r.all[0].after==pub);
    }
    {   // A short stop on the way from one page to another; one picture more than "a few" is a page of its own.
        Run r;r.show(pub,50);r.show(room,Watch::few);r.show(shop,50);
        CHECK(r.all.size()==1 && r.all[0].what==What::passing && r.all[0].stay.pictures==Watch::few && r.all[0].after==shop);
        Run s;s.show(pub,50);s.show(shop,Watch::few+1);s.show(pub,50);
        CHECK(s.all.empty());
    }
    {   // No page at all between two pages is told for up to a second (30 pictures of the raw roster behind the Item List).
        Run r;r.show(pub,50);r.show(room,Watch::few+1);r.show(shop,50);r.show(room,Watch::long_bare);r.show(shop,50);
        CHECK(r.all.size()==2 && r.all[0].what==What::bare && r.all[1].what==What::bare && r.all[1].stay.pictures==Watch::long_bare);
        r.show(room,Watch::long_bare+1);r.show(shop,50);CHECK(r.all.size()==2);
    }
    {   // Both DS screens are told in their first picture, once, and not again when they leave.
        Run r;r.show(pub,50);r.show(both,1);
        CHECK(r.all.size()==1 && r.all[0].what==What::both && r.all[0].before==pub);
        r.show(both,4);r.show(pub,50);
        CHECK(r.all.size()==1);
        // Over a black screen they cannot be seen; they are told when the light comes back.
        Run s;s.show(pub,50);s.show(both,5,true);CHECK(s.all.empty());
        s.show(both,1);CHECK(s.all.size()==1 && s.all[0].what==What::both);
        s.show(both,20);CHECK(s.all.size()==1);
    }
    {   // The player's own switch to the two screens is no finding, on the way in or out, even when it is short.
        Run r;r.show(pub,50);r.show(chosen,3);r.show(pub,50);r.show(chosen,90);r.show(room,3);r.show(chosen,3);r.show(room,40);
        CHECK(r.all.empty());
    }
    {   // Nothing is seen of a view that only stands while the DS is black or white; one seen picture is enough to tell it.
        Run r;r.show(pub,50);r.show(room,6,true);r.show(shop,50);CHECK(r.all.empty());
        Run s;s.show(pub,50);s.show(room,5,true);s.show(room,1);s.show(shop,50);
        CHECK(s.all.size()==1 && s.all[0].what==What::passing && s.all[0].stay.seen==1);
        Run t;t.show(room,50);t.show(reset_white,4);t.show(room,50);CHECK(t.all.empty()); // a soft reset
        // Final Eclipse, 38294 to 38301: the game's picture shows once more between two white ones.
        Run summon;
        summon.show(room, 50);
        summon.show(reset_white, 4);
        summon.show(room, 8);
        summon.show(reset_white, 20);
        CHECK(summon.all.empty());
        // One of our pages there, or the scene between a page and the white, is told as before.
        Run page;
        page.show(reset_white, 4);
        page.show(shop, 2);
        page.show(reset_white, 20);
        CHECK(page.all.size() == 1 && page.all[0].what == What::back);
        Run left_page;
        left_page.show(pub, 50);
        left_page.show(room, 2);
        left_page.show(reset_white, 20);
        CHECK(left_page.all.size() == 1 && left_page.all[0].what == What::passing);
    }
    {   // A repeated picture belongs to the view before it, whatever the page says; a long wait is told once.
        Run r;r.show(pub,50);r.show(room,8,false,true);r.show(pub,50);CHECK(r.all.empty());
        Run s;s.show(pub,50);s.show(shop,Watch::long_still,false,true);CHECK(s.all.empty());
        s.show(shop,1,false,true);CHECK(s.all.size()==1 && s.all[0].what==What::still && s.all[0].stay.view==pub && s.all[0].stay.from==151);
        s.show(shop,40,false,true);CHECK(s.all.size()==1);
        s.show(shop,40);CHECK(s.all.size()==1);
        Run t;t.show(pub,50);t.show(shop,60,true,true);CHECK(t.all.empty()); // over black
        Run u;u.show(room,1,false,true);u.show(room,40);CHECK(u.all.empty()); // nothing was shown before
    }
    {   // A loaded state moves the picture number back: nothing is carried over.
        Run r;r.show(pub,50);r.show(room,2);r.frame=20;r.show(pub,50);
        CHECK(r.all.empty() && r.watch.now().pictures==50);
    }
    {   // The game's own bare pictures between two parts of a page are none; the same length without that word is one, and
        // a page that stays bare for longer than the game does is told, once.
        const View gap{Kind::scene,Page::pub,false,true},list{Kind::card,Page::pub,false};
        Run r;r.show(list,50);r.show(gap,3);r.show(list,50);r.show(gap,Watch::few);r.show(list,50);CHECK(r.all.empty());
        r.show(room,3);r.show(list,50);CHECK(r.all.size()==1 && r.all[0].what==What::back);
        Run s;s.show(list,50);s.show(gap,Watch::few+1);
        CHECK(s.all.size()==1 && s.all[0].what==What::gap && s.all[0].stay.from==151 && s.all[0].before==list);
        s.show(gap,40);s.show(list,50);CHECK(s.all.size()==1);
        // A gap that turns into the plain scene: that scene is judged by itself.
        Run t;t.show(list,50);t.show(gap,3);t.show(room,2);t.show(list,50);
        CHECK(t.all.size()==1 && t.all[0].what==What::passing && t.all[0].stay.view==room);
    }
    {   // The same picture handed over twice counts once.
        Run r;r.show(pub,50);Finding f[2];CHECK(r.watch.see(r.frame,room,false,false,f)==0 && r.watch.now().pictures==50 && r.watch.now().view==pub);
    }
    {   // The two DS screens: black, white, neither; the changed part in thousandths; the unused top byte does not count.
        Screens s;std::vector<uint32_t> px(1000,0x101010u);
        s.read(px.data(),px.size());CHECK(s.blank && s.changed==0);
        for(auto& v:px)v=0xffefefefu;
        s.read(px.data(),px.size());CHECK(s.blank && s.changed==1000);
        px[7]=0x808080u;s.read(px.data(),px.size());CHECK(!s.blank && s.changed==1);
        for(auto& v:px)v^=0xff000000u;
        s.read(px.data(),px.size());CHECK(s.changed==0);
        s.forget();px[7]=0;s.read(px.data(),px.size());CHECK(s.changed==0 && !s.blank);
    }
    {   // Which page a canvas belongs to: the names both windows use.
        struct Card{std::vector<uint32_t> canvas;};
        struct Abilities{std::vector<uint32_t> shown;const std::vector<uint32_t>& picture()const{return shown;}};
        struct Unit{std::vector<uint32_t> out;};
        struct Window{Unit unit_view;std::vector<uint32_t> held_card,bidding_fade;Card bazaar_cards,dispatch,bidding_card,fitting_cards,jobs_cards;
            Abilities ability_cards;Card party_equipment,clan_transition,shop_cards,item_cards,selected_unit,trials_card,house_card,plain_roster;};
        static const Window w{};std::vector<uint32_t> foreign;
        CHECK(page_of(w,nullptr)==Page::none && page_of(w,&foreign)==Page::other);
        CHECK(page_of(w,&w.unit_view.out)==Page::unit_view && page_of(w,&w.held_card)==Page::held);
        CHECK(page_of(w,&w.bidding_fade)==Page::auction && page_of(w,&w.bidding_card.canvas)==Page::auction);
        CHECK(page_of(w,&w.ability_cards.shown)==Page::abilities && page_of(w,&w.plain_roster.canvas)==Page::roster);
        CHECK(page_of(w,&w.shop_cards.canvas)==Page::shop && page_of(w,&w.trials_card.canvas)==Page::trials);
    }
    std::puts("dev_last_step: watching PASS");
}
