// Authored pixels and geometry only; no captures, devices or game data.
#include "dev_window_hud.hpp"
#include "dev_card_hint.hpp"
#include <algorithm>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"hud check failed at %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace viewer_hud;

static std::vector<uint32_t> blank(uint32_t colour=0){return std::vector<uint32_t>(256*192,colour);}
static void put(std::vector<uint32_t>& s,int x,int y,uint32_t c){s[static_cast<size_t>(y)*256+x]=c;}
static void block(std::vector<uint32_t>& s,int x0,int y0,int w,int h,uint32_t c){
    for(int y=y0;y<y0+h;++y)for(int x=x0;x<x0+w;++x)put(s,x,y,c);
}
// Battle page with an authored turn strip: cream + orange ring background,
// an "actor" block in the ring and three "minis" in the slots.
static std::vector<uint32_t> battle_page(uint32_t actor=0x00c040e0,bool inspect=false){
    auto s=blank(0xebd38a);
    put(s,60,4,0xb23028);put(s,200,4,0xb23028);put(s,20,40,0x928241);
    for(int y=92;y<192;++y)for(int x=0;x<256;++x)put(s,x,y,viewer_strip::ground(x,y).rgb); // the ring
    block(s,112,130,20,36,actor);          // actor sprite
    block(s,114,166,16,4,0x101008);        // its ground shadow
    block(s,144,169,16,12,0x101008);block(s,145,170,13,8,0xfbfbeb); // R badge
    block(s,124,184,8,8,0x10baf3);         // the lit mark: nothing before it, the acting unit
    block(s,170,156,18,20,0x00d04848);     // mini 1
    block(s,202,152,12,24,0x0040a040);     // mini 2
    block(s,230,156,18,20,0x00d04848);     // mini 3
    if(inspect){
        block(s,96,169,16,12,0x101008);block(s,97,170,13,8,0xfbfbeb); // L badge
        block(s,116,189,8,3,0x2059c3);     // one mark before the lit one
    }
    return s;
}
static std::vector<uint32_t> info_page(){
    auto s=blank(0x002830);
    put(s,4,4,0x00a2aa);put(s,60,0,0x0082a2);put(s,60,4,0xcfe7df);put(s,200,4,0x00598a);
    return s;
}

// The page always comes from game memory.
static std::unique_ptr<Tracker> tracker_on(Page page){
    auto t=std::make_unique<Tracker>();t->memory={true,page};return t;
}
constexpr uint32_t commence_word=0x01080000u,turns_word=0x01000002u; // battle_phase()

static void check_badges(){
    CHECK(!inspecting(battle_page().data()) && inspecting(battle_page(0x00c040e0,true).data()));
    auto lower=blank(0x203040);
    CHECK(!deploying(lower.data()));
    for(auto xy:{std::pair{20,6},std::pair{40,10},std::pair{60,8}})put(lower,xy.first,xy.second,0x142c34);
    CHECK(deploying(lower.data()));
}

static void check_snapshot(){
    auto t=tracker_on(Page::battle);
    const auto page=battle_page();
    t->update(page.data());
    CHECK(t->queue.count==0);                     // not settled yet (1 frame)
    t->update(page.data());
    CHECK(t->page==Page::battle && !t->inspect && t->queue.count==4);
    const Sprite& actor=t->queue.slot[0];
    // Fixed windows (not trimmed): the unit keeps its place inside the window.
    // `left`: the columns a window reaches out beyond its place (62 and 32 columns) for a wide monster's own pixels.
    constexpr int A=reach_actor,S=reach_out;
    CHECK(actor.w==62+2*A && actor.left==A && actor.h==86 && actor.ground==72);
    CHECK(actor.ox0==A+14 && actor.ox1==A+33 && actor.oy0==32);     // ring, shadow, R badge keyed out
    CHECK(actor.get(A+14,32)==(0xff000000u|0x00c040e0) && actor.get(0,0)==0 && actor.whole);
    CHECK(t->queue.slot[1].w==32+2*S && t->queue.slot[1].left==S && t->queue.slot[1].ox0==S+6 && t->queue.slot[1].ox1==S+23);
    CHECK(t->queue.slot[2].ox0==S+8 && t->queue.slot[2].ox1==S+19 && t->queue.slot[3].w==32+2*S);
    // Motion inside a window is kept: a unit one row higher stays one row higher.
    {
        auto up=battle_page();
        for(int y=156;y<176;++y)for(int x=170;x<188;++x)put(up,x,y,0xebd38a);
        for(int y=155;y<175;++y)for(int x=170;x<188;++x)put(up,x,y,0x00d04848);
        auto u=tracker_on(Page::battle);for(int i=0;i<3;++i)u->update(up.data());
        CHECK(u->queue.slot[1].oy0==t->queue.slot[1].oy0-1);
    }
    // Short queues: the acting unit with two, one and no units after it, and a very small figure.
    for(int left=2;left>=0;--left){
        auto few=battle_page();
        for(int y=122;y<184;++y)for(int x=164+30*left;x<256;++x)put(few,x,y,viewer_strip::ground(x,y).rgb);
        if(left==1){for(int y=122;y<184;++y)for(int x=164;x<194;++x)put(few,x,y,viewer_strip::ground(x,y).rgb);block(few,175,166,8,11,0x00d04848);}
        auto u=tracker_on(Page::battle);for(int i=0;i<3;++i)u->update(few.data());
        CHECK(u->queue.count==1+left);
    }
    // The widest figure (62 columns in the ring) is whole, and a neighbour's edge stays out of a slot.
    {
        auto wide=battle_page();
        block(wide,98,130,62,54,0x00c040e0);
        block(wide,226,156,3,8,0x00d04848);block(wide,252,156,4,20,0x0040a040); // loose edges of the units beyond
        auto u=tracker_on(Page::battle);for(int i=0;i<3;++i)u->update(wide.data());
        CHECK(u->queue.slot[0].ox0==A && u->queue.slot[0].ox1==A+61 && u->queue.slot[0].get(A+20,85)!=0);
        CHECK(u->queue.slot[3].ox1==S+23 && u->queue.count==4);
    }
    // A small figure wider than its place (recorded: 33 and more columns) keeps both sides.
    {
        auto broad=battle_page();
        for(int y=122;y<184;++y)for(int x=164;x<256;++x)put(broad,x,y,viewer_strip::ground(x,y).rgb);
        block(broad,162,150,35,26,0x00d04848);
        auto u=tracker_on(Page::battle);for(int i=0;i<3;++i)u->update(broad.data());
        const Sprite& s=u->queue.slot[1];
        CHECK(u->queue.count==2 && s.ox0==S-2 && s.ox1==S+32 && s.whole);
        const Plan p=plan(1920,1080,*u,false,false);
        CHECK(p.place[1].x+(s.ox1+1)*p.mini<=p.lip.x+p.lip.w && p.place[1].x+(s.ox1+1)*p.mini<=p.queue_area.x+p.queue_area.w);
    }
    const uint64_t v=t->version;
    t->update(page.data());CHECK(t->version==v);  // unchanged strip: no new snapshot
    // Inspecting another unit: the strip changes, the queue keeps the actor.
    const auto inspected=battle_page(0x0080ff80,true);
    t->update(inspected.data());
    CHECK(t->inspect && t->queue.slot[0].get(A+14,32)==(0xff000000u|0x00c040e0) && t->version==v);
    // Back on the actor (no L badge) with a new acting unit: new snapshot.
    const auto next=battle_page(0x0080ff80,false);
    t->update(next.data());t->update(next.data());t->update(next.data());
    CHECK(!t->inspect && t->queue.slot[0].get(A+14,32)==(0xff000000u|0x0080ff80) && t->version==v+1);
    // Mid-scroll: a strip that changes every frame never gives a snapshot.
    auto m=tracker_on(Page::battle);
    for(int i=0;i<20;++i){auto f=battle_page(0x00c040e0+static_cast<uint32_t>(i)*0x010000);m->update(f.data());}
    CHECK(m->queue.count==0 && m->version==0);
    // Formation: no queue snapshot taken.
    auto f=tracker_on(Page::battle);auto lower=blank(0x203040);
    for(auto xy:{std::pair{20,6},std::pair{40,10},std::pair{60,8}})put(lower,xy.first,xy.second,0x142c34);
    for(int i=0;i<3;++i)f->update(page.data(),lower.data());CHECK(f->deploy && f->queue.count==0);
    // The same colours there during a turn (the height readout passing by) are not the badge: the queue stays.
    f->phase=battle_phase(turns_word);
    for(int i=0;i<3;++i)f->update(page.data(),lower.data());CHECK(!f->deploy && f->queue.count==4);
    // Leaving battle drops the queue after the hold.
    const auto other=blank();t->memory.page=Page::other;
    for(unsigned i=0;i<=Tracker::hold_frames;++i)t->update(other.data());
    CHECK(t->page==Page::other && t->queue.count==0);
}

static bool inside(const Rect& r,int w,int h){return r.x>=0 && r.y>=0 && r.x+r.w<=w && r.y+r.h<=h;}
static void check_plan(){
    auto t=tracker_on(Page::battle);const auto page=battle_page();
    t->phase=battle_phase(commence_word);
    for(int i=0;i<3;++i)t->update(page.data());
    for(const auto& s:{std::pair{1280,800},std::pair{1920,1200},std::pair{1920,1080},std::pair{800,600}}){
        const int w=s.first,h=s.second;
        const Plan p=plan(w,h,*t,false,false);
        CHECK(p.base.main==viewer_layout::fit(0,0,w,h));        // no band: battlefield fills the height
        CHECK(p.queue && inside(p.queue_area,w,h) && inside(p.helm,w,h));
        const Rect& m=p.base.main;
        const int lip_top=m.y+ds_to_px(p,lip_row);
        CHECK(p.lip.y==lip_top);
        for(int i=0;i<4;++i)CHECK(p.place[static_cast<size_t>(i)].y+t->queue.slot[static_cast<size_t>(i)].ground*p.mini==lip_top); // ground row on the lip
        const Sprite& last=t->queue.slot[3];
        const int right=p.place[3].x+(last.ox1+1)*p.mini;
        CHECK(p.lip.x+p.lip.w>=right && p.lip.x+p.lip.w<=right+ds_to_px(p,6));                  // lip ends after the last sprite
        CHECK(p.place[0].x<p.marker_cx && p.marker_cx<p.place[0].x+t->queue.slot[0].w*p.mini);       // marker under the actor
        CHECK(p.queue_area.x==m.x && p.queue_area.x+p.queue_area.w<=m.x+ds_to_px(p,80));          // short: top-left corner only
        CHECK(p.queue_area.y>=m.y+ds_to_px(p,8));                                                  // below the height readout
        CHECK(p.helm.x>m.x+m.w/2 && p.helm.y==m.y);                                                // upper right
    }
    {   // A turn ends and a wider (narrower) last figure fades in: the rail goes over to its new length evenly, by
        // window pixels and not a DS pixel (5 or 6 here) at a time, and the pieces of its end stay together.
        for(const int wider:{5,-5}){
            Tracker g=*t;g.queue.count=static_cast<int>(queue_slots);g.queue.shift=mini_step;g.queue.slot[4]=g.queue.slot[3];g.queue.slot[4].ox1+=wider;g.queue.slot[5]=Sprite{};
            std::vector<int> end;
            for(int k=0;k<=6;++k){
                g.queue.slot[4].alpha=255*k/6;const Plan at=plan(1920,1080,g,false,false);int x=0,cap=0;
                each_fill(at,[&](const Rect& r,uint32_t c){if(r.y<at.lip.y || r.y>=at.lip.y+at.lip.h)return;
                    if(c==c_outline)x=std::max(x,r.x+r.w);
                    if(c==c_edge)cap=std::max(cap,r.x+r.w);});
                CHECK(x==at.lip.x+at.lip.w && x-cap==ds_to_px(at,at.lip_w+2)-ds_to_px(at,at.lip_w+1));end.push_back(x);
            }
            const int all=end[6]-end[0];CHECK(wider>0?all>0:all<0);
            for(size_t k=1;k<end.size();++k)CHECK((end[k]-end[k-1])*all>=0 && std::abs(end[k]-end[k-1])<=std::abs(all)/6+1);
        }
    }
    Plan p=plan(1280,800,*t,false,false);
    CHECK(p.mini==1 && p.law.w>0);                     // law panel shows briefly at battle start
    t->phase=battle_phase(turns_word);t->update(page.data());
    p=plan(1280,800,*t,false,false);CHECK(p.law.w==0); // then closes
    p=plan(1280,800,*t,false,true);CHECK(p.law.w>0 && inside(p.law,1280,800) && p.law.y>p.helm.y+p.helm.h-1);
    p=plan(1280,800,*t,true,true);CHECK(p.law.w==0);  // both DS screens are shown: no law card over them
    {   // v0.4 Judge card (owner option 2): at the battlefield's scale, right-aligned under the 19-px Judge
        // button, below the height readout's rows, never over the turn queue; its home is known while
        // closed (the window slides it away from there).
        Plan c=plan(1280,800,*t,false,true);
        CHECK(c.helm.w==ds_to_px(c,19) && std::abs(c.helm.x+c.helm.w-(c.anchor.x+c.anchor.w-ds_to_px(c,screen_w-helm_x-helm_size)))<=1);
        CHECK(c.law.w==ds_to_px(c,law_card_w) && c.law.x>=c.anchor.x && c.law.x+c.law.w<=c.anchor.x+c.anchor.w && c.law.y>=c.helm.y+c.helm.h); // 4:3: wider than the room left of the button
        const Plan cw=plan(1280,720,*t,false,true,342);                                        // 16:9: right-aligned under the button
        CHECK(cw.wide.w>0 && cw.law.w==ds_to_px(cw,law_card_w) && cw.law.x+cw.law.w==cw.helm.x+cw.helm.w && cw.law.x>cw.anchor.x);
        {   // A long law's card is wider at the same height: it grows to the left and stays in the picture.
            Tracker l=*t;l.law_w=law_card_w+22;
            for(auto wh:{std::pair<int,int>{1280,720},{1920,1080},{2560,1440}}){
                const Plan base=plan(wh.first,wh.second,*t,false,true,342),lp=plan(wh.first,wh.second,l,false,true,342);
                CHECK(lp.law_w==244 && lp.law.w==ds_to_px(lp,244) && std::abs(lp.law.h-base.law.h)<=1);
                CHECK(lp.law.x+lp.law.w==base.law.x+base.law.w && lp.law.x>lp.anchor.x+ds_to_px(lp,40));
                CHECK(!(lp.queue_area.x<lp.law.x+lp.law.w && lp.law.x<lp.queue_area.x+lp.queue_area.w &&
                        lp.queue_area.y<lp.law.y+lp.law.h && lp.law.y<lp.queue_area.y+lp.queue_area.h));
            }
            const Plan lp=plan(1280,800,l,false,true);CHECK(lp.law.x>=lp.anchor.x && lp.law.x+lp.law.w<=lp.anchor.x+lp.anchor.w); // 4:3
        }
        CHECK(c.law.y>=c.anchor.y+ds_to_px(c,13));                                            // the readout's rows stay clear
        CHECK(!(c.queue_area.x<c.law.x+c.law.w && c.law.x<c.queue_area.x+c.queue_area.w &&
                c.queue_area.y<c.law.y+c.law.h && c.law.y<c.queue_area.y+c.queue_area.h));    // the queue stays clear
        Plan closed=plan(1280,800,*t,false,false);
        CHECK(closed.law.w==0 && closed.law_home.w==c.law.w && closed.law_home.y==c.law.y);
        // A queue reaching under the card: the card moves down below it.
        Plan q=c;q.queue_area={q.law.x,q.law.y-4,40,30};place_law(q,true);
        CHECK(q.law.y>=q.queue_area.y+q.queue_area.h && q.law.x==c.law.x);
        // The slide: fully above the battlefield at step 0, home at the last step, always moving down, eased out.
        const int home_y=c.law.y,top=c.anchor.y;
        CHECK(law_slide_y(home_y,c.law.h,top,0)==top-c.law.h && law_slide_y(home_y,c.law.h,top,law_slide_frames)==home_y);
        for(unsigned s=1;s<=law_slide_frames;++s)CHECK(law_slide_y(home_y,c.law.h,top,s)>law_slide_y(home_y,c.law.h,top,s-1));
        CHECK(law_slide_y(home_y,c.law.h,top,1)-law_slide_y(home_y,c.law.h,top,0)>
              law_slide_y(home_y,c.law.h,top,law_slide_frames)-law_slide_y(home_y,c.law.h,top,law_slide_frames-1));
    }
    {   // v0.4 (owner): inside a battle the 16:9 battlefield never moves or resizes when a page slides
        // in (battle Unit Info and the like); the page slides over its right side instead.
        Tracker b=*t;CHECK(b.battle_open);
        const Plan before=plan(1280,720,b,false,false,342);
        auto same=[](const Rect& x,const Rect& y){return x.x==y.x && x.y==y.y && x.w==y.w && x.h==y.h;};
        b.page=Page::info;b.slide=3;const Plan mid=plan(1280,720,b,false,false,342);
        b.slide=Tracker::slide_frames;const Plan open=plan(1280,720,b,false,false,342);
        CHECK(before.wide.w>0 && same(mid.wide,before.wide) && same(open.wide,before.wide) && same(open.base.main,before.base.main));
        // v0.4.3 (owner: remove the old menus): no old side panel over the field; the cards over the field are the design.
        CHECK(same(plan(1280,720,b,true,false,342).wide,before.wide));
        // The game's edge cards stay at the 16:9 edges under a battle page (UNIT MENU attached to the
        // right edge); outside battles the cards on a page read the game's pieces at their DS places (16:9 picture).
        CHECK(moves_edge_cards(b,false,342,true) && moves_edge_cards(b,false,342,false) && !moves_edge_cards(b,false,256,true));
        b.battle_open=false;const Plan town=plan(1280,720,b,false,false,342);                               // outside battles: unchanged
        CHECK(!moves_edge_cards(b,false,342,true) && !moves_edge_cards(b,false,342,false)); // the page's pieces stay at DS places
        CHECK(page_needs_ds_places({true,true,false}) && page_needs_ds_places({true,true,true})); // up, also on its way out
        CHECK(page_needs_ds_places({true,false,false}));                                          // between two pages of a visit
        CHECK(!page_needs_ds_places({true,false,true}) && !page_needs_ds_places({false,true,false}));
        {   // v0.4.1 (owner: "we should keep it all relative"): laid out in the window's 16:9 box, every
            // element keeps the same size next to the game picture at any window size, 16:10 full screen
            // included (before: the clan column x0.53 -> x0.62, the top-screen page x0.45 -> x0.71 and the
            // Auction column x0.42 -> x0.16 at 1920x1200; the column is gone since v0.4.3).
            auto judge_share=[&](int ww,int wh){
                const Rect box=layout_box(ww,wh);
                CHECK(box.w>0 && std::abs(box.w*9-box.h*16)<=16 && box.x>=0 && box.y>=0 && box.x+box.w<=ww && box.y+box.h<=wh);
                Tracker c=*t;c.battle_open=true;c.page=Page::battle;c.slide=0;
                Plan fb=plan(box.w,box.h,c,false,true,342);
                const double g=double(fb.wide.w)/342;
                return double(fb.law_home.w)/law_card_w/g;
            };
            const double full_hd=judge_share(1920,1080);
            CHECK(full_hd>0.98);
            for(auto wh:{std::pair<int,int>{1280,720},{1616,909},{1920,1200},{1280,800},{2560,1440},{1024,768}}){
                CHECK(std::abs(judge_share(wh.first,wh.second)-full_hd)<=full_hd*0.015);
            }
        }
        CHECK(town.wide.w==1280); // widescreen info page without a card: the game's own 16:9 screen
        {   // Taps there: the middle 256 DS px reach the game 1:1, the 16:9 side strips do not (review, Dec 12).
            UiLayout L;set_groups(L,nullptr,0,342);
            const Rect& m=town.base.main;
            CHECK(town.pieces_in_place && to_stacked(town,10,360,&L).x==-1 && !edge_point(town,10,360,&L));
            const viewer_layout::Point q=to_stacked(town,m.x+m.w/2,m.y+m.h/2,&L);CHECK(q.x>=120 && q.x<=136 && q.y>=192);
            CHECK(!before.pieces_in_place); // the battle field keeps its edge rule
        }
    }
    CHECK(plan(1920,1200,*t,false,false).mini==2);
    {   // v0.4 (owner): back from Unit Info (or any page inside the battle) the law panel does not show
        // again; after the battle has ended (the game is on the map) the next battle shows it.
        const auto info=info_page();t->memory.page=Page::info;
        for(int i=0;i<40;++i)t->update(info.data());
        CHECK(t->page==Page::info && t->battle_open);
        t->memory.page=Page::battle;
        for(int i=0;i<4;++i){t->update(page.data());CHECK(!t->battle_began);} // same battle: the player's choice stays
        CHECK(t->page==Page::battle && t->law_auto==0);
        std::vector<uint32_t> map(256*192,0x204060);t->memory={true,Page::other,false,true};
        for(unsigned i=0;i<Tracker::hold_frames+2;++i){t->update(map.data());CHECK(!t->battle_began);}
        CHECK(t->page==Page::other && !t->battle_open);
        t->memory={true,Page::battle};t->phase=battle_phase(commence_word);t->update(page.data());
        CHECK(t->law_auto>0 && t->battle_began); // the next battle: the viewer closes a card left open (J outside battles)
        t->update(page.data());CHECK(!t->battle_began);
        t->phase=battle_phase(turns_word);t->update(page.data());CHECK(t->law_auto==0);
    }
    {   // v0.4.3 (owner, playtest #11): with the battle phase from game memory the card shows by itself
        // during the "COMMENCE!" banner only: not during deployment, the privilege menu or dialogue, and it
        // slides away when the turns begin (the enemy's first turn on the ranch). Values measured on the spare.
        const BattlePhase deploying=battle_phase(0x01020000u),privilege=battle_phase(0x01060000u),
                          dialogue=battle_phase(0x01000000u),commence=battle_phase(0x01080000u),turns=battle_phase(0x01000002u);
        CHECK(deploying.known && !deploying.commence && !deploying.turns && commence.commence && !commence.turns);
        CHECK(turns.turns && !turns.commence && !battle_phase(0).known && !battle_phase(0x02080000u).known);
        // The story intro before the Klesta battle (0x01090000) and the pre-battle state (0x01050000) are not COMMENCE.
        CHECK(battle_phase(0x01090000u).known && !battle_phase(0x01090000u).commence && !battle_phase(0x01050000u).commence);
        Tracker d;d.memory={true,Page::battle};
        auto step=[&](BattlePhase ph,int n){d.phase=ph;for(int i=0;i<n;++i)d.update(page.data());};
        step(deploying,30);CHECK(d.law_waiting && !d.law_auto);
        step(privilege,30);
        {   // v0.4.3 gap 6 (owner choice B): the privilege menu gets the narrow objective/law tab, right-aligned
            // under the Judge button at 85 % scale, clear of the game's list; not with the card, I/R3 or in 4:3.
            CHECK(privilege.privilege && !commence.privilege && !deploying.privilege && !dialogue.privilege && !battle_phase(0x01060002u).privilege);
            CHECK(plan(1920,1080,d,false,false,342).law_tab.w==0);
            d.memory={true,Page::battle,true};
            const Plan pt=plan(1920,1080,d,false,false,342);
            CHECK(pt.wide.w>0 && pt.law.w==0 && pt.law_tab.w==ds_to_px(pt,law_tab_w)*law_tab_pct/100 && pt.law_tab.h==0);
            CHECK(pt.law_tab.x+pt.law_tab.w==pt.anchor.x+pt.anchor.w-ds_to_px(pt,1));
            CHECK(pt.law_tab.y==pt.base.main.y+ds_to_px(pt,29) && pt.law_tab.y>pt.helm.y+pt.helm.h);
            CHECK(pt.law_tab.x>=pt.base.main.x+ds_to_px(pt,privilege_list_right));
            CHECK(plan(1920,1080,d,false,true,342).law_tab.w==0 && plan(1920,1080,d,true,false,342).law_tab.w==0);
            CHECK(plan(1920,1080,d,false,false).law_tab.w==0 && plan(1920,1080,d,false,false,300).law_tab.w==0); // 4:3; too narrow
        }
        d.memory={true,Page::battle};
        step(dialogue,200);CHECK(d.law_waiting && !d.law_auto);
        CHECK(plan(1920,1080,d,false,false,342).law_tab.w==0);
        step(commence,1);CHECK(d.law_auto==Tracker::law_commence_frames && !d.law_waiting);
        step(commence,249);CHECK(d.law_auto==Tracker::law_commence_frames-249);
        step(turns,1);CHECK(d.law_auto==0 && !d.law_waiting);       // first turn: the card slides away
        step(turns,300);step(commence,5);CHECK(d.law_auto==0); // never again by itself in this battle
        CHECK(plan(1920,1080,d,false,false).law.w==0 && plan(1920,1080,d,false,true).law.w>0); // helm / J still opens it
        // A battle joined after its turns began (a loaded state): nothing opens by itself.
        Tracker late;late.memory={true,Page::battle};late.phase=turns;for(int i=0;i<20;++i)late.update(page.data());
        CHECK(!late.law_waiting && !late.law_auto);
        // The banner ending without a turn flag (safety) also closes it.
        Tracker e;e.memory={true,Page::battle};e.phase=commence;e.update(page.data());CHECK(e.law_auto>0);
        e.phase=dialogue;e.update(page.data());CHECK(e.law_auto==0);
        // Owner's Legion flash (Dec 8, Klesta): a battle page during the story cutscene, while the phase word is not a
        // battle phase yet. That must not open the card, and the card still opens at COMMENCE afterwards.
        Tracker c;c.memory={true,Page::battle};
        auto cut=[&](BattlePhase ph,int n){c.phase=ph;for(int i=0;i<n;++i)c.update(page.data());};
        cut(battle_phase(0),14);CHECK(c.law_waiting && !c.law_auto);
        cut(dialogue,200);CHECK(c.law_waiting && !c.law_auto);
        c.phase=commence;c.update(page.data());CHECK(c.law_auto==Tracker::law_commence_frames && !c.law_waiting);
    }
    {   // v0.4.3 memory pages (owner: "we must find a fix"): the page comes from game memory, never from colours.
        // The nearly black, brownish fade of the Klesta camera cut could pass for a dimmed Auction House.
        const auto dim=blank(0x100c08);
        Tracker m;m.memory={true,Page::other};
        for(int i=0;i<20;++i)m.update(dim.data(),dim.data());
        CHECK(m.page==Page::other && m.slide==0 && !m.battle_open);
        // Memory decides even when the colours say otherwise (a battle page drawn, memory says Unit Info) ...
        Tracker i;i.memory={true,Page::info};
        for(int k=0;k<3;++k)i.update(page.data());
        CHECK(i.page==Page::info && i.slide==3 && !i.battle_open);
        // ... and while the memory cannot be read, no page is open.
        Tracker unread;unread.update(page.data());CHECK(unread.page==Page::other && !unread.battle_open);
        Tracker c;c.memory={true,Page::clan};c.update(dim.data(),dim.data());
        CHECK(c.page==Page::clan && c.clan_open && c.slide==1);
        c.memory={true,Page::other};c.update(dim.data(),dim.data());CHECK(!c.clan_open);
        // A battle from memory: begins once, keeps battle_open, and the strip is still read from the pixels.
        {   // Soft reset: the screens are switched off (white) while memory still says battle. Nothing may stay.
            std::vector<uint32_t> white(page.size(),0xffffffffu);
            Tracker w;w.memory={true,Page::battle};
            for(int k=0;k<3;++k)w.update(page.data());
            CHECK(w.page==Page::battle);w.queue.count=3;
            w.update(white.data(),white.data());CHECK(w.page==Page::other && w.queue.count==0 && !w.deploy);
            white[256*100+7]=0xff303030u;w.update(white.data(),white.data());CHECK(w.page==Page::battle); // something on it: a page
        }
        Tracker b;b.memory={true,Page::battle};
        b.update(page.data());CHECK(b.page==Page::battle && b.battle_began && b.battle_open);
        b.update(page.data());CHECK(!b.battle_began && b.queue.count>0);
        // A state is loaded that has Unit Info open: nothing of the battle page before the load fades out over it.
        for (const bool is_loaded : {false, true}) {
            Tracker other = b;
            other.memory = {true, Page::info};
            other.fading = true;
            other.is_state_loaded = is_loaded;
            other.update(dim.data(), dim.data());
            CHECK((other.page == Page::info) == is_loaded && other.battle_open && !other.battle_began);
            CHECK((other.queue.count == 0) == is_loaded);

            // Loaded on the map, or back in the battle, where the queue is that of the state in the first picture.
            Tracker on_map = b;
            on_map.memory = {true, Page::other, false, true};
            on_map.is_state_loaded = is_loaded;
            on_map.update(dim.data(), dim.data());
            CHECK((on_map.page == Page::other) == is_loaded);
            Tracker in_battle;
            in_battle.memory = {true, Page::battle};
            in_battle.is_state_loaded = is_loaded;
            in_battle.update(page.data());
            CHECK((in_battle.queue.count > 0) == is_loaded);
        }
        // Two battles close together (less than battle_gap_frames apart): leaving the battle module ends the first at
        // once, so the second one begins like any other. A pause inside the module is still the same battle.
        b.memory={true,Page::other};for(int k=0;k<60;++k)b.update(dim.data(),dim.data());
        CHECK(b.page==Page::other && b.battle_open);
        b.memory={true,Page::battle};b.update(page.data());CHECK(!b.battle_began);
        b.memory={true,Page::other,false,true};for(int k=0;k<60;++k)b.update(dim.data(),dim.data());
        CHECK(!b.battle_open);
        b.memory={true,Page::battle};b.update(page.data());CHECK(b.battle_began && b.battle_open);
        // The player reads Unit Info, or the game plays a scene, for longer than battle_gap_frames: still the same battle.
        for(const Page inside:{Page::info,Page::other}){
            b.memory={true,inside};
            for(unsigned k=0;k<3*Tracker::battle_gap_frames;++k)b.update(dim.data(),dim.data());
            CHECK(b.page==inside && b.battle_open);
            b.memory={true,Page::battle};b.update(page.data());CHECK(!b.battle_began && b.battle_open);
        }
        b.memory={true,Page::info,false,true};for(unsigned k=0;k<60;++k)b.update(dim.data(),dim.data());
        CHECK(b.page==Page::info && !b.battle_open); // the Unit Info of the main menu
        b.memory={true,Page::battle};b.update(page.data());CHECK(b.battle_began);
        // Fitting Room exit (spare check fitopen 4485-4493): memory ends the page while the card is still shown, the
        // hold keeps it; when the card drops, the page ends at once (no empty side-slot frame on the black screen).
        const auto black=blank(0x000000);
        Tracker f;f.memory={true,Page::info};
        for(int k=0;k<8;++k){f.update(black.data(),black.data());f.card_frame(true);}
        CHECK(f.page==Page::info && f.page_card && f.slide==viewer_hud::Tracker::slide_frames);
        f.memory={true,Page::other};
        f.update(black.data(),black.data());f.card_frame(true);  // card still shown: the hold covers a memory gap
        CHECK(f.page==Page::info && f.hold==viewer_hud::Tracker::hold_frames-1);
        f.update(black.data(),black.data());f.card_frame(false); // the card drops: the page ends this frame
        CHECK(f.page==Page::other && f.slide==0 && f.hold==0 && !f.page_card);
        f.update(black.data(),black.data());f.card_frame(false);CHECK(f.page==Page::other && f.slide==0);
        // A one-frame memory gap while the card stays: the page stays and slides on.
        Tracker g;g.memory={true,Page::info};
        for(int k=0;k<3;++k){g.update(black.data(),black.data());g.card_frame(true);}
        g.memory={true,Page::other};g.update(black.data(),black.data());g.card_frame(true);
        g.memory={true,Page::info};g.update(black.data(),black.data());g.card_frame(true);
        CHECK(g.page==Page::info && g.hold==viewer_hud::Tracker::hold_frames);
        // A page without a card (party Unit Info side slot) keeps the hold as before.
        Tracker u;u.memory={true,Page::info};
        for(int k=0;k<3;++k){u.update(black.data(),black.data());u.card_frame(false);}
        u.memory={true,Page::other};u.update(black.data(),black.data());u.card_frame(false);
        CHECK(u.page==Page::info && !u.page_card);
        for(unsigned k=0;k<viewer_hud::Tracker::hold_frames;++k){u.update(black.data(),black.data());u.card_frame(false);}
        CHECK(u.page==Page::other);
        // The card dropping while memory still says Unit Info changes nothing; without memory nothing changes either.
        Tracker v;v.memory={true,Page::info};
        v.update(black.data(),black.data());v.card_frame(true);v.update(black.data(),black.data());v.card_frame(false);
        CHECK(v.page==Page::info);
        Tracker w;w.memory={true,Page::info};
        w.update(black.data(),black.data());w.card_frame(true);
        w.memory={false,Page::other};w.update(black.data(),black.data());w.card_frame(false);
        CHECK(w.page==Page::info && w.hold==viewer_hud::Tracker::hold_frames-1);
    }
    // Fill list: lip, marker and helm drawn inside the battlefield.
    int fills=0;bool gold=false;
    each_fill(plan(1280,800,*t,false,false),[&](const Rect& r,uint32_t rgb){++fills;CHECK(inside(r,1280,800));gold|=rgb==c_gold;});
    CHECK(fills>20 && gold);
    // Other pages: no HUD pieces.
    auto none=std::make_unique<Tracker>();p=plan(1280,800,*none,false,true);
    CHECK(!p.queue && p.helm.w==0 && p.law.w==0);
    // Info page on a 4:3 frame (v0.4.3 decision 3): no old side column; the game's own screen, 4:3, at full height.
    auto in=tracker_on(Page::info);const auto info=info_page();
    for(int i=0;i<10;++i)in->update(info.data());
    p=plan(1280,800,*in,false,false);
    CHECK(in->slide>0 && p.base.main==viewer_layout::fit(0,0,1280,800));
    p=plan(1280,720,*in,false,false);
    CHECK(p.base.main==viewer_layout::fit(0,0,1280,720));
}

// Widescreen menus: the Clan Menu (parchment lower screen + clan upper page).
static void check_clan_menu(){
    auto upper=blank(0x203040),lower=blank(0x203040);
    put(upper,123,42,0xc3d392);put(upper,226,21,0xd3c379);put(upper,62,21,0x189279);put(upper,164,0,0x283830);
    put(lower,124,0,0xe7ae5d);put(lower,208,0,0x9e6d34);put(lower,145,20,0xd7964d);put(lower,187,21,0xc7863c);put(lower,254,36,0x6d3c14);
    CHECK(clan_menu(upper.data(),lower.data()));
    CHECK(!clan_menu(upper.data(),blank(0x203040).data()));   // area/world map: same upper page, other lower screen
    CHECK(!clan_menu(blank(0x203040).data(),lower.data()));
    auto on=tracker_on(Page::clan);
    for(int i=0;i<10;++i)on->update(upper.data(),lower.data());
    CHECK(on->page==Page::clan && on->slide==Tracker::slide_frames);
    Plan p=plan(1280,720,*on,false,false,342);
    // v0.4.3 (owner: remove the old menus): no old clan column; the Clan card owns the page, the game's 16:9 screen otherwise.
    CHECK(p.wide.w==1280);
    CHECK(shows_wide(*on,false,342));
    CHECK(on->clan_open);
    // Leaving the menu: after the hold the page drops.
    const auto black=blank(0x000000),map=blank(0x203040);
    on->memory.page=Page::other;on->update(upper.data(),black.data());CHECK(!on->clan_open);
    for(int i=0;i<=static_cast<int>(Tracker::hold_frames);++i)on->update(upper.data(),map.data());
    CHECK(on->page==Page::other && on->slide==0);
    CHECK(faded_out(black.data()) && !faded_out(map.data()));
}

static void check_bazaar(){
    const auto upper=blank(0x203040),shop=blank(0x302018);
    auto on=tracker_on(Page::bazaar);
    for(int i=0;i<10;++i)on->update(upper.data(),shop.data());
    CHECK(on->page==Page::bazaar && on->slide==Tracker::slide_frames);
    Plan p=plan(1280,720,*on,false,false,342);
    CHECK(p.wide.w==1280 && shows_wide(*on,false,342)); // v0.4.3: no old side column (the Bazaar card owns the page)
    CHECK(!moves_edge_cards(*on,false,342,false)); // the Bazaar card reads the game's pieces at their DS places (build 41)
    const auto room=blank(0x203040);on->memory.page=Page::other; // back to the shop counter
    for(int i=0;i<=static_cast<int>(Tracker::hold_frames);++i)on->update(room.data(),shop.data());
    CHECK(on->page==Page::other && on->slide==0);
}

static void check_auction(){
    auto upper=blank(0x203040);
    const int pts[][3]={{9,0,0x594979},{80,0,0x924959},{160,0,0xb26971},{246,0,0x594979},{44,5,0xb26971},{100,20,0x924959},
                        {182,18,0x924959},{1,60,0x924959},{100,44,0x924959},{1,150,0x924959},{254,44,0x924959}};
    for(const auto& q:pts)put(upper,q[0],q[1],static_cast<uint32_t>(q[2]));
    CHECK(auction_page(upper.data()));
    // v0.4.3: a fourth area row's band at (254,150) keeps the page (Fluorgis lists four areas).
    {auto four=upper;put(four,254,150,0x692849);CHECK(auction_page(four.data()));}
    // v0.4.0: the Areas page's selection arrow (x 0..10, row 2 selected: 0xeb8a00 at 3,100) keeps the page.
    {auto arrow=upper;for(int y=88;y<=104;++y)for(int x=2;x<=9;++x)put(arrow,x,y,0xeb8a00);CHECK(auction_page(arrow.data()));}
    auto most=upper;put(most,254,44,0x203040);CHECK(!auction_page(most.data()));
    const auto room=blank(0x302018);
    auto on=tracker_on(Page::auction);
    for(int i=0;i<10;++i)on->update(upper.data(),room.data());
    CHECK(on->page==Page::auction && on->slide==Tracker::slide_frames);
    // v0.4.3 (owner, Dec 12: "You must remove those not just patch over"): no old side column in widescreen. Under
    // the Auction House card (viewer_auction_house) the window keeps the game's own 16:9 room, its pieces at DS places.
    Plan p=plan(1280,720,*on,false,false,342);
    CHECK(p.wide.w==1280 && shows_wide(*on,false,342) && p.pieces_in_place);
    CHECK(!moves_edge_cards(*on,false,342,false));
    // v0.4.3 (decision 3): a 4:3 wide-gate frame shows the game's own screen; no side column there either.
    const Plan dev=plan(1280,720,*on,false,false,256);
    CHECK(dev.base.main.w>0 && dev.wide.w==0);
    on->memory.page=Page::other;
    for(int i=0;i<=static_cast<int>(Tracker::hold_frames);++i)on->update(room.data(),room.data());
    CHECK(on->page==Page::other && on->slide==0);
}

static void check_touch(){
    auto t=tracker_on(Page::battle);const auto page=battle_page();for(int i=0;i<3;++i)t->update(page.data());
    const Plan p=plan(1280,800,*t,false,true);
    CHECK(to_stacked(p,p.queue_area.x+2,p.queue_area.y+2).x==-1);  // queue is not a touch area
    CHECK(to_stacked(p,p.helm.x+2,p.helm.y+2).x==-1);              // helm plate is a HUD button
    CHECK(to_stacked(p,p.law.x+2,p.law.y+2).x==-1);                // law panel
    const viewer_layout::Point q=to_stacked(p,640,500);CHECK(q.x>=0 && q.y>=192); // battlefield still works
}

// The arrow of the hit preview as three languages draw it: the head's outline, rim and edge, and a word that differs.
template<class Put> static void arrow(Put put,int dx,int dy,uint32_t fill){
    constexpr uint32_t line=0x2c3434,rim=0xffc74d,edge=0xdf751c;
    for(int x=78;x<104;++x)for(int y=112;y<121;++y)put(x+dx,y+dy,(x*7+y*3+dx)%5<2?0x963424:0xcf7d3c);
    for(int y=112;y<120;++y)for(int x=125;x<175;++x)put(x+dx,y+dy,fill);
    const struct {int y,x0,x1;uint32_t c;} runs[]={{112,176,176,line},{112,177,177,0x454534},{112,178,178,rim},{114,178,179,line},{114,180,180,0xe7a645},{114,181,181,rim},
        {120,171,172,line},{120,173,173,0x6d5d3c},{120,174,175,rim},{120,176,176,0xef9e34},{120,177,178,edge},{124,163,164,line},{124,166,166,rim},{124,167,168,0xe78624},{124,169,170,edge}};
    for(const auto& q:runs)for(int x=q.x0;x<=q.x1;++x)put(x+dx,q.y+dy,q.c);
}
static void check_preview(){
    // Lower screen with the hit preview; upper screen with a Weak icon and an Absorb icon.
    auto lower=blank(0x203040);
    arrow([&](int x,int y,uint32_t c){put(lower,x,y,c);},0,0,0xd7ef45);
    CHECK(hit_preview(lower.data()) && !hit_preview(blank().data()));
    // French and Spanish have a longer word, so the arrow stands further right and one row lower. At a low chance to hit
    // it is dark inside. While it slides in or out it is somewhere else, and a part of it is no arrow.
    for(const auto& [dx,dy]:{std::pair{0,0},std::pair{6,1},std::pair{8,1}})for(const uint32_t fill:{0xd7ef45u,0x2c3434u}){
        auto s=blank(0x203040);arrow([&](int x,int y,uint32_t c){put(s,x,y,c);},dx,dy,fill);
        CHECK(hit_preview(s.data()));
        put(s,174+dx,120+dy,0x203040);CHECK(!hit_preview(s.data()));
    }
    for(const auto& [dx,dy]:{std::pair{0,8},std::pair{0,-6},std::pair{-20,0},std::pair{30,1}}){
        auto s=blank(0x203040);arrow([&](int x,int y,uint32_t c){put(s,x,y,c);},dx,dy,0xd7ef45);CHECK(!hit_preview(s.data()));}
    auto upper=battle_page();
    block(upper,8,68,240,30,0xc3a271);               // the box
    block(upper,62,73,8,8,0x30a040);                 // Weak icon
    block(upper,174,87,8,8,0xe08020);                // Absorb icon
    CHECK(weak_box(upper.data()));
    {   // After a broken law the page and this box are teal: the box is known there too (Asp, 12915).
        auto teal=upper;block(teal,8,68,240,30,0x79bab2);block(teal,62,73,8,8,0x30a040);block(teal,174,87,8,8,0xe08020);
        CHECK(weak_box(teal.data()));
        block(teal,100,60,60,30,0x206971);CHECK(!weak_box(teal.data()));
    }
    auto t=tracker_on(Page::battle);for(int i=0;i<3;++i)t->update(upper.data(),lower.data());
    CHECK(t->preview);
    // No preview on the lower screen.
    auto n=tracker_on(Page::battle);const auto plain=blank(0x203040);for(int i=0;i<3;++i)n->update(upper.data(),plain.data());
    CHECK(!n->preview);

    // v0.4.3 (audit #37): in a 16:9 window the edge mover moves the preview with the attacker's
    // nameplate (-43 DS px on a 342-wide frame), so the 256-wide lower screen no longer has it at
    // its DS place. The tracker finds it in the widened frame.
    CHECK(!hit_preview_shift(plain.data()).has_value() && hit_preview_shift(lower.data())==0);
    for(const int dx:{-43,43}){
        std::vector<uint32_t> wide(342*192,0x203040);
        auto wput=[&](int x,int y,uint32_t c){wide[static_cast<size_t>(y)*342+x]=c;};
        const int o=43+dx;
        arrow([&](int x,int y,uint32_t c){wput(o+x,y,c);},0,0,0xd7ef45);
        CHECK(hit_preview_shift(plain.data(),wide.data(),342)==dx);
        CHECK(!hit_preview_shift(plain.data(),wide.data(),256).has_value()); // no widened frame: DS place only
        auto w=tracker_on(Page::battle);for(int i=0;i<3;++i)w->update(upper.data(),plain.data(),wide.data(),342);
        CHECK(w->preview && w->preview_dx==dx);
        // Leaving the battle page clears the shift.
        const auto other=blank(0x102030);w->memory.page=Page::other;for(unsigned i=0;i<=Tracker::hold_frames;++i)w->update(other.data(),plain.data());
        CHECK(!w->preview && w->preview_dx==0);
    }
    // The old behaviour stays: a preview at its DS place on the lower screen has no shift.
    auto d=tracker_on(Page::battle);for(int i=0;i<3;++i)d->update(upper.data(),lower.data(),nullptr,342);
    CHECK(d->preview && d->preview_dx==0);
}

// Only the viewer state needed by the shared Judge renderer.
struct JudgeWindow {
    Tracker hud;
    struct Cards {
        struct Popup { unsigned left = 0; } popup;
    } law_cards;
    bool law_open = false;
    unsigned law_slide = 0;
};

// Judge and Close appear only at rest, in free space outside the clickable helm.
static void check_judge_shortcuts() {
    using viewer_card_hint::Action;
    auto window = std::make_unique<JudgeWindow>();
    const auto page = battle_page();
    window->hud.memory = {true, Page::battle};
    for (int frame = 0; frame < 3; ++frame) window->hud.update(page.data());
    window->hud.law_auto = 0;
    Plan hud = plan(1280, 720, window->hud, false, false, 342);
    const Rect box = viewer_card_hint::battle_box(hud);
    CHECK(box.w > 0 && box.h > 0 && box.x + box.w < hud.helm.x);
    const auto painted = [&](bool covered) {
        std::vector<Rect> cells;
        if (!viewer_card_hint::is_battle_hint_due(*window, covered)) return cells;
        const Action action = viewer_card_hint::battle_action(window->law_open);
        viewer_card_hint::draw(action, viewer_card_hint::battle_box(hud), [&](Rect cell, uint32_t) {
            CHECK(box.contains(cell.x, cell.y) && box.contains(cell.x + cell.w - 1, cell.y + cell.h - 1));
            cells.push_back(cell);
        });
        return cells;
    };
    const auto expected = [&](Action action) {
        std::vector<Rect> cells;
        viewer_card_hint::draw(action, box, [&](Rect cell, uint32_t) { cells.push_back(cell); });
        return cells;
    };
    const auto judge = painted(false);
    CHECK(!judge.empty() && judge == expected(Action::judge));
    CHECK(painted(true).empty());
    window->hud.law_auto = 1;
    CHECK(painted(false).empty());
    window->hud.law_auto = 0;
    window->law_cards.popup.left = 1;
    CHECK(painted(false).empty());
    window->law_cards.popup.left = 0;
    window->law_slide = 1;
    CHECK(painted(false).empty());
    window->law_open = true;
    hud = plan(1280, 720, window->hud, false, true, 342);
    CHECK(painted(false).empty());
    window->law_slide = law_slide_frames;
    CHECK(painted(false) == expected(Action::close) && painted(false) != judge);
    hud.panels[1] = box;
    CHECK(painted(false).empty());
}

// The hint speaks the game's language, and the plate is as wide as L3 and its words need.
static void check_judge_hint_in(viewer_words::Language language, const char* judge, const char* close) {
    using viewer_card_hint::Action;
    viewer_words::Store store;
    CHECK(std::strcmp(viewer_card_hint::words_of(store).judge, "Judge") == 0);
    CHECK(std::strcmp(viewer_card_hint::words_of(store).close, "Close") == 0);
    store.language = language;
    std::strcpy(store.text[viewer_words::back], close); // the game's own word, from its text file
    store.known[viewer_words::back] = true;
    const viewer_card_hint::Words words = viewer_card_hint::words_of(store);
    CHECK(std::strcmp(words.judge, judge) == 0 && std::strcmp(words.close, close) == 0);

    auto tracker = tracker_on(Page::battle);
    const auto page = battle_page();
    for (int frame = 0; frame < 3; ++frame) tracker->update(page.data());
    const Plan hud = plan(1280, 720, *tracker, false, false, 342);
    const Rect english_box = viewer_card_hint::battle_box(hud);
    const Rect box = viewer_card_hint::battle_box(hud, words);
    CHECK(box.w >= english_box.w && box.x + box.w == english_box.x + english_box.w);
    for (const Action action : {Action::judge, Action::close}) {
        const int word_width = viewer_shop::text_w(action == Action::judge ? judge : close) - 1;
        int left_edge = box.x + box.w; // of the word beside L3
        int right_edge = 0;
        const auto measure = [&](Rect cell, uint32_t colour) {
            CHECK(box.contains(cell.x, cell.y) && box.contains(cell.x + cell.w - 1, cell.y + cell.h - 1));
            if (colour != viewer_card_hint::ink || cell.x < box.x + ds_to_px(hud, viewer_card_hint::stick_width)) return;
            left_edge = std::min(left_edge, cell.x);
            right_edge = std::max(right_edge, cell.x + cell.w);
        };
        viewer_card_hint::draw(action, box, measure, words);
        CHECK(right_edge - left_edge >= ds_to_px(hud, word_width) - 1); // the whole word
        CHECK(right_edge <= box.x + box.w - ds_to_px(hud, 2));          // and no letter on the plate's edge
    }
}

static void check_translated_judge_hints() {
    check_judge_hint_in(viewer_words::Language::english, "Judge", "Close");
    check_judge_hint_in(viewer_words::Language::french, "Juge", "Retour");
    check_judge_hint_in(viewer_words::Language::spanish, "Juez", "Volver");
}

static void check_widescreen(){
    auto t=tracker_on(Page::battle);const auto page=battle_page();for(int i=0;i<3;++i)t->update(page.data());
    const Plan p=plan(1280,720,*t,false,false,342);
    CHECK(p.wide.x==0 && p.wide.y==0 && p.wide.w==1280 && p.wide.h==720); // 342x192 fills a 16:9 window, no black row
    for(const auto& [w,h]:{std::pair<int,int>{1536,864},{1616,909},{1920,1080},{2560,1440},{3840,2160}}){
        const Rect r=plan(w,h,*t,false,false,342).wide;CHECK(r.x==0 && r.y==0 && r.w==w && r.h==h);}
    {   // Other window shapes: the 16:9 box of our cards, bars as before. Another picture width keeps its own shape.
        const Rect r=plan(1920,1200,*t,false,false,342).wide,c=layout_box(1920,1200);
        CHECK(r.x==c.x && r.y==60 && r.y==c.y && r.w==1920 && r.h==1080 && r.h==c.h);
        const Rect o=wide_box(1920,1080,448),f=viewer_layout::fit_aspect(0,0,1920,1080,448,screen_h);
        CHECK(o.y==f.y && o.w==f.w && o.h==f.h);
    }
    CHECK(p.base.main.x==160 && p.base.main.w==958 && p.base.main.h==p.wide.h); // the guest's 256 px in the middle
    CHECK(p.anchor==p.wide && p.queue_area.x==0);                // queue anchored to the wide left edge
    CHECK(p.helm.x+p.helm.w>1280-ds_to_px(p,40) && p.helm.x+p.helm.w<=1280);
    // Pass 5: the helm stays clear of Back (settled at DS x 223, moved 43 px right: wide x 309).
    CHECK(p.helm.x+p.helm.w+ds_to_px(p,2)<=p.wide.x+309*p.wide.w/342);
    CHECK(to_stacked(p,40,400).x==-1);                           // side strips are not the touch screen
    const viewer_layout::Point q=to_stacked(p,160,ds_to_px(p,100));CHECK(q.x==0 && q.y>=192);
    // ws6: a wide frame from the runtime (battle scene, story intro included) is
    // shown on any page; outside a battle I/R3 is the classic view (drawn by the window; no side
    // layout here); without a wide frame nothing is wide.
    auto none=std::make_unique<Tracker>();
    CHECK(plan(1280,720,*none,false,false,342).wide.w==1280);
    CHECK(plan(1280,720,*none,true,false,342).wide.w==0);
    CHECK(shows_wide(*t,true,342) && !shows_wide(*none,true,342) && !shows_wide(*t,false,256));
    CHECK(plan(1280,720,*t,false,false,256).wide.w==0);
}

// Pass 4: clicks on HUD pieces the runtime moved map back to the game's positions.
static void check_ui_groups(){
    const int groups[]={190,100,255,159,43,  0,150,89,189,-43}; // Commands (right), nameplate (left)
    UiLayout L;set_groups(L,groups,2,342);
    CHECK(L.valid && L.extra==43 && L.n==2);
    CHECK(ui_touch_x(L,43+200+43,120)==200);   // Commands at their new place -> original DS x
    CHECK(ui_touch_x(L,43+200,120)==-1);       // their old place is battlefield now
    CHECK(ui_touch_x(L,43+128,30)==128);       // plain battlefield
    CHECK(ui_touch_x(L,10,170)==0);            // nameplate moved 43 px left (display only) over the strip: v0.4 the edge column
    CHECK(ui_touch_x(L,43+60,100)==60);        // above it: plain battlefield
    CHECK(ui_touch_x(L,43+100,170)==100);      // its old place (battlefield now) reaches the game: the portrait is no control
    bool edge=false;
    CHECK(ui_touch_x(L,10,100,&edge)==0 && edge);   // v0.4: side strip -> the nearest edge column (the game turns toward it)
    CHECK(ui_touch_x(L,43+128,30,&edge)==128 && !edge);
    {   // The edge point steps inward past a control's old place (<= 32 px), else no touch.
        const int g1[]={230,50,255,60,20};UiLayout E;set_groups(E,g1,1,342);
        CHECK(ui_touch_x(E,330,55,&edge)==229 && edge);
        const int g2[]={200,50,255,60,20};UiLayout F;set_groups(F,g2,1,342);
        CHECK(ui_touch_x(F,330,55,&edge)==-1);
        CHECK(ui_touch_x(F,330,70,&edge)==255 && edge); // another row: the edge itself
    }
    // Through the window plan: a click on the moved Commands reaches the game.
    auto t=tracker_on(Page::battle);const auto page=battle_page();for(int i=0;i<3;++i)t->update(page.data());
    const Plan p=plan(1280,720,*t,false,false,342);
    const int px=p.wide.x+static_cast<int>(static_cast<int64_t>(43+220+43)*p.wide.w/342),py=p.wide.y+p.wide.h*130/192;
    const viewer_layout::Point q=to_stacked(p,px,py,&L);CHECK(q.x>=219 && q.x<=221 && q.y>=192+129 && q.y<=192+131);
    UiLayout none;set_groups(none,nullptr,0,256);CHECK(!none.valid);
}

// Pass 5: mouse targeting in the widened battle, windowed and full screen.
// Every DS column of the guest's screen, clicked at the middle of where the
// viewer draws it (StretchDIBits: wide column k covers [k*W/wide_w,(k+1)*W/wide_w)),
// reaches the game as that column; strips and old HUD places are refused.
// v0.4 region overworld: a scene group (the whole map moved left by the camera limit) passes
// taps through to where the game drew them; a Main Menu group listed first keeps its own mapping.
static void check_scene_group(){
    UiLayout L;
    const int groups[]={182,0,269,17,43, -43,0,298,141,-40+scene_group_tag};
    set_groups(L,groups,2,342);
    CHECK(L.n==2 && L.g[1].scene && L.g[1].dx==-40 && !L.g[0].scene && L.g[0].dx==43);
    CHECK(ui_touch_x(L,10,60)==10-43+40);                    // the left strip: the map's own column 7
    CHECK(ui_touch_x(L,250,60)==250-43+40);                  // right side too
    CHECK(ui_touch_x(L,341,60)==-1);                         // past the game's screen: no touch
    CHECK(ui_touch_x(L,182+43+43+5,5)==182+5);               // Main Menu, moved right: its own place
    CHECK(ui_touch_x(L,100,150)==100-43);                    // below the scene (description box): unshifted
    // The open Main Menu (DS columns 174..251) stands at 260..337 of the picture. Bare map left of it lies over the game's
    // own menu rows: refused. Its rows and the map further left keep their places.
    const int open[]={174,5,251,68,43, -43,0,298,191,-43+scene_group_tag};
    set_groups(L,open,2,342);
    CHECK(ui_touch_x(L,247,24)==-1 && ui_touch_x(L,174,41)==-1);
    CHECK(ui_touch_x(L,300,24)==214 && ui_touch_x(L,300,57)==214);
    CHECK(ui_touch_x(L,173,41)==173 && ui_touch_x(L,247,100)==247);
}
static void check_targeting(){
    auto t=tracker_on(Page::battle);const auto page=battle_page();for(int i=0;i<3;++i)t->update(page.data());
    const int groups[]={0,0,40,12,-43, 214,2,250,22,43, 0,140,120,191,-43}; // readout, Back, nameplate
    UiLayout L;set_groups(L,groups,3,342);
    const int sizes[][2]={{1280,720},{1920,1080},{2560,1440},{1280,800},{1366,768},{3440,1440},{1024,768}};
    for(const auto& sz:sizes){
        const Plan p=plan(sz[0],sz[1],*t,false,false,342);
        CHECK(p.wide.w>0 && p.wide.x>=0 && p.wide.y>=0 && p.wide.x+p.wide.w<=sz[0] && p.wide.y+p.wide.h<=sz[1]);
        auto col=[&](int k){return p.wide.x+static_cast<int>((static_cast<int64_t>(2*k+1)*p.wide.w)/(2*342));};
        auto row=[&](int y){return p.wide.y+static_cast<int>((static_cast<int64_t>(2*y+1)*p.wide.h)/(2*192));};
        for(int x=0;x<256;++x)for(int y:{60,100,130,170}){
            const int px=col(43+x),py=row(y);
            const viewer_layout::Point q=to_stacked(p,px,py,&L);
            if(y==170 && x<=77)continue; // the moved nameplate (wide 0..120) covers these columns
            if(p.law.contains(px,py)){CHECK(q.x==-1 && !refused_point(p,px,py,&L));continue;} // the Judge panel (shown at battle start) sits over the field; its clicks are the viewer's
            CHECK(q.x==x && q.y==192+y);                  // exact column and row, centre to both edges
            CHECK(!refused_point(p,px,py,&L));
        }
        for(int k:{0,20,42, 299,320,341})for(int y:{60,100}){ // v0.4: side strips reach the game at the nearest edge column
            if(p.queue_area.contains(col(k),row(y)) || p.law.contains(col(k),row(y)))continue;
            CHECK(to_stacked(p,col(k),row(y),&L).x==(k<43?0:255) && !refused_point(p,col(k),row(y),&L) && edge_point(p,col(k),row(y),&L));
        }
        CHECK(!edge_point(p,col(43+128),row(100),&L));
        CHECK(to_stacked(p,col(30),row(170),&L).x==0 && !refused_point(p,col(30),row(170),&L)); // the moved nameplate (display only): the edge
        CHECK(to_stacked(p,col(43+110),row(170),&L).x==110); // its old place is battlefield: touch passes (Luso case)
        CHECK(refused_point(p,col(43+230),row(10),&L));  // Back's old place (a control there) is refused
        const viewer_layout::Point back=to_stacked(p,col(43+230+43),row(10),&L);
        CHECK(back.x==230 && back.y==192+10);               // moved Back reaches the game's Back, not terrain
        CHECK(!refused_point(p,p.helm.x+1,p.helm.y+1,&L)); // the helm is a viewer button
        // Outside the frame (letterbox / pillarbox bars): nothing, not refused (no battlefield drawn there).
        if(p.wide.y>0)CHECK(to_stacked(p,p.wide.x+5,p.wide.y-1,&L).x==-1 && !refused_point(p,p.wide.x+5,p.wide.y-1,&L));
        if(p.wide.x>0)CHECK(to_stacked(p,p.wide.x-1,p.wide.y+5,&L).x==-1 && !refused_point(p,p.wide.x-1,p.wide.y+5,&L));
    }
    // The 961-27 playtest clicks at 1280x720 (client): the right-edge tile reaches
    // DS column 255 (the last one), the left-strip tile is refused, Luso's body is
    // inside the guest screen.
    const Plan p=plan(1280,720,*t,false,false,342);
    CHECK(to_stacked(p,1118,329,&L).x==255);
    CHECK(!refused_point(p,110,371,&L) && to_stacked(p,110,371,&L).x==0); // v0.4: the left-strip tile -> the edge column
    const viewer_layout::Point luso=to_stacked(p,580,448,&L);CHECK(luso.x==111 && luso.y==192+119);
    // 961-27 / t5w3: in Attack the nameplate group with the portrait spans DS 0..125 x 95..191
    // (bounding box). Luso's body at DS (113,98) is inside that box but is battlefield.
    {
        const int attack[]={0,95,125,191,-43};UiLayout A;set_groups(A,attack,1,342);
        CHECK(to_stacked(p,585,369,&A).x==113 && !refused_point(p,585,369,&A));
        CHECK(!refused_point(p,100,600,&A) && to_stacked(p,100,600,&A).x==0); // the moved portrait over the strip: the edge (v0.4)
    }
    // Not wide: nothing is refused (the 4:3 battle keeps its old behaviour).
    CHECK(!refused_point(plan(1280,720,*t,false,false,256),20,300,&L));
}

int main(){
    check_judge_shortcuts();
    check_translated_judge_hints();
    check_badges();check_snapshot();check_plan();check_clan_menu();check_bazaar();check_auction();check_touch();check_preview();check_widescreen();check_ui_groups();check_scene_group();check_targeting();
    std::puts("dev_window_hud: pages, queue snapshot/freeze, layout, law panel and touch PASS");
    return 0;
}
