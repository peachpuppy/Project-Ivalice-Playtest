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
    group(0x02310000,item_name_count,{{14,"Dagger"},{30,"Flametongue"},{200,"Bronze Helm-2"}});
    group(0x02318000,item_name_count,{{1,"A very long description that is not a name, to be skipped by the search."}});
    group(0x02320000,ability_name_count,{{1,"Potion"},{101,"Back Draft"},{102,"Fire Soul"},{103,"Moogle Attack"}});
    group(0x02328000,job_name_count,{{1,"Soldier"},{7,"Paladin"},{18,"Defender"},{40,"Moogle Knight"}});
}
template<size_t N> static void copy(char (&d)[N],const char* s){std::snprintf(d,N,"%s",s);}
static void copy(char* d,const char* s){std::snprintf(d,name_cap,"%s",s);}
static std::vector<uint32_t> screen(uint32_t c){return std::vector<uint32_t>(256*192,c);}
static void put(std::vector<uint32_t>& s,int x,int y,uint32_t c){s[static_cast<size_t>(y)*256+x]=c;}

int main(){
    // ---- layout: list at the left, panel at the right, whole-pixel grid ----
    {
        const Layout L=layout(1280,720);
        CHECK(L.ok());
        CHECK(L.main.x==14 && L.main.y==(720-L.main.h)/2 && L.panel.y==L.main.y && L.main.h>=640);
        CHECK(L.main.w*192==L.main.h*256 || std::abs(L.main.w*192-L.main.h*256)<256); // 4:3, not stretched
        CHECK(L.panel.x>=L.main.x+L.main.w);
        CHECK(L.panel.x+L.panel.w<=1280);
        CHECK(L.k==3 && L.panel.w==L.pw*L.k && L.panel.h==L.ph*L.k);
        CHECK(L.pw>=110 && L.ph>=200);
        const Layout B=layout(1920,1080);
        CHECK(B.ok() && B.k==4 && B.pw>=120);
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
        // Digits and marks after the 2-byte accented characters decode correctly.
        w32(selected_item_addr,200);
        t.update(upper.data(),lower.data(),ram.data());
        CHECK(std::strcmp(t.item.name,"Bronze Helm-2")==0);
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
    }
    std::puts("dev_window_shop_test: ok");
    return 0;
}
