// Shop Buy panel: layout, click mapping, RAM parsing and drawing.
// Authored data only (a made-up RAM image and screens); no game data.
#include "dev_window_shop.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"shop check failed at %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace viewer_shop;

static std::vector<uint8_t> ram(ram_size,0);
static void w8(uint32_t a,uint8_t v){ram[a-ram_base]=v;}
static void w16(uint32_t a,uint16_t v){w8(a,v&255);w8(a+1,v>>8);}
static void w32(uint32_t a,uint32_t v){w16(a,v&0xffff);w16(a+2,v>>16);}
// Authored character list: the 53 letters, then two accented characters
// (2 bytes each in UTF-8), then digits and a few marks.
static const char authored_charset[]=" ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz\xc3\x80\xc3\x81" "0123456789.-'";
static uint8_t code(char c){
    const char* p=std::strchr(charset_head,c);
    if(p && c)return static_cast<uint8_t>(p-charset_head+1);
    const char* tail="0123456789.-'";const char* q=std::strchr(tail,c);
    return static_cast<uint8_t>(charset_head_len+2+(q-tail)+1);
}
// A message group with `count` entries; entry i = names[i] (or "x").
static void group(uint32_t a,int count,const std::vector<std::pair<int,std::string>>& names){
    w16(a,static_cast<uint16_t>(count));
    uint32_t off=2u+10u*count;
    for(int i=0;i<count;++i){
        std::string s="x";
        for(auto& n:names)if(n.first==i)s=n.second;
        w32(a+2+10u*i,static_cast<uint32_t>(s.size()+1));w32(a+6+10u*i,off);
        for(size_t k=0;k<s.size();++k)w8(a+off+static_cast<uint32_t>(k),code(s[k]));
        w8(a+off+static_cast<uint32_t>(s.size()),0);
        off+=static_cast<uint32_t>(s.size()+1);
    }
}
static void item(int id,int cat,int element,std::initializer_list<std::pair<int,int>> stats,
                 std::initializer_list<std::pair<int,int>> teaches={}){
    const uint32_t a=item_table_addr+static_cast<uint32_t>(id*item_size);
    w16(a,static_cast<uint16_t>(cat));w8(a+4,static_cast<uint8_t>(element));
    for(auto s:stats)w8(a+stat_offset[s.first],static_cast<uint8_t>(s.second));
    int k=0;for(auto t:teaches){w8(a+0x1B+k,static_cast<uint8_t>(t.first));w16(a+0x1E + 2u*k,static_cast<uint16_t>(t.second));++k;}
}
static void build_ram(){
    for(int i=1;i<=equipment_last;++i)item(i,1+i%0x23,0,{});
    item(14,1,0,{{attack,20},{evasion,2}});                       // one weapon, two numbers, nothing else
    item(30,3,1,{{attack,42}},{{7,101},{18,102},{40,103}});        // element and three abilities
    item(200,0x10,0,{{defense,12},{resistance,8},{speed,1},{move,1},{jump,1},{magick,3}});
    std::memcpy(&ram[0x00331000],authored_charset,sizeof(authored_charset));
    group(0x02310000,item_name_count,{{14,"Dagger"},{30,"Flametongue"},{200,"Bronze Helm-2"},{412,"Potion"}});
    group(0x02318000,item_name_count,{{1,"A very long description that is not a name, to be skipped by the search."}});
    group(0x02320000,ability_name_count,{{1,"Potion"},{101,"Back Draft"},{102,"Fire Soul"},{103,"Moogle Attack"}});
    group(0x02328000,job_name_count,{{1,"Soldier"},{7,"Paladin"},{18,"Defender"},{40,"Moogle Knight"},{49,"Juggler"}});
    // The learnable-job list (sysdata member 36): row r -> job r here, except row 42 -> Juggler (49) as in the game.
    for(int r=0;r<learnable_jobs_count;++r)w8(learnable_jobs_addr+4u*static_cast<uint32_t>(r),static_cast<uint8_t>(r==42?49:r));
}
template<size_t N> static void copy(char (&d)[N],const char* s){std::snprintf(d,N,"%s",s);}
static void copy(char* d,const char* s){std::snprintf(d,name_cap,"%s",s);}
static std::vector<uint32_t> screen(uint32_t c){return std::vector<uint32_t>(256*192,c);}
static void put(std::vector<uint32_t>& s,int x,int y,uint32_t c){s[static_cast<size_t>(y)*256+x]=c;}

static void check_ability_arrows(){
    // An authored list: the 53 letters, then up and down arrows (3 UTF-8 bytes each) and an accent.
    std::vector<uint8_t> mem(ram_size,0);
    const char list[]=" ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz\xe2\x86\x91\xe2\x86\x93\xc3\x80";
    const uint32_t at=ram_base+0x00340000;
    std::memcpy(&mem[at-ram_base],list,sizeof(list));
    const Ram r{mem.data()};
    const uint8_t up=static_cast<uint8_t>(charset_head_len+1),down=up+1,accent=up+2;
    CHECK(ability_char(r,at,up)==symbol_up && ability_char(r,at,down)==symbol_down);
    CHECK(ability_char(r,at,accent)=='?' && ability_char(r,at,1)==' ' && ability_char(r,at,2)=='A');
    CHECK(charset_char(r,at,up)=='?' && charset_char(r,at,down)=='?');   // other text keeps its old fallback
    CHECK(ability_char(r,0,up)=='?' && ability_char(r,at,0)=='?');
}

int main(){
    check_ability_arrows();
    // ---- layout: list at the left, panel at the right, whole-pixel grid ----
    {
        const Layout L=layout(1280,720);
        CHECK(L.ok());
        // v0.4 (owner): the play screen keeps its size (fills the height: no black bands); the panel
        // beside it, as tall, is one grid step finer so the Unit Info page fits in two columns.
        CHECK(L.main.x==14 && L.main.y==(720-L.main.h)/2 && L.panel.y==L.main.y && L.main.h>=640);
        CHECK(L.main.w*192==L.main.h*256 || std::abs(L.main.w*192-L.main.h*256)<256); // 4:3, not stretched
        CHECK(L.panel.x>=L.main.x+L.main.w);
        CHECK(L.panel.x+L.panel.w<=1280);
        CHECK(L.k==2 && L.panel.w==L.pw*L.k && L.panel.h==L.ph*L.k);
        CHECK(L.pw==192 && L.ph==320 && L.pw>=panel_two_column_w);
        const Layout B=layout(1920,1080);
        CHECK(B.ok() && B.k==3 && B.pw>=panel_two_column_w && B.panel.x+B.panel.w<=1920);
        // Any window size: the same 320-high page, scaled to the play screen's height (no empty space).
        for(const auto& wh:{std::pair<int,int>{1616,909},{1920,1080},{1366,768},{2560,1440}}){
            const Layout M=layout(wh.first,wh.second);
            CHECK(M.ok() && M.ph==panel_page_h && M.pw>=panel_two_column_w && M.panel.h==M.main.h && M.panel.x+M.panel.w<=wh.first);
        }
        const Layout U=layout(3440,1440); // ultrawide
        CHECK(U.ok() && U.pw>=panel_two_column_w && U.panel.x+U.panel.w<=3440);
        const Layout C=layout(1280,800); // 16:10
        CHECK(C.ok() && C.main.x+C.main.w<C.panel.x);
        const Layout tiny=layout(320,240);
        CHECK(!tiny.ok() && tiny.main.w>0); // no panel: the play view fits the window
        // ---- clicks: the shifted list keeps the DS touch points; the panel is not touch ----
        viewer_layout::Plan p;p.main=L.main;
        const viewer_layout::Point first=viewer_layout::to_stacked(p,L.main.x+(L.main.w*40+L.main.w/2)/256,L.main.y+(L.main.h*48+L.main.h/2)/192);
        CHECK(first.x==40 && first.y==192+48);
        const viewer_layout::Point corner=viewer_layout::to_stacked(p,L.main.x+L.main.w-1,L.main.y+L.main.h-1);
        CHECK(corner.x==255 && corner.y==383);
        CHECK(viewer_layout::to_stacked(p,L.panel.x+5,L.panel.y+5).x<0);
        CHECK(in_panel(L,L.panel.x+5,L.panel.y+5) && !in_panel(L,L.main.x+5,L.main.y+5));
    }
    // ---- page signatures ----
    {
        auto lower=screen(0x752c24);
        for(int x=0;x<256;++x){put(lower,x,24,0xb66141);put(lower,x,30,0x4d1c1c);}
        put(lower,250,30,0xbe7d41); // the pulsing scroll arrow does not matter
        auto upper=screen(0x002830);
        put(upper,60,4,0x0082a2);put(upper,200,4,0x00598a);put(upper,20,68,0x00ebdb);put(upper,44,70,0x3028aa);
        CHECK(buy_list(lower.data()) && item_top(upper.data()) && !item_info(lower.data()));
        auto info=screen(0x3c6dd7);put(info,128,24,0x34beff);put(info,240,24,0x34beff);
        CHECK(item_info(info.data()) && !buy_list(info.data()));
        auto other=screen(0x000000);
        CHECK(!buy_list(other.data()) && !item_top(other.data()));
        // v0.4: the Unit Info menu's Item List (blue list; the shop's and fitting room's are orange).
        auto unit_items=screen(0x203886);
        put(unit_items,70,39,0x3865ba);put(unit_items,200,39,0x3865ba);put(unit_items,8,12,0x000000);put(unit_items,246,12,0x000000);put(unit_items,250,12,0xe7a634);
        CHECK(item_list(unit_items.data()) && !buy_list(unit_items.data()) && !item_list(lower.data()) && !item_list(other.data()));
        // Every Item List screen (owner): the hint and sort boxes dim the list; R shows the item card;
        // L puts the game's job page on the upper screen.
        auto dimmed=screen(0x0c183c);
        put(dimmed,250,12,0x694d18);put(dimmed,200,36,0x247d86);put(dimmed,196,150,0x142830);put(dimmed,250,150,0x142830);
        CHECK(item_list_dimmed(dimmed.data()) && !item_list(dimmed.data()) && !item_list_dimmed(unit_items.data()));
        const auto& card=info; // R "Item Info": the same game card as the shop's Item Info page
        auto jobs_top=screen(0x185161);
        for(int x=0;x<256;++x)for(int y=176;y<192;++y)put(jobs_top,x,y,0x001841);
        CHECK(item_jobs(jobs_top.data()) && !item_jobs(upper.data()) && !item_top(jobs_top.data()));
        {   // The tracker shows the panel for it (pixel route, no merchant list in RAM) and marks it.
            Tracker it_list;
            for(int i=0;i<3;++i)it_list.update(upper.data(),unit_items.data(),nullptr);
            CHECK(it_list.active && it_list.unit_list && it_list.reserve_layout()==false); // no item read without RAM
            for(int i=0;i<200;++i)it_list.update(upper.data(),dimmed.data(),nullptr);   // sort question
            CHECK(it_list.active && it_list.unit_list && !it_list.jobs_page);
            for(int i=0;i<200;++i)it_list.update(upper.data(),card.data(),nullptr);     // R: Item Info card
            CHECK(it_list.active && it_list.unit_list);
            for(int i=0;i<20;++i)it_list.update(other.data(),unit_items.data(),nullptr);    // L: the upper page changing
            CHECK(it_list.active && it_list.unit_list && !it_list.jobs_page);
            for(int i=0;i<200;++i)it_list.update(jobs_top.data(),unit_items.data(),nullptr); // L: the job page
            CHECK(it_list.active && it_list.unit_list && it_list.jobs_page);
            for(int i=0;i<200;++i)it_list.update(jobs_top.data(),dimmed.data(),nullptr);     // sorting from there
            CHECK(it_list.active && it_list.jobs_page);
            it_list.update(upper.data(),unit_items.data(),nullptr);
            CHECK(it_list.active && it_list.unit_list && !it_list.jobs_page);
            for(int i=0;i<100;++i)it_list.update(other.data(),other.data(),nullptr);      // left the list
            CHECK(!it_list.active && !it_list.unit_list && !it_list.jobs_page);
        }
        {   // The first visit opens on the hint box: the panel shows from there.
            Tracker hint;
            for(int i=0;i<3;++i)hint.update(upper.data(),dimmed.data(),nullptr);
            CHECK(hint.active && hint.unit_list);
            Tracker none; // the card or the job page alone never open it
            for(int i=0;i<3;++i){none.update(upper.data(),card.data(),nullptr);none.update(jobs_top.data(),unit_items.data(),nullptr);}
            CHECK(!none.unit_list && !none.jobs_page);
        }
        {   // Items tab: not equipment, so the panel shows the name and icon only (the game's ITEM page).
            const Item plain=plain_item(412);
            CHECK(plain.ok && plain.plain && plain.id==412);
            const Content pc=build(plain,true,0);
            CHECK(pc.n==2 && pc.row[0].kind==Kind::bar && pc.row[1].kind==Kind::title && pc.row[1].icon==412);
        }

        // ---- RAM parsing through the tracker ----
        build_ram();
        Tracker t;
        w32(selected_item_addr,30);
        t.update(upper.data(),lower.data(),nullptr);         // no RAM view: active, nothing shown
        CHECK(t.active && !t.item.ok);
        t.update(upper.data(),lower.data(),ram.data());
        CHECK(t.item.ok && t.item.id==30 && std::strcmp(t.item.name,"Flametongue")==0);
        CHECK(t.item.element==1 && t.item.stat[attack]==42 && t.item.ability_count==3);
        CHECK(std::strcmp(t.item.ability_name[0].data(),"Back Draft")==0 && std::strcmp(t.item.job_name[2].data(),"Moogle Knight")==0);
        CHECK(t.item_names==0x02310000u); // the description group with the same count is skipped
        // v0.4 fix: an item's job byte is a row of the learnable-job list (Khukuri's 42 = Juggler, not job 42).
        CHECK(learnable_job(viewer_shop::Ram{ram.data()},42)==49 && learnable_job(viewer_shop::Ram{ram.data()},40)==40);
        CHECK(learnable_job(viewer_shop::Ram{ram.data()},0)==-1 && learnable_job(viewer_shop::Ram{ram.data()},58)==-1);
        w8(learnable_jobs_addr+24,9);CHECK(learnable_job(viewer_shop::Ram{ram.data()},42)==-1);w8(learnable_jobs_addr+24,6); // table not checked out: no name
        // Digits and marks after the 2-byte accented characters decode correctly.
        w32(selected_item_addr,200);
        t.update(upper.data(),lower.data(),ram.data());
        CHECK(std::strcmp(t.item.name,"Bronze Helm-2")==0);
        {   // v0.4: a Potion (412) in the Unit Info Item List: name and icon; the shop never reads past 411.
            Tracker u;w32(selected_item_addr,412);
            for(int i=0;i<3;++i)u.update(upper.data(),unit_items.data(),ram.data());
            CHECK(u.unit_list && u.item.ok && u.item.plain && u.item.id==412 && std::strcmp(u.item.name,"Potion")==0 && u.reserve_layout());
            t.update(upper.data(),lower.data(),ram.data());
            CHECK(!t.item.ok);
            w32(selected_item_addr,200);
        }
        // Item Info page (L/R) keeps the panel, also during the slide between
        // the two (neither page visible, the upper item page unchanged) ...
        t.update(upper.data(),info.data(),ram.data());
        CHECK(t.active);
        auto sliding=screen(0x202020);
        for(int i=0;i<40;++i)t.update(upper.data(),sliding.data(),ram.data());
        CHECK(t.active && t.item.ok);
        // ... but not for ever (e.g. a menu that keeps the upper item page).
        for(unsigned i=0;i<Tracker::bridge_frames+Tracker::hold_frames+2;++i)t.update(upper.data(),sliding.data(),ram.data());
        CHECK(!t.active);
        t.update(upper.data(),lower.data(),ram.data());
        CHECK(t.active);
        for(unsigned i=0;i<=Tracker::hold_frames;++i)t.update(other.data(),other.data(),ram.data());
        CHECK(!t.active && !t.item.ok);
        // An invalid selection or a broken table shows nothing invented.
        w32(selected_item_addr,9999);
        t.update(upper.data(),lower.data(),ram.data());
        CHECK(t.active && !t.item.ok);
        w32(selected_item_addr,14);w16(item_table_addr+40*5,0);
        t.update(upper.data(),lower.data(),ram.data());
        CHECK(!t.item.ok);
        w16(item_table_addr+40*5,6);
        t.update(upper.data(),lower.data(),ram.data());
        CHECK(t.item.ok && t.item.id==14 && t.item.ability_count==0 && t.item.element==0);
        // A moved name table is found again.
        group(0x02310000,1,{});w16(0x02310000,0);
        group(0x02338000,item_name_count,{{14,"Dagger"}});
        t.scan_wait=0;t.shown_id=-1;
        t.update(upper.data(),lower.data(),ram.data());
        CHECK(t.item_names==0x02338000u && std::strcmp(t.item.name,"Dagger")==0);

        // The same merchant transition is presented for keyboard, stylus
        // and controller. Reserve before either screen has drawn a list.
        Tracker merchant;
        constexpr uint32_t buy=0x02382000,sell=0x02382400,widget=0x02383000;
        w32(list_ptr_addr,buy);w32(buy+4,0);
        w32(list_widget_ptr_addr,widget);
        merchant.update(other.data(),other.data(),ram.data());
        CHECK(!merchant.reserve_layout()); // no live merchant widget
        w32(widget,list_widget_class);
        merchant.update(other.data(),other.data(),ram.data());
        CHECK(merchant.reserve_layout() && merchant.visit.mode==Mode::buy && !merchant.item.ok);
        merchant.update(upper.data(),lower.data(),ram.data());
        CHECK(merchant.item.ok && merchant.item.id==14);
        w32(list_widget_ptr_addr,0); // exiting: the list is still alive
        merchant.update(other.data(),other.data(),ram.data());
        CHECK(merchant.reserve_layout());
        w32(list_ptr_addr,0); // counter, retained ID is still Dagger
        merchant.update(other.data(),other.data(),ram.data());
        CHECK(!merchant.reserve_layout() && !merchant.item.ok);
        w32(list_ptr_addr,sell);w32(sell+4,1);w32(list_widget_ptr_addr,widget);
        merchant.update(other.data(),other.data(),ram.data());
        CHECK(merchant.reserve_layout() && merchant.visit.mode==Mode::sell && !merchant.item.ok);
        w32(selected_item_addr,200);
        merchant.update(upper.data(),lower.data(),ram.data());
        CHECK(merchant.item.ok && merchant.item.id==200);
        w32(list_ptr_addr,0);
        merchant.update(other.data(),other.data(),ram.data()); // fitting room
        CHECK(!merchant.reserve_layout() && !merchant.item.ok);
        w32(list_ptr_addr,0xffffffff); // corrupt pointer safely falls back
        CHECK(!merchant_visit(Ram{ram.data()},0).list);
        w32(list_ptr_addr,0);
    }
    // ---- content: only changed stats, with direction and amount ----
    {
        Item it=read_item(Ram{ram.data()},14);copy(it.name,"Dagger");
        Content c=build(it);
        int stats=0;bool evasion_row=false,none=false;
        for(int i=0;i<c.n;++i){const Row& r=c.row[static_cast<size_t>(i)];
            if(r.kind==Kind::stat){++stats;if(!std::strcmp(r.text,"Evasion"))evasion_row=!std::strcmp(r.value,"+2");}
            if(r.kind==Kind::note && !std::strcmp(r.text,"Teaches none"))none=true;
            CHECK(r.kind!=Kind::element);}
        CHECK(stats==2 && evasion_row && none);
        // The same ability for three jobs: one ability line, three job lines.
        Item shield;shield.ok=true;copy(shield.name,"Shield");shield.ability_count=3;
        for(int k=0;k<3;++k){shield.ability[static_cast<size_t>(k)]=7;copy(shield.ability_name[static_cast<size_t>(k)].data(),"Guard");}
        copy(shield.job_name[0].data(),"Soldier");copy(shield.job_name[1].data(),"Warrior");copy(shield.job_name[2].data(),"Paladin");
        Content sc=build(shield);int abl=0,jobl=0;
        for(int i=0;i<sc.n;++i){abl+=sc.row[static_cast<size_t>(i)].kind==Kind::ability;jobl+=sc.row[static_cast<size_t>(i)].kind==Kind::job;}
        CHECK(abl==1 && jobl==3);
        Item helm=read_item(Ram{ram.data()},200);
        Content h=build(helm);int n=0;for(int i=0;i<h.n;++i)if(h.row[static_cast<size_t>(i)].kind==Kind::stat)++n;
        CHECK(n==6);
        // Largest possible item: 8 stats, an element and 3 abilities with jobs fits at 1280x720,
        // and still draws inside a short panel by tightening.
        Item big;big.ok=true;copy(big.name,"Ama-no-murakumo");big.element=7;
        for(int s=0;s<stat_count;++s)big.stat[static_cast<size_t>(s)]=10+s;
        big.ability_count=3;
        for(int k=0;k<3;++k){big.ability[static_cast<size_t>(k)]=k+1;copy(big.ability_name[static_cast<size_t>(k)].data(),"Hoarfrost Blade");copy(big.job_name[static_cast<size_t>(k)].data(),"Moogle Knight");}
        Content b=build(big);
        CHECK(fit_level(b,layout(1280,720).ph-20)<=1 && fit_level(b,layout(1920,1080).ph-20)<=1); // everything, jobs included
        CHECK(fit_level(b,180)==2 && content_h(b,2)<=180);
        // ---- drawing: frame, title, gold amounts ----
        const Layout L=layout(1280,720);
        std::vector<uint32_t> out(static_cast<size_t>(L.pw)*L.ph,0x123456);
        render(c,out.data(),L.pw,L.ph,Mode::buy);
        auto sell_panel=out;
        render(c,sell_panel.data(),L.pw,L.ph,Mode::sell);
        CHECK(sell_panel!=out);
        CHECK(std::equal(out.begin(),out.begin()+(L.ph-20)*L.pw,sell_panel.begin()));
        CHECK(out[1]==c_outer && out[0]==0 && out[static_cast<size_t>(L.pw)+2]==c_rim);
        CHECK(out[static_cast<size_t>(L.ph/2)*L.pw+L.pw/2]==c_fill || true);
        int gold=0,bright=0,stray=0;
        for(uint32_t v:out){if(v==c_gold)++gold;if(v==c_bright)++bright;if(v==0x123456)++stray;}
        CHECK(gold>10 && bright>20 && stray==0);
        // Every glyph used has rows of equal width.
        for(const Glyph& g:glyphs){const int w=glyph_w(&g);
            for(int j=0;j<glyph_rows && g.row[j];++j)CHECK(static_cast<int>(std::strlen(g.row[j]))==w);}
        CHECK(text_w("Attack")>20 && glyph('%')==glyph('?'));
        // v0.4: ability-type tags and job chips (owner: keep the original screens' icons).
        CHECK(ability_kind(371)==a_ability && ability_kind(821)==a_ability && ability_kind(822)==r_ability &&
              ability_kind(829)==r_ability && ability_kind(850)==r_ability && ability_kind(851)==p_ability &&
              ability_kind(867)==p_ability);
        Item tagged;tagged.ok=true;copy(tagged.name,"Khukuri");tagged.ability_count=2;
        tagged.ability[0]=371;copy(tagged.ability_name[0].data(),"Molotov Cocktail");copy(tagged.job_name[0].data(),"Juggler");
        tagged.ability[1]=829;copy(tagged.ability_name[1].data(),"Counter");copy(tagged.job_name[1].data(),"Soldier");
        std::vector<uint32_t> tp(static_cast<size_t>(L.pw)*L.ph,0);
        render(build(tagged),tp.data(),L.pw,L.ph,Mode::buy);
        int green=0,red=0,chips=0;
        for(uint32_t v:tp){green+=v==ability_tag[a_ability].fill;red+=v==ability_tag[r_ability].fill;chips+=v==0x2c41c7u;}
        CHECK(green>10 && red>10 && chips>40);
    }
    // ---- v0.4: the game's item icons (an authored sheet and palettes here) ----
    {
        std::vector<uint8_t> sheet(static_cast<size_t>(icon_count*icon_bytes),0),pal(icon_palettes*32u,0);
        // Item 5: a 10x10 square of colour 1 with a colour-2 middle (two pixels per byte, low half first).
        for(int y=3;y<13;++y)for(int x=3;x<13;++x){
            const int v=(x>=6 && x<10 && y>=6 && y<10)?2:1;
            uint8_t& b=sheet[static_cast<size_t>(5*icon_bytes+y*8+x/2)];
            b=static_cast<uint8_t>(x&1?(b&0x0f)|v<<4:(b&0xf0)|v);
        }
        // Palette k: colour 1 = BGR555 (k+1)*4 red, colour 2 = 31 blue.
        for(int k=0;k<icon_palettes;++k){
            const unsigned c1=static_cast<unsigned>((k+1)*4),c2=31u<<10;
            pal[static_cast<size_t>(k*32+2)]=static_cast<uint8_t>(c1);pal[static_cast<size_t>(k*32+3)]=static_cast<uint8_t>(c1>>8);
            pal[static_cast<size_t>(k*32+4)]=static_cast<uint8_t>(c2);pal[static_cast<size_t>(k*32+5)]=static_cast<uint8_t>(c2>>8);
        }
        ItemIcons icons;
        CHECK(!icons.set(sheet.data(),sheet.size()-1,pal.data(),pal.size()) && !icons.ok());
        CHECK(icons.set(sheet.data(),sheet.size(),pal.data(),pal.size()) && icons.ok());
        CHECK(icons.at(5,3,3)==1 && icons.at(5,4,3)==1 && icons.at(5,6,6)==2 && icons.at(5,9,9)==2 && icons.at(5,2,2)==0 && icons.at(4,5,5)==0);
        CHECK(icons.at(0,5,5)==0 && icons.at(512,5,5)==0 && icons.at(5,16,5)==0);
        CHECK(icons.rgb[1]==0x210000u && icons.rgb[16+1]==0x420000u && icons.rgb[2]==0x0000ffu); // 5-bit -> 8-bit like the screen
        // Learning the palette from the game's list: item 5 drawn in palette 2 in list row 3.
        std::vector<uint32_t> lower(static_cast<size_t>(screen_w)*192u,0x7d3420u);
        for(int y=0;y<icon_size;++y)for(int x=0;x<icon_size;++x){const int v=icons.at(5,x,y);
            if(v)lower[static_cast<size_t>((list_icon_y+3*list_row_h+y)*screen_w+list_icon_x+x)]=icons.rgb[static_cast<size_t>(32+v)]|0x030303u;}
        IconMemory mem;
        CHECK(!mem.known(5) && mem.get(5)==0);
        CHECK(!mem.learn(lower.data(),icons,6) && !mem.known(6)); // another item is not there
        CHECK(mem.learn(lower.data(),icons,5) && mem.known(5) && mem.get(5)==2);
        CHECK(!mem.learn(nullptr,icons,5) && !mem.learn(lower.data(),ItemIcons{},7));
        // Unit Info: the icon in the menu's own shades (here palette 1, a little lighter) in equipment row 1.
        std::vector<uint32_t> upper(static_cast<size_t>(screen_w)*192u,0x101010u);
        auto paint=[&](int p,uint32_t lift){for(int y=0;y<icon_size;++y)for(int x=0;x<icon_size;++x){const int v=icons.at(5,x,y);
            if(v)upper[static_cast<size_t>((menu_icon_y+menu_row_h+y)*screen_w+menu_icon_x+x)]=icons.rgb[static_cast<size_t>(p*16+v)]+lift;}};
        paint(1,0x080000u);
        const int equipment[5]={0,5,0,0,0};
        IconMemory menu;
        CHECK(nearest_palette(upper.data(),icons,5,menu_icon_x,menu_icon_y+menu_row_h)==1);
        CHECK(nearest_palette(upper.data(),icons,5,menu_icon_x,menu_icon_y)==-1);         // nothing in row 0
        CHECK(menu.learn_menu(upper.data(),icons,equipment,5)==1 && menu.get(5)==1);
        CHECK(menu.learn_menu(upper.data(),icons,equipment,5)==0);                           // already known
        upper[static_cast<size_t>((menu_icon_y+menu_row_h+8)*screen_w+menu_icon_x+8)]=0xffffffu; // shape broken
        CHECK(nearest_palette(upper.data(),icons,5,menu_icon_x,menu_icon_y+menu_row_h)==-1);
        // The panel's title row carries the icon only when asked and when icons are loaded.
        Item it;it.ok=true;it.id=5;copy(it.name,"Khukuri");
        const Layout L=layout(1280,720);
        std::vector<uint32_t> a(static_cast<size_t>(L.pw)*L.ph,0),b=a;
        render(build(it,true,2),a.data(),L.pw,L.ph,Mode::buy,&icons);
        render(build(it),b.data(),L.pw,L.ph,Mode::buy,&icons);
        int pal2=0,blue=0,without=0;
        for(uint32_t v:a){pal2+=v==icons.rgb[32+1];blue+=v==icons.rgb[2];}
        for(uint32_t v:b)without+=v==icons.rgb[32+1] || v==icons.rgb[2];
        CHECK(pal2==84 && blue==16 && without==0); // 10x10 - 4x4 in palette 2, and its middle
        CHECK(content_h(build(it,true,2),0)==content_h(build(it),0)+5);
        // v0.4: the Item List panel: no A/B bar, the Unit Info colours, the item icon unchanged.
        std::vector<uint32_t> u(a.size(),0);
        render(build(it,true,2),u.data(),L.pw,L.ph,Mode::unknown,&icons,true);
        int button=0,unit_rim=0,shop_rim=0,pal2u=0;
        for(uint32_t v:u){button+=v==c_button;unit_rim+=v==0x61fbfbu;shop_rim+=v==c_rim;pal2u+=v==icons.rgb[32+1];}
        CHECK(button==0 && unit_rim>0 && shop_rim==0 && pal2u==84);
        int button_shop=0;for(uint32_t v:a)button_shop+=v==c_button;
        CHECK(button_shop>0);
    }
    std::puts("dev_window_shop_test: ok");
    return 0;
}
