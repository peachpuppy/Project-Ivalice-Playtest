// Authored pixels and geometry only; no captures, devices or game data.
#include "dev_window_hud.hpp"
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
    block(s,40,110,120,80,0xeba210);       // ring (orange) behind the actor and the left area
    block(s,0,110,40,80,0xebd38a);
    block(s,112,130,20,36,actor);          // actor sprite
    block(s,114,166,16,4,0x101008);        // its ground shadow
    block(s,148,166,12,10,0xfbfbeb);       // R badge
    block(s,170,156,18,20,0x00d04848);     // mini 1
    block(s,202,152,12,24,0x0040a040);     // mini 2
    block(s,230,156,18,20,0x00d04848);     // mini 3
    if(inspect){put(s,99,170,0xfbfbeb);put(s,104,171,0xfbfbeb);put(s,108,171,0xfbfbeb);}
    else{ // position number "01" under the ring
        for(int y=178;y<183;++y){put(s,131,y,0xebcb79);put(s,132,y,0xebcb79);}
        for(auto xy:{std::pair{121,179},std::pair{121,181},std::pair{126,179},std::pair{126,181}})put(s,xy.first,xy.second,0xebcb79);
    }
    return s;
}
static std::vector<uint32_t> info_page(){
    auto s=blank(0x002830);
    put(s,4,4,0x00a2aa);put(s,60,4,0x0082a2);put(s,200,4,0x00598a);
    return s;
}

static void check_classify(){
    CHECK(classify(nullptr)==Page::other);
    CHECK(classify(blank().data())==Page::other);
    CHECK(classify(battle_page().data())==Page::battle);
    CHECK(classify(info_page().data())==Page::info);
    auto faded=battle_page();for(auto& p:faded)p=(p>>1)&0x7f7f7f;
    CHECK(classify(faded.data())==Page::other);
    CHECK(!inspecting(battle_page().data()) && inspecting(battle_page(0x00c040e0,true).data()));
    CHECK(first_selected(battle_page().data()) && !first_selected(battle_page(0x00c040e0,true).data()));
    auto two=battle_page();put(two,129,183,0xebcb79);CHECK(!first_selected(two.data())); // "02"-like
    auto lower=blank(0x203040);
    CHECK(!deploying(lower.data()));
    for(auto xy:{std::pair{20,6},std::pair{40,10},std::pair{60,8}})put(lower,xy.first,xy.second,0x142c34);
    CHECK(deploying(lower.data()));
}

static void check_snapshot(){
    auto t=std::make_unique<Tracker>();
    const auto page=battle_page();
    t->update(page.data());
    CHECK(t->queue.count==0);                     // not settled yet (1 frame)
    t->update(page.data());
    CHECK(t->page==Page::battle && !t->inspect && t->queue.count==4);
    const Sprite& actor=t->queue.slot[0];
    // Fixed windows (not trimmed): the unit keeps its place inside the window.
    CHECK(actor.w==58 && actor.h==64 && actor.ground==56);
    CHECK(actor.ox0==12 && actor.ox1==31 && actor.oy0==16);     // ring, shadow, R badge keyed out
    CHECK(actor.get(12,16)==(0xff000000u|0x00c040e0) && actor.get(0,0)==0);
    CHECK(t->queue.slot[1].w==30 && t->queue.slot[1].ox0==6 && t->queue.slot[1].ox1==23);
    CHECK(t->queue.slot[2].ox0==8 && t->queue.slot[2].ox1==19 && t->queue.slot[3].w==32);
    // Motion inside a window is kept: a unit one row higher stays one row higher.
    {
        auto up=battle_page();
        for(int y=156;y<176;++y)for(int x=170;x<188;++x)put(up,x,y,0xebd38a);
        for(int y=155;y<175;++y)for(int x=170;x<188;++x)put(up,x,y,0x00d04848);
        auto u=std::make_unique<Tracker>();for(int i=0;i<3;++i)u->update(up.data());
        CHECK(u->queue.slot[1].oy0==t->queue.slot[1].oy0-1);
    }
    const uint64_t v=t->version;
    t->update(page.data());CHECK(t->version==v);  // unchanged strip: no new snapshot
    // Inspecting another unit: the strip changes, the queue keeps the actor.
    const auto inspected=battle_page(0x0080ff80,true);
    t->update(inspected.data());
    CHECK(t->inspect && t->queue.slot[0].get(12,16)==(0xff000000u|0x00c040e0) && t->version==v);
    // Back on the actor (no L badge) with a new acting unit: new snapshot.
    const auto next=battle_page(0x0080ff80,false);
    t->update(next.data());t->update(next.data());t->update(next.data());
    CHECK(!t->inspect && t->queue.slot[0].get(12,16)==(0xff000000u|0x0080ff80) && t->version==v+1);
    // Mid-scroll: a strip that changes every frame never gives a snapshot.
    auto m=std::make_unique<Tracker>();
    for(int i=0;i<20;++i){auto f=battle_page(0x00c040e0+static_cast<uint32_t>(i)*0x010000);m->update(f.data());}
    CHECK(m->queue.count==0 && m->version==0);
    // Formation: no queue snapshot taken.
    auto f=std::make_unique<Tracker>();auto lower=blank(0x203040);
    for(auto xy:{std::pair{20,6},std::pair{40,10},std::pair{60,8}})put(lower,xy.first,xy.second,0x142c34);
    for(int i=0;i<3;++i)f->update(page.data(),lower.data());CHECK(f->deploy && f->queue.count==0);
    // Leaving battle drops the queue after the hold.
    const auto other=blank();
    for(unsigned i=0;i<=Tracker::hold_frames;++i)t->update(other.data());
    CHECK(t->page==Page::other && t->queue.count==0);
}

static bool inside(const Rect& r,int w,int h){return r.x>=0 && r.y>=0 && r.x+r.w<=w && r.y+r.h<=h;}
static void check_plan(){
    auto t=std::make_unique<Tracker>();const auto page=battle_page();
    auto turn=blank();put(turn,4,2,0x4dc786);put(turn,6,5,0x4dc786);
    put(turn,3,8,0x4dc786);put(turn,0,2,0x142c34);
    for(int i=0;i<3;++i)t->update(page.data(),turn.data());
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
    Plan p=plan(1280,800,*t,false,false);
    CHECK(p.mini==1 && p.law.w>0);                     // law panel shows briefly at battle start
    for(unsigned i=0;i<Tracker::law_frames;++i)t->update(page.data());
    p=plan(1280,800,*t,false,false);CHECK(p.law.w==0); // then closes
    p=plan(1280,800,*t,false,true);CHECK(p.law.w>0 && inside(p.law,1280,800) && p.law.y>p.helm.y+p.helm.h-1);
    p=plan(1280,800,*t,true,true);CHECK(p.law.w==0 && p.base.info.w>0);  // whole top screen open: no second law panel
    {   // v0.4 Judge card (owner option 2): at the battlefield's scale, right-aligned under the 19-px Judge
        // button, below the height readout's rows, never over the turn queue; its home is known while
        // closed (the window slides it away from there).
        Plan c=plan(1280,800,*t,false,true);
        CHECK(c.helm.w==ds_to_px(c,19) && std::abs(c.helm.x+c.helm.w-(c.anchor.x+c.anchor.w-ds_to_px(c,screen_w-helm_x-helm_size)))<=1);
        CHECK(c.law.w==ds_to_px(c,law_card_w) && c.law.x>=c.anchor.x && c.law.x+c.law.w<=c.anchor.x+c.anchor.w && c.law.y>=c.helm.y+c.helm.h); // 4:3: wider than the room left of the button
        const Plan cw=plan(1280,720,*t,false,true,342);                                        // 16:9: right-aligned under the button
        CHECK(cw.wide.w>0 && cw.law.w==ds_to_px(cw,law_card_w) && cw.law.x+cw.law.w==cw.helm.x+cw.helm.w && cw.law.x>cw.anchor.x);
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
        CHECK(open.side.w>0 && open.side.x+open.side.w<=1280 && open.side.x>640 && mid.side.x>open.side.x); // slides in at the right
        CHECK(to_stacked(open,open.side.x+4,open.side.y+4).x==-1);                                         // its clicks are the page's
        const Plan with_i=plan(1280,720,b,true,false,342);                                                 // I/R3 there: no second copy
        CHECK(same(with_i.wide,before.wide) && with_i.base.info.w==0);
        // The game's edge cards stay at the 16:9 edges under a battle page (UNIT MENU attached to the
        // right edge); outside battles a page layout shows the 4:3 screen, cards at their DS places.
        CHECK(moves_edge_cards(b,false,342,true) && moves_edge_cards(b,false,342,false) && !moves_edge_cards(b,false,256,true));
        b.battle_open=false;const Plan town=plan(1280,720,b,false,false,342);                               // outside battles: unchanged
        CHECK(!moves_edge_cards(b,false,342,true));
        {   // v0.4.1 (owner: "we should keep it all relative"): laid out in the window's 16:9 box, every
            // element keeps the same size next to the game picture at any window size, 16:10 full screen
            // included (before: the clan column x0.53 -> x0.62, the top-screen page x0.45 -> x0.71 and the
            // Auction column x0.42 -> x0.16 at 1920x1200).
            struct Shares{double judge,clan,info,auction;};
            auto shares=[&](int ww,int wh){
                const Rect box=layout_box(ww,wh);
                CHECK(box.w>0 && std::abs(box.w*9-box.h*16)<=16 && box.x>=0 && box.y>=0 && box.x+box.w<=ww && box.y+box.h<=wh);
                Tracker c=*t;c.battle_open=true;c.page=Page::battle;c.slide=0;
                Plan fb=plan(box.w,box.h,c,false,true,342);
                const double g=double(fb.wide.w)/342;
                Shares out{double(fb.law_home.w)/law_card_w/g,0,0,0};
                c.battle_open=false;c.slide=Tracker::slide_frames;
                c.page=Page::clan;Plan pc=plan(box.w,box.h,c,false,false,256);
                const double gp=double(pc.base.main.h)/screen_h;
                out.clan=double(pc.clan_dst[0].w)/pc.clan_src[0].w/gp;
                c.page=Page::info;Plan pi=plan(box.w,box.h,c,false,false,256);
                out.info=double(pi.side.h)/screen_h/(double(pi.base.main.h)/screen_h);
                c.page=Page::auction;Plan pa=plan(box.w,box.h,c,false,false,256);
                out.auction=pa.auction_n>0?double(pa.auction_dst[0].w)/pa.auction_src[0].w/(double(pa.base.main.h)/screen_h):0;
                return out;
            };
            const Shares ref=shares(1920,1080);
            CHECK(ref.judge>0.98 && ref.clan>0.4 && ref.info>0.3 && ref.auction>0.4);
            for(auto wh:{std::pair<int,int>{1280,720},{1616,909},{1920,1200},{1280,800},{2560,1440},{1024,768}}){
                const Shares s=shares(wh.first,wh.second);
                auto near=[](double a,double b){return std::abs(a-b)<=b*0.015;};
                CHECK(near(s.judge,ref.judge) && near(s.clan,ref.clan) && near(s.info,ref.info) && near(s.auction,ref.auction));
            }
        }
        CHECK(town.wide.w==0 && town.side.w>0 && town.base.main.x+town.base.main.w<=town.side.x);
        {   // The page ends above the game's controls moved to the right edge (battle Unit Info's UNIT MENU).
            UiLayout L;const int g[]={200,140,255,185,43, 0,150,60,185,-43};set_groups(L,g,2,342); // menu moved right; nameplate left
            const int top=moved_cards_top(before,&L,before.wide.x+before.wide.w*3/4,before.wide.x+before.wide.w);
            CHECK(top==before.wide.y+140*before.wide.h/screen_h);
            CHECK(moved_cards_top(before,&L,before.wide.x,before.wide.x+before.wide.w/4)==-1);      // the left-moved one does not count
            CHECK(moved_cards_top(before,nullptr,0,1280)==-1);
        }
        Plan covered=before;covered.cover={900,100,300,400};                                               // a panel over the field
        CHECK(to_stacked(covered,1000,200).x==-1 && !refused_point(covered,1000,200) && !edge_point(covered,1000,200,nullptr));
    }
    CHECK(plan(1920,1200,*t,false,false).mini==2);
    {   // v0.4 (owner): back from Unit Info (or any page inside the battle) the law panel does not show
        // again; after the battle has ended (no battle page for a while) the next battle shows it.
        const auto info=info_page();
        for(int i=0;i<40;++i)t->update(info.data());
        CHECK(t->page==Page::info && t->battle_open);
        for(int i=0;i<4;++i){t->update(page.data());CHECK(!t->battle_began);} // same battle: the player's J choice stays
        CHECK(t->page==Page::battle && t->law_auto==0);
        std::vector<uint32_t> map(256*192,0x204060);
        for(unsigned i=0;i<Tracker::battle_gap_frames+Tracker::hold_frames+2;++i){t->update(map.data());CHECK(!t->battle_began);}
        CHECK(t->page==Page::other && !t->battle_open);
        t->update(page.data(),turn.data());
        CHECK(t->law_auto>0 && t->battle_began); // the next battle: the viewer closes a card left open (J outside battles)
        t->update(page.data());CHECK(!t->battle_began);
        for(unsigned i=0;i<Tracker::law_frames;++i)t->update(page.data());
    }
    {   // v0.4.1 (owner): a battle that begins with deployment opens the Judge card only once deployment
        // ends (during it the card would cover the game's "Select units for the battle party." line).
        Tracker d;
        auto formation=blank();for(auto xy:{std::pair{20,6},std::pair{40,10},std::pair{60,8}})
            put(formation,xy.first,xy.second,0x142c34);
        d.update(page.data());CHECK(d.law_waiting && !d.law_auto);
        d.update(page.data(),formation.data());CHECK(d.deploy && !d.law_auto);
        for(int i=0;i<350;++i)d.update(page.data()); // privilege menu can stay open indefinitely
        CHECK(d.law_waiting && !d.law_auto);
        std::vector<uint32_t> wide(342*192);
        for(int y=0;y<192;++y)std::copy_n(turn.data()+y*256,256,wide.data()+y*342);
        d.update(page.data(),nullptr,wide.data(),342);
        CHECK(d.law_auto==Tracker::law_frames && !d.law_waiting);
        d.update(page.data(),turn.data());CHECK(d.law_auto==Tracker::law_frames-1);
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
        Tracker d;
        auto step=[&](BattlePhase ph,const std::vector<uint32_t>* lower,int n){d.phase=ph;for(int i=0;i<n;++i)d.update(page.data(),lower?lower->data():nullptr);};
        step(deploying,nullptr,30);CHECK(d.law_waiting && !d.law_auto);
        step(privilege,nullptr,30);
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
        d.memory={};
        step(dialogue,nullptr,200);
        CHECK(plan(1920,1080,d,false,false,342).law_tab.w==0);
        step(dialogue,&turn,5);CHECK(d.law_waiting && !d.law_auto); // the "h" readout alone no longer opens it
        step(commence,nullptr,1);CHECK(d.law_auto==Tracker::law_commence_frames && !d.law_waiting);
        step(commence,nullptr,249);CHECK(d.law_auto==Tracker::law_commence_frames-249);
        step(turns,&turn,1);CHECK(d.law_auto==0 && !d.law_waiting);       // first turn: the card slides away
        step(turns,&turn,300);step(commence,nullptr,5);CHECK(d.law_auto==0); // never again by itself in this battle
        CHECK(plan(1920,1080,d,false,false).law.w==0 && plan(1920,1080,d,false,true).law.w>0); // helm / J still opens it
        // A battle joined after its turns began (a loaded state): nothing opens by itself.
        Tracker late;late.phase=turns;for(int i=0;i<20;++i)late.update(page.data(),turn.data());
        CHECK(!late.law_waiting && !late.law_auto);
        // The banner ending without a turn flag (safety) also closes it.
        Tracker e;e.phase=commence;e.update(page.data());CHECK(e.law_auto>0);
        e.phase=dialogue;e.update(page.data());CHECK(e.law_auto==0);
        // Owner's Legion flash (Dec 8, Klesta): a battle page with the "h" readout during the story cutscene,
        // while the phase word is not a battle phase yet. With game memory that must not open the card, and the
        // card still opens at COMMENCE afterwards. Without game memory (SDL viewer) the v0.4.1 rule stays.
        Tracker c;c.phase_memory=true;
        auto cut=[&](BattlePhase ph,int n){c.phase=ph;for(int i=0;i<n;++i)c.update(page.data(),turn.data());};
        cut(battle_phase(0),14);CHECK(c.law_waiting && !c.law_auto);
        cut(dialogue,200);CHECK(c.law_waiting && !c.law_auto);
        c.phase=commence;c.update(page.data());CHECK(c.law_auto==Tracker::law_commence_frames && !c.law_waiting);
        Tracker s;s.phase=battle_phase(0);s.update(page.data());s.update(page.data(),turn.data());
        CHECK(s.law_auto==Tracker::law_frames);
    }
    {   // v0.4.3 memory pages (owner: "we must find a fix"): with the page from game memory no colour check decides.
        // A nearly black upper screen in a brownish fade passes the Auction House's dimmed-page check, so on colours
        // alone the Klesta camera cut slid the auction column in for the hold time; memory says "other" there.
        const auto dim=blank(0x100c08);
        CHECK(viewer_auction::page_dim(dim.data()));
        Tracker old;old.clan_side=true;old.update(dim.data(),dim.data());
        CHECK(old.page==Page::auction && old.slide==1);
        Tracker m;m.clan_side=true;m.memory={true,Page::other};
        for(int i=0;i<20;++i)m.update(dim.data(),dim.data());
        CHECK(m.page==Page::other && m.slide==0 && !m.battle_open);
        // Memory decides even when the colours say otherwise (a battle page drawn, memory says Unit Info) ...
        Tracker i;i.memory={true,Page::info};
        for(int k=0;k<3;++k)i.update(page.data(),turn.data());
        CHECK(i.page==Page::info && i.slide==3 && !i.battle_open);
        // ... and the colour checks are never consulted for pages the viewer does not lay out (clan_side off).
        Tracker sdl;sdl.memory={true,Page::clan};sdl.update(dim.data(),dim.data());
        CHECK(sdl.page==Page::other && !sdl.clan_open);
        Tracker c;c.clan_side=true;c.memory={true,Page::clan};c.update(dim.data(),dim.data());
        CHECK(c.page==Page::clan && c.clan_open && c.slide==1);
        c.memory={true,Page::other};c.update(dim.data(),dim.data());CHECK(!c.clan_open);
        // A battle from memory: begins once, keeps battle_open, and the strip is still read from the pixels.
        Tracker b;b.memory={true,Page::battle};
        b.update(page.data(),turn.data());CHECK(b.page==Page::battle && b.battle_began && b.battle_open);
        b.update(page.data(),turn.data());CHECK(!b.battle_began && b.queue.count>0);
        // Fitting Room exit (spare check fitopen 4485-4493): memory ends the page while the card is still shown, the
        // hold keeps it; when the card drops, the page ends at once (no empty side-slot frame on the black screen).
        const auto black=blank(0x000000);
        Tracker f;f.clan_side=true;f.memory={true,Page::info};
        for(int k=0;k<8;++k){f.update(black.data(),black.data());f.card_frame(true);}
        CHECK(f.page==Page::info && f.page_card && f.slide==viewer_hud::Tracker::slide_frames);
        f.memory={true,Page::other};
        f.update(black.data(),black.data());f.card_frame(true);  // card still shown: the hold covers a memory gap
        CHECK(f.page==Page::info && f.hold==viewer_hud::Tracker::hold_frames-1);
        f.update(black.data(),black.data());f.card_frame(false); // the card drops: the page ends this frame
        CHECK(f.page==Page::other && f.slide==0 && f.hold==0 && !f.page_card);
        f.update(black.data(),black.data());f.card_frame(false);CHECK(f.page==Page::other && f.slide==0);
        // A one-frame memory gap while the card stays: the page stays and slides on.
        Tracker g;g.clan_side=true;g.memory={true,Page::info};
        for(int k=0;k<3;++k){g.update(black.data(),black.data());g.card_frame(true);}
        g.memory={true,Page::other};g.update(black.data(),black.data());g.card_frame(true);
        g.memory={true,Page::info};g.update(black.data(),black.data());g.card_frame(true);
        CHECK(g.page==Page::info && g.hold==viewer_hud::Tracker::hold_frames);
        // A page without a card (party Unit Info side slot) keeps the hold as before.
        Tracker u;u.clan_side=true;u.memory={true,Page::info};
        for(int k=0;k<3;++k){u.update(black.data(),black.data());u.card_frame(false);}
        u.memory={true,Page::other};u.update(black.data(),black.data());u.card_frame(false);
        CHECK(u.page==Page::info && !u.page_card);
        for(unsigned k=0;k<viewer_hud::Tracker::hold_frames;++k){u.update(black.data(),black.data());u.card_frame(false);}
        CHECK(u.page==Page::other);
        // The card dropping while memory still says Unit Info changes nothing; without memory nothing changes either.
        Tracker v;v.clan_side=true;v.memory={true,Page::info};
        v.update(black.data(),black.data());v.card_frame(true);v.update(black.data(),black.data());v.card_frame(false);
        CHECK(v.page==Page::info);
        Tracker w;w.clan_side=true;w.memory={true,Page::info};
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
    // Info page: side panel beside the play view.
    auto in=std::make_unique<Tracker>();const auto info=info_page();
    for(int i=0;i<10;++i)in->update(info.data());
    p=plan(1280,800,*in,false,false);
    CHECK(p.side.w==512 && p.side.h==384 && p.base.main.x+p.base.main.w<=p.side.x);
    // I/R3 on an info page adds no second copy of the top screen.
    p=plan(1280,800,*in,true,false);CHECK(p.base.info.w==0 && p.side.w==512);
    // 16:9 window: panel at 1.5x, the pair centred, play view larger than the panel.
    p=plan(1280,720,*in,false,false);
    CHECK(p.side.w==384 && p.side.h==288 && p.base.main.w>p.side.w*2 && p.base.main.x>0 &&
          p.base.main.x+p.base.main.w<=p.side.x && p.side.x+p.side.w<=1280);
    // Outside battles I/R3 opens the top screen beside the play view, not over it.
    p=plan(1280,720,*none,true,false);
    CHECK(p.base.info.w==0 && p.side.w==384 && p.base.main.x+p.base.main.w<=p.side.x && inside(p.side,1280,720));
    // In battle it stays the pop-up over the battlefield.
    auto bt=std::make_unique<Tracker>();const auto bp=battle_page();for(int i=0;i<3;++i)bt->update(bp.data());
    p=plan(1280,800,*bt,true,false);CHECK(p.base.info.w>0 && p.side.w==0);
}

// Widescreen menus: the Clan Menu (parchment lower screen + clan upper page)
// slides the clan page in beside the play view, only when enabled (wide mode).
static void check_clan_menu(){
    auto upper=blank(0x203040),lower=blank(0x203040);
    put(upper,123,42,0xc3d392);put(upper,226,21,0xd3c379);put(upper,62,21,0x189279);put(upper,164,0,0x283830);
    put(lower,124,0,0xe7ae5d);put(lower,208,0,0x9e6d34);put(lower,145,20,0xd7964d);put(lower,187,21,0xc7863c);put(lower,254,36,0x6d3c14);
    CHECK(clan_menu(upper.data(),lower.data()));
    CHECK(!clan_menu(upper.data(),blank(0x203040).data()));   // area/world map: same upper page, other lower screen
    CHECK(!clan_menu(blank(0x203040).data(),lower.data()));
    CHECK(classify(upper.data())==Page::other);                // the upper page alone is not a page of its own
    auto off=std::make_unique<Tracker>();                      // standard layout: unchanged
    for(int i=0;i<10;++i)off->update(upper.data(),lower.data());
    CHECK(off->page==Page::other && off->slide==0);
    auto on=std::make_unique<Tracker>();on->clan_side=true;
    for(int i=0;i<10;++i)on->update(upper.data(),lower.data());
    CHECK(on->page==Page::clan && on->slide==Tracker::slide_frames);
    Plan p=plan(1280,720,*on,false,false,342);
    // v0.4: the clan page as a full-height column of its two blocks (the game's own art), beside the play screen.
    CHECK(p.wide.w==0 && p.side.h==720-2*(720/50) && p.base.main.x+p.base.main.w<=p.side.x && p.side.x+p.side.w<=1280 && p.base.main.h>=700); // 944x708 at 1280x720 (the column is 294 px)
    CHECK(p.clan_dst[0].w==p.side.w && p.clan_dst[0].y==p.side.y && p.clan_dst[1].y==p.clan_dst[0].y+p.clan_dst[0].h &&
          p.clan_dst[2].y==p.clan_dst[1].y+p.clan_dst[1].h && p.clan_dst[2].y+p.clan_dst[2].h==p.side.y+p.side.h &&
          p.clan_src[0].w==150 && p.clan_src[2].x==150);
    // v0.4.1 (option B): the date strip (x 0-240, the whole "…until next auction" line) spans the column at
    // 150/240 of the column's scale, a fixed share of the shared scale at every window size.
    CHECK(p.clan_src[1].w==240 && p.clan_dst[1].w==p.side.w && p.clan_dst[1].x==p.side.x);
    {   const double block=double(p.clan_dst[0].w)/p.clan_src[0].w,date=double(p.clan_dst[1].w)/p.clan_src[1].w;
        CHECK(std::abs(date/block-150.0/240.0)<0.01 && std::abs(double(p.clan_dst[1].h)/p.clan_src[1].h-date)<0.1); }
    CHECK(std::abs(p.side.w-p.side.h*150.0*240/(335.0*240+17*150))<=1.0);
    // Other info pages keep the whole upper screen beside the play view.
    {Plan q=plan(1280,720,*std::make_unique<Tracker>(),true,false);CHECK(q.clan_dst[0].w==0 && q.side.w==384);}
    CHECK(!shows_wide(*on,false,342));
    // v0.4 next: a sub-page (Quest List, Loot, Laws...) covers the parchment but keeps the clan page
    // above: the clan layout stays, however long the sub-page is open.
    const auto sub=blank(0xc35d41);
    for(int i=0;i<200;++i)on->update(upper.data(),sub.data());
    CHECK(on->page==Page::clan && on->slide==Tracker::slide_frames && on->clan_open);
    for(int i=0;i<3;++i)on->update(upper.data(),lower.data());                 // back to the Clan Menu
    CHECK(on->page==Page::clan);
    // Leaving the menu: the lower screen fades to black; after the hold the page drops and the panel goes,
    // and the main menu over the map (the same upper page) stays without it.
    const auto black=blank(0x000000),map=blank(0x203040);
    on->update(upper.data(),black.data());CHECK(!on->clan_open);
    for(int i=0;i<=static_cast<int>(Tracker::hold_frames);++i)on->update(upper.data(),map.data());
    CHECK(on->page==Page::other && on->slide==0);
    for(int i=0;i<50;++i)on->update(upper.data(),map.data());
    CHECK(on->page==Page::other);
    // The same upper page over the map without the Clan Menu first: never the clan layout.
    auto fresh=std::make_unique<Tracker>();fresh->clan_side=true;
    for(int i=0;i<20;++i)fresh->update(upper.data(),sub.data());
    CHECK(fresh->page==Page::other);
    CHECK(faded_out(black.data()) && !faded_out(map.data()));
}

static void check_bazaar(){
    auto upper=blank(0x203040);
    const int pts[][3]={{17,0,0x08718a},{251,0,0x08828a},{0,13,0x08828a},{150,19,0x08718a},{255,26,0x08828a},
                        {19,110,0x089a8a},{173,110,0x08828a},{60,185,0x281828},{120,190,0xb24941},{250,185,0xb24941}};
    for(const auto& q:pts)put(upper,q[0],q[1],static_cast<uint32_t>(q[2]));
    CHECK(bazaar_page(upper.data()));
    auto most=upper;put(most,60,185,0x08828a);CHECK(!bazaar_page(most.data()));   // teal alone is not enough
    CHECK(classify(upper.data())==Page::other);
    const auto shop=blank(0x302018);
    auto off=std::make_unique<Tracker>();                      // standard layout: unchanged
    for(int i=0;i<10;++i)off->update(upper.data(),shop.data());
    CHECK(off->page==Page::other && off->slide==0);
    auto on=std::make_unique<Tracker>();on->clan_side=true;
    for(int i=0;i<10;++i)on->update(upper.data(),shop.data());
    CHECK(on->page==Page::bazaar && on->slide==Tracker::slide_frames);
    Plan p=plan(1280,720,*on,false,false,342);
    CHECK(p.side.w==384 && p.side.h==288 && p.wide.w==0 && p.base.main.x+p.base.main.w<=p.side.x && p.side.x+p.side.w<=1280);
    CHECK(!shows_wide(*on,false,342));
    CHECK(context_hint(*on)!=nullptr);
    const auto room=blank(0x203040);                            // back to the shop counter
    for(int i=0;i<=static_cast<int>(Tracker::hold_frames);++i)on->update(room.data(),shop.data());
    CHECK(on->page==Page::other && on->slide==0);
}

static void check_auction(){
    auto upper=blank(0x203040);
    const int pts[][3]={{9,0,0x594979},{80,0,0x924959},{160,0,0xb26971},{246,0,0x594979},{44,5,0xb26971},{100,20,0x924959},
                        {182,18,0x924959},{1,60,0x924959},{100,44,0x924959},{1,150,0x924959},{254,150,0x924959}};
    for(const auto& q:pts)put(upper,q[0],q[1],static_cast<uint32_t>(q[2]));
    CHECK(auction_page(upper.data()) && !bazaar_page(upper.data()));
    // v0.4.0: the Areas page's selection arrow (x 0..10, row 2 selected: 0xeb8a00 at 3,100) keeps the page.
    {auto arrow=upper;for(int y=88;y<=104;++y)for(int x=2;x<=9;++x)put(arrow,x,y,0xeb8a00);CHECK(auction_page(arrow.data()));}
    auto most=upper;put(most,254,150,0x203040);CHECK(!auction_page(most.data()));
    const auto room=blank(0x302018);
    auto off=std::make_unique<Tracker>();
    for(int i=0;i<10;++i)off->update(upper.data(),room.data());
    CHECK(off->page==Page::other && off->slide==0);                // standard layout: unchanged
    auto on=std::make_unique<Tracker>();on->clan_side=true;
    for(int i=0;i<10;++i)on->update(upper.data(),room.data());
    CHECK(on->page==Page::auction && on->slide==Tracker::slide_frames);
    Plan p=plan(1280,720,*on,false,false,342);
    // v0.4.0: the play view at full height (960x720) and the page as a 2x column (this test page
    // has no area bands: one row, viewer_auction::column(1)).
    CHECK(on->auction_rows==1 && p.base.main.w==960 && p.base.main.h==720 && p.auction_n==8);
    CHECK(p.side.w==288 && p.side.y==0 && p.side.h==720 && p.wide.w==0 && !shows_wide(*on,false,342)); // full height (owner)
    CHECK(p.auction_dst[7].y+p.auction_dst[7].h==720);                 // the page's bottom border at the bottom
    CHECK(p.auction_dst[0].x>=p.side.x && p.auction_dst[0].w==288);
    for(int i=0;i<=static_cast<int>(Tracker::hold_frames);++i)on->update(room.data(),room.data());
    CHECK(on->page==Page::other && on->slide==0);
}

static void check_touch(){
    auto t=std::make_unique<Tracker>();const auto page=battle_page();for(int i=0;i<3;++i)t->update(page.data());
    const Plan p=plan(1280,800,*t,false,true);
    CHECK(to_stacked(p,p.queue_area.x+2,p.queue_area.y+2).x==-1);  // queue is not a touch area
    CHECK(to_stacked(p,p.helm.x+2,p.helm.y+2).x==-1);              // helm plate is a HUD button
    CHECK(to_stacked(p,p.law.x+2,p.law.y+2).x==-1);                // law panel
    const viewer_layout::Point q=to_stacked(p,640,500);CHECK(q.x>=0 && q.y>=192); // battlefield still works
}

static void check_weakness_chips(){
    // Lower screen with the hit preview; upper screen with a Weak icon and an Absorb icon.
    auto lower=blank(0x203040);
    put(lower,110,120,0xe7a645);put(lower,116,120,0x343434);put(lower,140,120,0x343434);put(lower,164,120,0xd7ef45);
    CHECK(hit_preview(lower.data()) && !hit_preview(blank().data()));
    auto upper=battle_page();
    block(upper,8,68,240,30,0xc3a271);               // the box
    block(upper,62,73,8,8,0x30a040);                 // Weak icon
    block(upper,174,87,8,8,0xe08020);                // Absorb icon
    CHECK(weak_box(upper.data()));
    CHECK(field_crop(upper.data(),weak_fields[0]).w>0 && field_crop(upper.data(),weak_fields[1]).w==0);
    CHECK(field_crop(upper.data(),weak_fields[2]).w==0 && field_crop(upper.data(),weak_fields[3]).w>0);
    auto t=std::make_unique<Tracker>();for(int i=0;i<3;++i)t->update(upper.data(),lower.data());
    CHECK(t->preview);
    const Plan p=plan(1280,800,*t,false,false);
    const Rect& m=p.base.main;
    int shown=0;
    for(size_t i=0;i<4;++i)if(p.chip_dst[i].w>0){
        ++shown;
        CHECK(inside(p.chip_dst[i],1280,800) && p.chip_dst[i].x>=m.x+ds_to_px(p,170));       // right of the damage number
        CHECK(p.chip_dst[i].y+p.chip_dst[i].h<=m.y+ds_to_px(p,138));                         // above the nameplates
    }
    CHECK(shown==2);
    // No preview on the lower screen: no chips.
    auto n=std::make_unique<Tracker>();const auto plain=blank(0x203040);for(int i=0;i<3;++i)n->update(upper.data(),plain.data());
    CHECK(!n->preview && plan(1280,800,*n,false,false).chip_dst[0].w==0);

    // v0.4.3 (audit #37): in a 16:9 window the edge mover moves the preview with the attacker's
    // nameplate (-43 DS px on a 342-wide frame), so the 256-wide lower screen no longer has it at
    // its DS place. The tracker finds it in the widened frame and the chips follow it.
    CHECK(!hit_preview_shift(plain.data()).has_value() && hit_preview_shift(lower.data())==0);
    for(const int dx:{-43,43,44}){
        std::vector<uint32_t> wide(342*192,0x203040);
        auto wput=[&](int x,int y,uint32_t c){wide[static_cast<size_t>(y)*342+x]=c;};
        const int o=43+dx;
        wput(o+110,120,0xe7a645);wput(o+116,120,0x343434);wput(o+140,120,0x343434);wput(o+164,120,0xd7ef45);
        CHECK(hit_preview_shift(plain.data(),wide.data(),342)==dx);
        CHECK(!hit_preview_shift(plain.data(),wide.data(),256).has_value()); // no widened frame: DS place only
        auto w=std::make_unique<Tracker>();for(int i=0;i<3;++i)w->update(upper.data(),plain.data(),wide.data(),342);
        CHECK(w->preview && w->preview_dx==dx);
        const Plan q=plan(1280,720,*w,false,false,342);
        const Rect& mm=q.base.main;
        int moved=0;
        for(size_t i=0;i<4;++i)if(q.chip_dst[i].w>0){
            ++moved;
            CHECK(inside(q.chip_dst[i],1280,720) && q.chip_dst[i].x+q.chip_dst[i].w<=mm.x+mm.w);
            if(dx<0)CHECK(q.chip_dst[i].x>=mm.x+ds_to_px(q,170+dx) && q.chip_dst[i].x<mm.x+ds_to_px(q,176)); // beside the moved damage number
            CHECK(q.chip_dst[i].y+q.chip_dst[i].h<=mm.y+ds_to_px(q,138));
        }
        CHECK(moved==2);
        // Leaving the battle page clears the shift with the chips.
        const auto other=blank(0x102030);for(unsigned i=0;i<=Tracker::hold_frames;++i)w->update(other.data(),plain.data());
        CHECK(!w->preview && w->preview_dx==0 && w->chips[0].w==0);
    }
    // The old behaviour stays: a preview at its DS place on the lower screen has no shift.
    auto d=std::make_unique<Tracker>();for(int i=0;i<3;++i)d->update(upper.data(),lower.data(),nullptr,342);
    CHECK(d->preview && d->preview_dx==0);
}

static void check_widescreen(){
    auto t=std::make_unique<Tracker>();const auto page=battle_page();for(int i=0;i<3;++i)t->update(page.data());
    const Plan p=plan(1280,720,*t,false,false,342);
    CHECK(p.wide.x==0 && p.wide.w==1280 && p.wide.h>=718);       // 342x192 fills a 16:9 window
    CHECK(p.base.main.x==160 && p.base.main.w==958 && p.base.main.h==p.wide.h); // the guest's 256 px in the middle
    CHECK(p.anchor==p.wide && p.queue_area.x==0);                // queue anchored to the wide left edge
    CHECK(p.helm.x+p.helm.w>1280-ds_to_px(p,40) && p.helm.x+p.helm.w<=1280);
    // Pass 5: the helm stays clear of Back (settled at DS x 223, moved 43 px right: wide x 309).
    CHECK(p.helm.x+p.helm.w+ds_to_px(p,2)<=p.wide.x+309*p.wide.w/342);
    CHECK(to_stacked(p,40,400).x==-1);                           // side strips are not the touch screen
    const viewer_layout::Point q=to_stacked(p,160,ds_to_px(p,100));CHECK(q.x==0 && q.y>=192);
    // ws6: a wide frame from the runtime (battle scene, story intro included) is
    // shown on any page; outside a battle I/R3 still opens the top screen beside
    // a 4:3 play view; without a wide frame nothing is wide.
    auto none=std::make_unique<Tracker>();
    CHECK(plan(1280,720,*none,false,false,342).wide.w==1280);
    CHECK(plan(1280,720,*none,true,false,342).wide.w==0 && plan(1280,720,*none,true,false,342).side.w>0);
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
    auto t=std::make_unique<Tracker>();const auto page=battle_page();for(int i=0;i<3;++i)t->update(page.data());
    const Plan p=plan(1280,720,*t,false,false,342);
    const int px=p.wide.x+static_cast<int>(static_cast<int64_t>(43+220+43)*p.wide.w/342),py=p.wide.y+p.wide.h*130/192;
    const viewer_layout::Point q=to_stacked(p,px,py,&L);CHECK(q.x>=219 && q.x<=221 && q.y>=192+129 && q.y<=192+131);
    UiLayout none;set_groups(none,nullptr,0,256);CHECK(!none.valid);
}

// v0.4 (owner backlog 2e): intro fight, the white mage's dialogue at the top left
// (moved left with its portrait): the turn queue is not drawn over it; the height
// readout alone keeps it; it returns when the box goes.
static void check_queue_under_dialogue(){
    auto t=std::make_unique<Tracker>();const auto page=battle_page();for(int i=0;i<3;++i)t->update(page.data());
    const int readout[]={0,0,40,12,-43};UiLayout R;set_groups(R,readout,1,342);
    CHECK(plan(1280,720,*t,false,false,342,&R).queue);
    // box and portrait reach row ~125 (window, 21500)
    const int talk[]={0,0,40,12,-43, 0,4,160,126,-43};UiLayout D;set_groups(D,talk,2,342);
    CHECK(!plan(1280,720,*t,false,false,342,&D).queue);
    const int low[]={0,0,40,12,-43, 0,120,160,170,-43};UiLayout B;set_groups(B,low,2,342); // a box low on the screen
    CHECK(plan(1280,720,*t,false,false,342,&B).queue);
    CHECK(plan(1280,720,*t,false,false,342,nullptr).queue);
    const int unit[]={0,0,40,12,-43, 0,20,125,191,-43};UiLayout U;set_groups(U,unit,2,342); // portrait (ears) + nameplate
    CHECK(plan(1280,720,*t,false,false,342,&U).queue);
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
}
static void check_targeting(){
    auto t=std::make_unique<Tracker>();const auto page=battle_page();for(int i=0;i<3;++i)t->update(page.data());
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
    check_classify();check_snapshot();check_plan();check_clan_menu();check_bazaar();check_auction();check_touch();check_weakness_chips();check_widescreen();check_ui_groups();check_queue_under_dialogue();check_scene_group();check_targeting();
    std::puts("dev_window_hud: pages, queue snapshot/freeze, layout, law panel and touch PASS");
    return 0;
}
