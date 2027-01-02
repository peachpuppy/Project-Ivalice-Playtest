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
static std::vector<uint32_t> screen(uint32_t c){return std::vector<uint32_t>(256*192,c);}
static void put(std::vector<uint32_t>& s,int x,int y,uint32_t c){s[static_cast<size_t>(y)*256+x]=c;}

// A loaded shop can have the descriptions earlier in memory than the names.
// The first description is short enough to pass the old length check.
static void check_ability_labels(const std::vector<uint32_t>& upper, const std::vector<uint32_t>& lower) {
    constexpr uint32_t descriptions = 0x02200000;
    constexpr uint32_t names = 0x02320000;
    group(descriptions, ability_name_count, {{1, "Touch a target"}, {101, "Cast a gust of wind"}});
    for (int row = 0; row < ability_name_count; ++row) {
        w16(descriptions + 10 + 10 * row, 1);
    }
    Tracker fresh;
    fresh.update(upper.data(), lower.data(), ram.data());
    CHECK(fresh.ability_names == names);
    CHECK(std::strcmp(fresh.item.ability_name[0].data(), "Back Draft") == 0);

    // If the name list arrives later, refresh the same item without moving the cursor.
    w16(names, 0);
    Tracker waiting;
    waiting.update(upper.data(), lower.data(), ram.data());
    CHECK(!waiting.ability_names && waiting.item.ok && !waiting.item.ability_name[0][0]);
    w16(names, ability_name_count);
    waiting.scan_wait = 0;
    waiting.update(upper.data(), lower.data(), ram.data());
    CHECK(std::strcmp(waiting.item.ability_name[0].data(), "Back Draft") == 0);
    w16(descriptions, 0);
}

static void check_ability_arrows(){
    // An authored list: the 53 letters, then up and down arrows (3 UTF-8 bytes each) and an accent.
    std::vector<uint8_t> mem(ram_size,0);
    const char list[]=" ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz\xe2\x86\x91\xe2\x86\x93\xc3\x80\xc3\xba\xc5\x93\xc4\x80";
    const uint32_t at=ram_base+0x00340000;
    std::memcpy(&mem[at-ram_base],list,sizeof(list));
    const Ram r{mem.data()};
    const uint8_t up=static_cast<uint8_t>(charset_head_len+1),down=up+1,accent=up+2;
    CHECK(charset_char(r,at,up)==symbol_up && charset_char(r,at,down)==symbol_down);
    CHECK(charset_char(r,at,1)==' ' && charset_char(r,at,2)=='A');
    // A grave, u acute and oe keep their accent; A macron is not in the game's font.
    CHECK(charset_char(r,at,accent)=='\xC0' && charset_char(r,at,accent+1)=='\xFA' && charset_char(r,at,accent+2)=='\x9C');
    CHECK(charset_char(r,at,accent+3)=='?');
    // The small font has no accents: the plain letter, never '?', and every letter finds one.
    CHECK(glyph('\xC0')==glyph('A') && glyph('\xFA')==glyph('u') && glyph('\x9C')==glyph('o') && glyph('\xD1')==glyph('N'));
    for(int c=0xC0;c<=0xFF;++c)CHECK(glyph(static_cast<char>(c))!=glyph('?'));
    CHECK(glyph('\x97')==glyph('-') && glyph('\x96')==glyph('-') && glyph('\x8C')==glyph('O'));
    // The battle's Unit Info draws the R and P abilities' names in it: five end with an arrow, one Spanish name has "=".
    for(char c:{symbol_up,'='})CHECK(glyph(c)!=glyph('?') && glyph(c)->c==c);
    CHECK(charset_char(r,0,up)=='?' && charset_char(r,at,0)=='?');
}

int main(){
    check_ability_arrows();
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
        put(unit_items,70,39,0x3865ba);put(unit_items,200,39,0x3865ba);put(unit_items,8,12,0x000000);put(unit_items,247,12,0x000000);put(unit_items,251,12,0xe7a634);
        CHECK(item_list(unit_items.data()) && !buy_list(unit_items.data()) && !item_list(lower.data()) && !item_list(other.data()));
        // Every Item List screen (owner): the hint and sort boxes dim the list; R shows the item card;
        // L puts the game's job page on the upper screen.
        auto dimmed=screen(0x0c183c);
        put(dimmed,251,12,0x694d18);put(dimmed,200,36,0x247d86);put(dimmed,196,150,0x142830);put(dimmed,250,150,0x142830);
        CHECK(item_list_dimmed(dimmed.data()) && !item_list(dimmed.data()) && !item_list_dimmed(unit_items.data()));
        const auto& card=info; // R "Item Info": the same game card as the shop's Item Info page
        auto jobs_top=screen(0x185161);
        for(int x=0;x<256;++x)for(int y=176;y<192;++y)put(jobs_top,x,y,0x001841);
        CHECK(item_jobs(jobs_top.data()) && !item_jobs(upper.data()) && !item_top(jobs_top.data()));
        {   // Jobs that can equip the item have a red cell with a dark end; the footer's words may cover its middle.
            auto red=jobs_top;
            for(const auto& at:std::array<std::array<int,2>,3>{{{0,4},{192,4},{0,100}}})
                for(int y=at[1];y<at[1]+11;++y)for(int x=at[0];x<at[0]+64;++x)put(red,x,y,x<at[0]+60?0xd35138:0x001841);
            for(int x=68;x<190;++x)for(int y=177;y<186;++y)put(red,x,y,0xfbdb79);
            CHECK(item_jobs(red.data()) && !item_jobs(screen(0xd35138).data()));
        }
        {   // The tracker shows the panel for it (pixel route, no merchant list in RAM) and marks it.
            Tracker it_list;
            for(int i=0;i<3;++i)it_list.update(upper.data(),unit_items.data(),nullptr);
            CHECK(it_list.active && it_list.unit_list && it_list.reserve_layout()==false); // no item read without RAM
            for(int i=0;i<200;++i)it_list.update(upper.data(),dimmed.data(),nullptr);   // sort question
            CHECK(it_list.active && it_list.unit_list && !it_list.jobs_page);
            for(int i=0;i<200;++i)it_list.update(upper.data(),card.data(),nullptr);     // R: Item Info card
            CHECK(it_list.active && it_list.unit_list);
            {   // Its Help stays open for as long as the player reads: the item is still there under it.
                auto under_help = card;
                std::fill_n(under_help.begin(), 256 * 80, 0x247d86);
                for (const int x : {103, 107}) {
                    put(under_help, x, 82, 0x2496a6);
                    put(under_help, x, 148, 0x2496a6);
                }
                CHECK(!item_info(under_help.data()));
                for (int picture = 0; picture < 200; ++picture) {
                    it_list.update(upper.data(), under_help.data(), nullptr);
                }
                CHECK(it_list.active && it_list.unit_list);
                // L and L again: the upper screen is dark between the item's page and the job page.
                for (const auto& next_page : {jobs_top, upper}) {
                    for (int picture = 0; picture < 30; ++picture) {
                        it_list.update(other.data(), under_help.data(), nullptr);
                        CHECK(it_list.active && it_list.unit_list);
                    }
                    it_list.update(next_page.data(), under_help.data(), nullptr);
                    CHECK(it_list.active && it_list.unit_list);
                }
            }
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
        {   // The panel is see-through: behind some units its last row has another blue (0x2c4992, Dec 22), and a second
            // visit had no values. The game's memory says that the list is up, one picture before the screens show it.
            auto seen=unit_items;for(int x=0;x<256;++x){put(seen,x,110,0x2c4992);for(int d=1;d<=5;++d)put(seen,x,110+d,0x9eaa75);}
            CHECK(!item_list(seen.data()));
            Tracker again;again.update(upper.data(),seen.data(),nullptr,true,true);
            CHECK(!again.active);
            again.update(upper.data(),seen.data(),nullptr,true,true);
            CHECK(again.active && again.unit_list);
            again.leave();again.update(upper.data(),seen.data(),nullptr,true,false);
            CHECK(!again.active); // nothing of the last visit
            again.update(seen.data(),seen.data(),nullptr,true,true);again.update(seen.data(),seen.data(),nullptr,true,true);
            CHECK(again.active && again.unit_list); // the upper screen is still dark: the values come with the list
        }
        {   // The first visit opens on the hint box: the panel shows from there.
            Tracker hint;
            for(int i=0;i<3;++i)hint.update(upper.data(),dimmed.data(),nullptr);
            CHECK(hint.active && hint.unit_list);
            Tracker none; // the card or the job page alone never open it
            for(int i=0;i<3;++i){none.update(upper.data(),card.data(),nullptr);none.update(jobs_top.data(),unit_items.data(),nullptr);}
            CHECK(!none.unit_list && !none.jobs_page);
        }
        {   // Items tab: not equipment (the game's ITEM page shows the name and icon only).
            const Item plain=plain_item(412);
            CHECK(plain.ok && plain.plain && plain.id==412);
        }

        // ---- RAM parsing through the tracker ----
        build_ram();
        Tracker t;
        w32(selected_item_addr,30);
        check_ability_labels(upper, lower);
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
        // Inventory couldn't find the names and scheduled a later search.
        // A load into the shop must find the new table on the first picture.
        group(0x02310000,1,{});w16(0x02310000,0);
        Tracker inventory;
        inventory.update(upper.data(), unit_items.data(), ram.data());
        CHECK(inventory.unit_list && inventory.scan_wait && !inventory.item_names);
        group(0x02338000,item_name_count,{{14,"Dagger"}});
        inventory.update(upper.data(), unit_items.data(), ram.data());
        CHECK(!inventory.item_names && inventory.scan_wait == Tracker::scan_frames - 1);
        inventory.leave();
        inventory.update(upper.data(), lower.data(), ram.data());
        CHECK(!inventory.unit_list && inventory.item_names == 0x02338000u);
        CHECK(std::strcmp(inventory.item.name, "Dagger") == 0);

        // Ordinary tracking still finds the moved table when its timer expires.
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
        CHECK(!merchant.player_left);
        {
            // A loaded state begins on Item Info: its values are there without the list having been on the screen.
            Tracker loaded;
            loaded.update(upper.data(), info.data(), ram.data());
            CHECK(loaded.detail_ready && loaded.item.ok && loaded.item.id == 14);

            auto help = screen(0x963c2c);
            Tracker popup;
            popup.update(upper.data(), help.data(), ram.data());
            CHECK(!popup.detail_ready && !popup.item.ok);

            // The Help message hides the header but leaves the panel edge visible.
            put(help, 113, 82, 0x2496a6);
            put(help, 113, 148, 0x2496a6);
            put(help, 117, 82, 0x2496a6);
            Tracker restored;
            restored.update(upper.data(), help.data(), ram.data());
            CHECK(restored.detail_ready && restored.item.ok && restored.item.id == 14);
        }
        w32(widget+0x78,0x107);      // the list makes room for Item Info
        merchant.update(other.data(),other.data(),ram.data());
        CHECK(!merchant.player_left);
        w32(widget+0x78,0x127);      // B: it closes, and still stands at its place
        merchant.update(other.data(),other.data(),ram.data());
        CHECK(merchant.player_left && merchant.reserve_layout());
        w32(widget+0x78,7);
        w32(list_widget_ptr_addr,0); // exiting: the list is still alive
        merchant.update(other.data(),other.data(),ram.data());
        CHECK(merchant.reserve_layout() && merchant.player_left);
        w32(list_ptr_addr,0); // counter, retained ID is still Dagger
        merchant.update(other.data(),other.data(),ram.data());
        CHECK(!merchant.reserve_layout() && !merchant.item.ok && !merchant.player_left);
        w32(list_ptr_addr,sell);w32(sell+4,1);w32(list_widget_ptr_addr,widget);
        merchant.update(other.data(),other.data(),ram.data());
        CHECK(merchant.reserve_layout() && merchant.visit.mode==Mode::sell && !merchant.item.ok);
        w32(selected_item_addr,200);
        merchant.update(upper.data(),lower.data(),ram.data());
        CHECK(merchant.item.ok && merchant.item.id==200);
        group(0x02338000,item_name_count,{{14,"Dagger"},{412,"Potion"}});
        w32(selected_item_addr,412); // the Items tab: no equipment, but it has a name
        merchant.update(upper.data(),lower.data(),ram.data());
        CHECK(merchant.item.ok && merchant.item.plain && std::strcmp(merchant.item.name,"Potion")==0);
        w32(selected_item_addr,200);
        w32(list_ptr_addr,0);
        merchant.update(other.data(),other.data(),ram.data()); // fitting room
        CHECK(!merchant.reserve_layout() && !merchant.item.ok);
        w32(list_ptr_addr,0xffffffff); // corrupt pointer safely falls back
        CHECK(!merchant_visit(Ram{ram.data()},0).list);
        w32(list_ptr_addr,0);
    }
    // ---- item data: only changed stats, with direction and amount ----
    {
        Item it=read_item(Ram{ram.data()},14);
        int stats=0;for(int k=0;k<stat_count;++k)stats+=it.stat[static_cast<size_t>(k)]!=0;
        CHECK(it.ok && stats==2 && it.stat[evasion]==2 && it.ability_count==0 && it.element==0);
        Item helm=read_item(Ram{ram.data()},200);
        int n=0;for(int k=0;k<stat_count;++k)n+=helm.stat[static_cast<size_t>(k)]!=0;
        CHECK(n==6);
        // Every glyph used has rows of equal width.
        for(const Glyph& g:glyphs){const int w=glyph_w(&g);
            for(int j=0;j<glyph_rows && g.row[j];++j)CHECK(static_cast<int>(std::strlen(g.row[j]))==w);}
        CHECK(text_w("Attack")>20 && glyph('%')==glyph('?'));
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
    }
    std::puts("dev_window_shop_test: ok");
    return 0;
}
