// Authored pixels and geometry only; no captures, devices or game data.
#include "dev_window_hud.hpp"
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
    auto t=std::make_unique<Tracker>();const auto page=battle_page();for(int i=0;i<3;++i)t->update(page.data());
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
    CHECK(plan(1920,1200,*t,false,false).mini==2);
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
    CHECK(p.side.w==384 && p.side.h==288 && p.wide.w==0 && p.base.main.x+p.base.main.w<=p.side.x && p.side.x+p.side.w<=1280);
    CHECK(!shows_wide(*on,false,342));
    // Leaving the menu: after the hold the page drops and the panel goes.
    const auto map=blank(0x203040);
    for(int i=0;i<=static_cast<int>(Tracker::hold_frames);++i)on->update(upper.data(),map.data());
    CHECK(on->page==Page::other && on->slide==0);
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
    CHECK(ui_touch_x(L,10,170)==-1);           // nameplate moved 43 px left: display only (pass 5), not a touch
    CHECK(ui_touch_x(L,43+60,100)==60);        // above it: plain battlefield
    CHECK(ui_touch_x(L,43+100,170)==100);      // its old place (battlefield now) reaches the game: the portrait is no control
    CHECK(ui_touch_x(L,10,100)==-1);           // side strip
    // Through the window plan: a click on the moved Commands reaches the game.
    auto t=std::make_unique<Tracker>();const auto page=battle_page();for(int i=0;i<3;++i)t->update(page.data());
    const Plan p=plan(1280,720,*t,false,false,342);
    const int px=p.wide.x+static_cast<int>(static_cast<int64_t>(43+220+43)*p.wide.w/342),py=p.wide.y+p.wide.h*130/192;
    const viewer_layout::Point q=to_stacked(p,px,py,&L);CHECK(q.x>=219 && q.x<=221 && q.y>=192+129 && q.y<=192+131);
    UiLayout none;set_groups(none,nullptr,0,256);CHECK(!none.valid);
}

// Pass 5: mouse targeting in the widened battle, windowed and full screen.
// Every DS column of the guest's screen, clicked at the middle of where the
// viewer draws it (StretchDIBits: wide column k covers [k*W/wide_w,(k+1)*W/wide_w)),
// reaches the game as that column; strips and old HUD places are refused.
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
            CHECK(q.x==x && q.y==192+y);                  // exact column and row, centre to both edges
            CHECK(!refused_point(p,px,py,&L));
        }
        for(int k:{0,20,42, 299,320,341})for(int y:{60,100}){ // side strips: no DS coordinate exists (the moved nameplate is lower)
            CHECK(to_stacked(p,col(k),row(y),&L).x==-1);
            CHECK(refused_point(p,col(k),row(y),&L) || p.queue_area.contains(col(k),row(y)));
        }
        CHECK(refused_point(p,col(30),row(170),&L));   // the moved nameplate (display only) is not a touch area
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
    CHECK(refused_point(p,110,371,&L) && to_stacked(p,110,371,&L).x==-1);
    const viewer_layout::Point luso=to_stacked(p,580,448,&L);CHECK(luso.x==111 && luso.y==192+119);
    // 961-27 / t5w3: in Attack the nameplate group with the portrait spans DS 0..125 x 95..191
    // (bounding box). Luso's body at DS (113,98) is inside that box but is battlefield.
    {
        const int attack[]={0,95,125,191,-43};UiLayout A;set_groups(A,attack,1,342);
        CHECK(to_stacked(p,585,369,&A).x==113 && !refused_point(p,585,369,&A));
        CHECK(refused_point(p,100,600,&A));          // the moved portrait itself (over the strip) is refused
    }
    // Not wide: nothing is refused (the 4:3 battle keeps its old behaviour).
    CHECK(!refused_point(plan(1280,720,*t,false,false,256),20,300,&L));
}

int main(){
    check_classify();check_snapshot();check_plan();check_clan_menu();check_bazaar();check_touch();check_weakness_chips();check_widescreen();check_ui_groups();check_targeting();
    std::puts("dev_window_hud: pages, queue snapshot/freeze, layout, law panel and touch PASS");
    return 0;
}
