#pragma once
/* Merchant Buy/Sell detail panel for the single-screen viewer.
 *
 * Presentation only. When the game opens its merchant list, the viewer moves the
 * DS lower screen (the list and the shop scene, unchanged) to the left edge
 * and draws a newly made detail panel for the selected item on the right, in
 * the shop's own colours and border language with a newly drawn pixel font
 * and element icons. Nothing here writes guest memory, so the game's
 * instructions, RAM, saves and screens are unchanged.
 *
 * Where the values come from (read-only views of ARM9 main RAM, which the
 * runtime hands to the viewer once; docs/WIDESCREEN_SHOP_BUY_PASS5.md says
 * how each address was found):
 *   - the selected item ID: u32 at 0x02132638 (the shop's item-info state);
 *   - the item record: sysdata member 16 (412 x 40 bytes) at 0x022F8C40, the
 *     same address in towns and battles (docs/MODDING_DATA_TABLES_01.md);
 *       0x04 element (1 fire, 2 wind, 3 earth, 4 water, 5 ice, 6 lightning,
 *            7 holy, 8 dark), 0x13 attack, 0x14 defense, 0x15 magick,
 *            0x16 resistance, 0x17 speed, 0x18 evasion, 0x19 move, 0x1A jump,
 *       0x1B..0x1D three job IDs, 0x1E..0x23 three ability IDs (job k
 *            teaches ability k; 0 = none);
 *   - names: the game's own message groups (item names, ability names, job
 *     names) and its character list, found in RAM by their structure and
 *     re-checked every frame (they live on the heap).
 * Every read is bounds-checked and validated; when anything does not check
 * out the panel shows nothing invented (the game's own screens stay as they
 * are). How many entries there can be: at most 8 stat lines (8 fields), one
 * element (one byte) and 3 abilities (3 slots), so the panel always reserves
 * room for that many and compacts its spacing on small windows. */
#include <algorithm>
#include "dev_ui_fade.hpp"
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "dev_window_layout.hpp"

namespace viewer_shop {

using viewer_layout::Rect;
using viewer_layout::screen_w;
using viewer_layout::screen_h;

// ---- read-only guest RAM view ---------------------------------------------
constexpr uint32_t ram_base=0x02000000u,ram_size=0x400000u;
struct Ram {
    const uint8_t* p=nullptr;
    bool ok(uint32_t a,uint32_t n) const{return p && a>=ram_base && a-ram_base<=ram_size && n<=ram_size-(a-ram_base);}
    uint8_t u8(uint32_t a) const{return ok(a,1)?p[a-ram_base]:0;}
    uint16_t u16(uint32_t a) const{return ok(a,2)?static_cast<uint16_t>(p[a-ram_base]|p[a-ram_base+1]<<8):0;}
    uint32_t u32(uint32_t a) const{return ok(a,4)?static_cast<uint32_t>(u16(a)|static_cast<uint32_t>(u16(a+2))<<16):0;}
    const uint8_t* at(uint32_t a) const{return p+(a-ram_base);}
};

constexpr uint32_t selected_item_addr=0x02132638u;
// The merchant constructs this list before its slide begins and releases it
// after the exit slide. Buy and Sell allocate different list instances; the
// current item ID alone survives the visit and cannot identify the page.
constexpr uint32_t list_ptr_addr=0x02132418u,list_widget_ptr_addr=0x02130fd0u;
constexpr uint32_t list_widget_class=0x02107e68u;
// The merchant keeps this control alive while switching between stock and
// Item Info, but releases it when leaving Buy or Sell for the counter.
constexpr uint32_t stock_info_control=0x02108378u;
inline bool has_widget(const Ram& r,uint32_t type){
    constexpr uint32_t widgets=0x02130fc8u,count_addr=0x021310a8u;
    const uint32_t count=r.u32(count_addr);
    if(count>28)return false;
    for(uint32_t i=0;i<count;++i){
        const uint32_t ptr=r.u32(widgets+4*i);
        if(!(ptr&3u) && r.ok(ptr,4) && r.u32(ptr)==type)return true;
    }
    return false;
}
enum class Mode { unknown,buy,sell };
struct Visit {uint32_t list=0; Mode mode=Mode::unknown;};
inline Visit merchant_visit(const Ram& r,uint32_t previous_list,bool use_widget_list=false){
    const uint32_t list=r.u32(list_ptr_addr);
    if((list&3u) || !r.ok(list,10))return {};
    // Check the live widget type on entry. Its exit animation may release
    // children ahead of the list itself, which still owns the layout.
    if(list!=previous_list && r.u32(r.u32(list_widget_ptr_addr))!=list_widget_class){
        if(!use_widget_list)return {};
        // An extra shop control (seen at the shield counter) shifts the list
        // widget down one slot. Look only among the game's active widgets.
        if(!has_widget(r,list_widget_class))return {};
    }
    const uint32_t mode=r.u32(list+4);
    if(mode>1)return {};
    return {list,mode?Mode::sell:Mode::buy};
}
constexpr uint32_t item_table_addr=0x022F8C40u;
// v0.4 fix: an item's three "job" bytes (0x1B..0x1D) are rows of sysdata member
// 36 (58 rows x 4 bytes, the learnable-job list), not job IDs: Khukuri's 42 and
// 47 are Juggler (job 49) and Ranger (job 55), the only jobs whose ability sets
// hold Molotov Cocktail and Camouflage, as the DS item page shows; read directly
// they named Assassin and Moogle Knight. The member sits at 0x02307C80 in towns
// and battles (five dumps). Row r's job ID is its first byte. Checked by the
// rows that never change (1 Soldier, 6 Paladin, 7 Fighter); otherwise -1 (no name).
constexpr uint32_t learnable_jobs_addr=0x02307C80u;constexpr int learnable_jobs_count=58;
inline int learnable_job(const Ram& r,int row){
    if(!r.ok(learnable_jobs_addr,learnable_jobs_count*4) || r.u8(learnable_jobs_addr+4)!=1 || r.u8(learnable_jobs_addr+24)!=6 ||
       r.u8(learnable_jobs_addr+28)!=7 || row<=0 || row>=learnable_jobs_count)return -1;
    return r.u8(learnable_jobs_addr+4u*static_cast<uint32_t>(row));
}
constexpr int item_rows=412,item_size=40,equipment_last=411;
// The game's message groups: u16 count, count x {u32 length,u32 offset,u16 flags}, strings.
constexpr int item_name_count=635,ability_name_count=891,job_name_count=249;
// The game's character list starts with these characters (byte 1 = space).
constexpr char charset_head[]=" ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
constexpr int charset_head_len=static_cast<int>(sizeof(charset_head))-1;

// The item table: every equipment row has a category 1..0x23, row 0 is blank.
inline bool item_table_ok(const Ram& r){
    if(!r.ok(item_table_addr,item_rows*item_size) || r.u16(item_table_addr)!=0)return false;
    for(int i=1;i<=equipment_last;++i){
        const uint16_t c=r.u16(item_table_addr+static_cast<uint32_t>(i*item_size));
        if(c<1 || c>0x23)return false;
    }
    return true;
}
// A message group header at `a` with `count` entries whose first string is a
// short name (descriptions share the counts but are long sentences).
inline bool group_ok(const Ram& r,uint32_t a,int count,uint32_t max_first=40){
    if(!a || !r.ok(a,2u+10u*static_cast<uint32_t>(count)) || r.u16(a)!=count)return false;
    const uint32_t len=r.u32(a+2),off=r.u32(a+6),len1=r.u32(a+12),off1=r.u32(a+16);
    if(off!=2u+10u*static_cast<uint32_t>(count) || len==0 || off1!=off+len || len1==0 || len1>max_first)return false;
    const uint32_t last_len=r.u32(a+2+10u*(count-1)),last_off=r.u32(a+6+10u*(count-1));
    return last_off>=off && r.ok(a+last_off,last_len);
}
inline bool charset_ok(const Ram& r,uint32_t a){
    return a && r.ok(a,charset_head_len) && std::memcmp(r.at(a),charset_head,charset_head_len)==0;
}
// Whole-RAM searches (only when a cached address stops checking out).
inline uint32_t find_charset(const Ram& r){
    if(!r.p)return 0;
    const uint8_t* b=r.p;const uint8_t* e=r.p+ram_size-charset_head_len;
    for(const uint8_t* q=b;q<e;++q){
        q=static_cast<const uint8_t*>(std::memchr(q,' ',static_cast<size_t>(e-q)));
        if(!q)break;
        if(std::memcmp(q,charset_head,charset_head_len)==0)return ram_base+static_cast<uint32_t>(q-b);
    }
    return 0;
}
inline uint32_t find_group(const Ram& r,int count){
    if(!r.p)return 0;
    const uint8_t lo=static_cast<uint8_t>(count&255),hi=static_cast<uint8_t>(count>>8);
    const uint32_t first=2u+10u*static_cast<uint32_t>(count);
    for(uint32_t o=0;o+12<ram_size;o+=2){
        const uint8_t* q=r.p+o;
        if(q[0]!=lo || q[1]!=hi || q[6]!=(first&255) || q[7]!=(first>>8&255) || q[8] || q[9])continue;
        if(group_ok(r,ram_base+o,count))return ram_base+o;
    }
    return 0;
}

// Character `b` of the game's list (UTF-8; byte 1 = first character), as
// ASCII, or '?' for characters the panel font does not have (accents).
inline char charset_char(const Ram& r,uint32_t charset,uint8_t b){
    if(b>=1 && b<=charset_head_len)return charset_head[b-1];
    if(!charset || b==0)return '?';
    uint32_t a=charset;int index=1;
    for(int guard=0;guard<1024 && r.ok(a,1);++guard){
        const uint8_t u=r.u8(a);
        if(u==0)break;
        const int size=u<0x80?1:(u>>5)==6?2:(u>>4)==14?3:(u>>3)==30?4:1;
        if(index==b)return u>=0x20 && u<0x7f?static_cast<char>(u):'?';
        a+=static_cast<uint32_t>(size);++index;
    }
    return '?';
}
// The card font (viewer_law) draws the game's arrows as '' (up) and
// '' (down); keep them in ability names such as "Attack↑" instead of
// '?'. Older fonts without these glyphs still fall back to '?'.
constexpr char symbol_up='',symbol_down='';
inline char ability_char(const Ram& r,uint32_t charset,uint8_t b){
    if((b>=1 && b<=charset_head_len) || !charset || b==0)return charset_char(r,charset,b);
    uint32_t a=charset;int index=1;
    for(int guard=0;guard<1024 && r.ok(a,1);++guard){
        const uint8_t u=r.u8(a);
        if(u==0)break;
        const int size=u<0x80?1:(u>>5)==6?2:(u>>4)==14?3:(u>>3)==30?4:1;
        if(index==b){
            if(size==3 && r.ok(a,3) && u==0xE2 && r.u8(a+1)==0x86){
                if(r.u8(a+2)==0x91)return symbol_up;
                if(r.u8(a+2)==0x93)return symbol_down;
            }
            return charset_char(r,charset,b);
        }
        a+=static_cast<uint32_t>(size);++index;
    }
    return '?';
}
// Normal panels use printable ASCII. Callers whose font supports game symbols
// can supply their own character mapping; both use the same table and control codes.
template<char (*character)(const Ram&,uint32_t,uint8_t)=charset_char>
inline void decode(const Ram& r,uint32_t charset,uint32_t group,int index,char* out,int cap){
    out[0]=0;
    if(cap<2 || !group || index<0 || index>=static_cast<int>(r.u16(group)))return;
    const uint32_t len=r.u32(group+2+10u*static_cast<uint32_t>(index)),off=r.u32(group+6+10u*static_cast<uint32_t>(index));
    if(!r.ok(group+off,len))return;
    int n=0;
    for(uint32_t i=0;i+1<len && n<cap-1;++i){
        const uint8_t b=r.u8(group+off+i);
        if(b==0)break;
        if(b>=0xC0){++i;if(b==0xC0)out[n++]=' ';continue;} // C0 = new line
        out[n++]=character(r,charset,b);
    }
    out[n]=0;
}

// ---- item data --------------------------------------------------------------
// Game order of the item page's stat list.
enum Stat {move,jump,evasion,speed,attack,defense,magick,resistance,stat_count};
constexpr uint8_t stat_offset[stat_count]={0x19,0x1A,0x18,0x17,0x13,0x14,0x15,0x16};
constexpr const char* stat_label[stat_count]={"Move","Jump","Evasion","Speed","Attack","Defense","Magick","Resistance"};
constexpr const char* element_name[9]={"","Fire","Wind","Earth","Water","Ice","Lightning","Holy","Dark"};
constexpr int max_abilities=3,name_cap=32;

struct Item {
    bool ok=false;
    int id=0,category=0,element=0;
    int effect=0;                    // equipment effect line (record +0x12, 1..83; 0 = none)
    std::array<int,stat_count> stat{};
    int ability_count=0;
    std::array<int,max_abilities> job{},ability{};
    char name[name_cap]{};
    std::array<std::array<char,name_cap>,max_abilities> ability_name{},job_name{};
    bool plain=false;                // not equipment (Items tab): name and icon only
};
// Weapons are item categories below the shields' 0x1A (Knife 1 ... ; Shield 0x1A, then helms,
// hats, armour, clothes and accessories; item table dumps 2026-11-30).
constexpr int category_shield=0x1A;
inline bool is_weapon(const Item& it){return it.ok && it.category>=1 && it.category<category_shield;}
constexpr int equipment_effect_count=83; // the game's effect lines (message group 18, entries 117..199)
// Record fields only (no names).
// A list entry that is not equipment (Items tab): name and icon only, no stats or abilities.
inline Item plain_item(int id){Item it;it.ok=id>0;it.id=id;it.plain=true;return it;}
inline Item read_item(const Ram& r,int id){
    Item it;
    if(id<1 || id>equipment_last)return it;
    const uint32_t a=item_table_addr+static_cast<uint32_t>(id*item_size);
    if(!r.ok(a,item_size))return it;
    it.id=id;it.category=r.u16(a);
    if(it.category<1 || it.category>0x23)return it;
    const int e=r.u8(a+4);it.element=e<=8?e:0;
    {const int fx=r.u8(a+0x12);it.effect=fx>=1 && fx<=equipment_effect_count?fx:0;}
    for(int s=0;s<stat_count;++s)it.stat[s]=r.u8(a+stat_offset[s]);
    for(int k=0;k<max_abilities;++k){
        const int ab=r.u16(a + 0x1E + 2u*k),jb=learnable_job(r,r.u8(a+0x1B+k));
        if(ab>0 && ab<ability_name_count){it.ability[it.ability_count]=ab;it.job[it.ability_count]=jb;++it.ability_count;}
    }
    it.ok=true;
    return it;
}

// ---- page detection (host pixels of the presented screens) -----------------
inline bool close_to(uint32_t pixel,uint32_t rgb,int tolerance=12){
    for(int shift=0;shift<24;shift+=8){
        const int a=static_cast<int>((pixel>>shift)&0xffu),b=static_cast<int>((rgb>>shift)&0xffu);
        if(std::abs(a-b)>tolerance)return false;
    }
    return true;
}
inline uint32_t px(const uint32_t* s,int x,int y){return s[y*screen_w+x]&0xffffffu;}
// Lower screen: the Buy list (orange-brown frame, dark header bar "ITEM PRICE
// EQUIPPED HELD"). Points away from the animated scroll arrow at the right edge
// (x 250 changes colour while the arrow pulses).
inline bool buy_list(const uint32_t* lower){
    return lower && close_to(px(lower,12,24),0xb66141) && close_to(px(lower,240,24),0xb66141) &&
           close_to(px(lower,24,30),0x4d1c1c) && close_to(px(lower,60,30),0x4d1c1c) && close_to(px(lower,128,30),0x4d1c1c);
}
// Lower screen: the Buy page's own item information (L/R "Item Info"; blue page).
inline bool item_info(const uint32_t* lower){
    return lower && close_to(px(lower,128,24),0x34beff) && close_to(px(lower,240,24),0x34beff) &&
           close_to(px(lower,150,36),0x3c6dd7) && close_to(px(lower,200,36),0x3c6dd7);
}
// v0.4 (owner): the Unit Info menu's Item List ((X) Item List on the roster): the game's blue item list
// on the lower screen. Its header row (ITEM / EQUIPPED / HELD) and list body are blue here, orange in
// the shop and the fitting room; the frame's corner tabs are shared with them (Wood Village, 966-59,
// three hovered items; differ on the roster, the fitting room and the shop lists). Every tab
// (Edged Weapons ... Items; 966-80): the black outlines of the two tab arrows, not the tab title
// (the Items tab's short title moved the old (44,12) probe off its letter).
inline bool item_list(const uint32_t* lower){
    return lower && close_to(px(lower,70,39),0x3865ba) && close_to(px(lower,200,39),0x3865ba) &&
           close_to(px(lower,64,110),0x203886) && close_to(px(lower,250,12),0xe7a634) &&
           close_to(px(lower,8,12),0x000000) && close_to(px(lower,246,12),0x000000);
}
// The same Item List dimmed under the game's own box: the first-visit hint ("Press (Y) to sort
// items by type.") and the sort question ("Sorting will change the order ... Proceed?"). Dimmed
// list body and corner tab, the box's teal, the dimmed description box (966-80, every frame of
// both boxes; none of 3432 other captured lower screens).
inline bool item_list_dimmed(const uint32_t* lower){
    return lower && close_to(px(lower,64,110),0x0c183c) && close_to(px(lower,250,12),0x694d18) &&
           close_to(px(lower,200,36),0x247d86) && close_to(px(lower,196,150),0x142830) && close_to(px(lower,250,150),0x142830);
}
// Upper screen: the blue item page (ITEM label and stat list).
inline bool item_top(const uint32_t* upper){
    return upper && close_to(px(upper,60,4),0x0082a2) && close_to(px(upper,200,4),0x00598a) &&
           close_to(px(upper,20,68),0x00ebdb) && close_to(px(upper,44,70),0x3028aa);
}
// The outgoing Clan page has different artwork. Verify the item's colours
// at one shared brightness before using its selected record during a fade.
inline int item_top_light(const uint32_t* s){
    if(!s)return 0;
    const int level=std::min(256,(int(px(s,20,68)>>8&255)*256+117)/235);
    if(level<12)return 0;
    for(const auto& p:std::array<std::array<int,3>,4>{{{60,4,0x0082a2},{200,4,0x00598a},{20,68,0x00ebdb},{44,70,0x3028aa}}}){
        const unsigned rgb=px(s,p[0],p[1]);
        for(int shift=0;shift<24;shift+=8)
            if(std::abs(int(rgb>>shift&255)-((p[2]>>shift&255)*level+128)/256)>9)return 0;
    }
    return level;
}

// Upper screen: the Item List's L page, "HIGHLIGHTED JOBS CAN EQUIP THIS ITEM." (966-80; none of
// 3494 other captured upper screens).
inline bool item_jobs(const uint32_t* upper){
    return upper && close_to(px(upper,60,4),0x185161) && close_to(px(upper,250,4),0x185161) && close_to(px(upper,4,100),0x185161) &&
           close_to(px(upper,20,184),0x001841) && close_to(px(upper,240,184),0x001841) && close_to(px(upper,128,180),0x001841);
}

// ---- tracker ------------------------------------------------------------------
struct Tracker {
    bool active=false;
    Visit visit;
    bool detail_ready=false;
    bool stock_info_open=false;
    unsigned hold=0;
    uint32_t charset=0,item_names=0,ability_names=0,job_names=0;
    unsigned scan_wait=0;   // frames before another whole-RAM search
    int shown_id=-1;
    Item item;
    uint64_t version=0;     // increments when the panel content changes
    unsigned unseen=0;      // frames since the list or Item Info was last seen
    bool unit_list=false;   // v0.4: the Unit Info menu's Item List (blue panel, no A/B bar)
    bool jobs_page=false;   // v0.4: that list with the game's L job page on the upper screen (shown in the panel's place)
    static constexpr unsigned hold_frames=12,scan_frames=120,bridge_frames=60;
    bool reserve_layout() const{return visit.list!=0 || (active && item.ok);}
    void clear_detail(){
        shown_id=-1;item=Item{};detail_ready=false;++version;
    }
    void find_text(const Ram& r){
        if(!charset_ok(r,charset))charset=0;
        if(!group_ok(r,item_names,item_name_count))item_names=0;
        if(!group_ok(r,ability_names,ability_name_count))ability_names=0;
        if(!group_ok(r,job_names,job_name_count))job_names=0;
        if(charset && item_names && ability_names && job_names)return;
        if(scan_wait>0){--scan_wait;return;}
        scan_wait=scan_frames;
        if(!charset)charset=find_charset(r);
        if(!item_names)item_names=find_group(r,item_name_count);
        if(!ability_names)ability_names=find_group(r,ability_name_count);
        if(!job_names)job_names=find_group(r,job_name_count);
    }
    void update(const uint32_t* upper,const uint32_t* lower,const uint8_t* ram,bool allow_fading_merchant=false){
        const Ram r{ram};
        const bool list=buy_list(lower);
        const bool top=item_top(upper);
        const bool start=(list || item_list(lower) || item_list_dimmed(lower)) && top;
        const Visit current=merchant_visit(r,visit.list,allow_fading_merchant);
        stock_info_open=allow_fading_merchant && current.list && has_widget(r,stock_info_control);
        if(current.list!=visit.list || current.mode!=visit.mode){
            clear_detail();hold=unseen=0;active=false;
            visit=current;
        }
        if(current.list){
            active=true;
            // The view is already in place. Wait for the genuine detail
            // screen before painting values retained from a previous visit.
            if(!detail_ready && !start && !(allow_fading_merchant && list && item_top_light(upper)))return;
            detail_ready=true;
        }else{
            // Keep the older pixel fallback for layouts where the guest
            // object wasn't recognized. Its footer offers a neutral action.
            // v0.4 (owner: every Item List screen): opened by the list or its hint box with the
            // game's ITEM page above; kept through its sort box, its R "Item Info" card (the same
            // card as the shop's Item Info page, so that page no longer ends it) and the game's
            // L job page (which the window then shows in the panel's place).
            const bool listed=item_list(lower) || item_list_dimmed(lower);
            const bool unit=listed && top;
            const bool jobs=unit_list && item_jobs(upper);
            // The game's own list (or card) below is enough to keep it: the upper screen spends a few
            // frames between the ITEM page and the job page (966-83 laptop window: the 12-frame hold
            // ran out there and the job page alone cannot reopen it).
            const bool unit_keep=unit_list && (listed || item_info(lower));
            if(unit && !unit_list){unit_list=true;++version;}
            else if(list && unit_list){unit_list=false;++version;}
            if(jobs_page!=(unit_list && jobs)){jobs_page=unit_list && jobs;++version;}
            const bool page=list || unit || unit_keep || item_info(lower);
            if(page)unseen=0;else if(unseen<bridge_frames)++unseen;
            const bool keep=active && (page || (top && unseen<bridge_frames));
            if(start || keep){active=true;hold=hold_frames;}
            else if(hold>0)--hold;
            else if(active){active=false;unit_list=false;jobs_page=false;clear_detail();}
        }
        if(!active || !r.p)return;
        if(!item_table_ok(r)){if(item.ok){item=Item{};++version;}shown_id=-1;return;}
        find_text(r);
        const uint32_t id=r.u32(selected_item_addr);
        // v0.4 (owner: every Item List screen): the Items tab (Potion 412 ...) lists things that are
        // not equipment; like the game's own ITEM page, the panel then shows their name and icon only.
        const bool plain=unit_list && id>static_cast<uint32_t>(equipment_last) && id<static_cast<uint32_t>(item_name_count);
        const int want=id>=1 && (id<=static_cast<uint32_t>(equipment_last) || plain)?static_cast<int>(id):0;
        if(want==shown_id && (!item.ok || item.name[0]))return;
        Item it=plain?plain_item(want):read_item(r,want);
        if(it.ok){
            decode(r,charset,item_names,it.id,it.name,name_cap);
            for(int k=0;k<it.ability_count;++k){
                decode<ability_char>(r,charset,ability_names,it.ability[k],it.ability_name[k].data(),name_cap);
                decode(r,charset,job_names,it.job[k],it.job_name[k].data(),name_cap);
            }
        }
        shown_id=want;item=it;++version;
    }
};

// ---- layout -------------------------------------------------------------------
struct Layout {
    Rect main;     // DS lower screen (list + shop scene), at the left
    Rect panel;    // detail panel (screen px), k x (pw x ph)
    int k=0,pw=0,ph=0;
    bool ok() const{return panel.w>0;}
};
constexpr int panel_min_w=110,panel_min_h=150; // v0.4: room for the DS words ("Resistance")
// v0.4 (owner, 2026-11-30): the play screen keeps its size (it fills the window's height: no black
// bands). The panel beside it is as tall and always panel_page_h DS pixels high, scaled to that
// height like the play screen (owner: "why did we not use this version" - the 1280x720 look at
// every window size, not a bigger grid with empty space). Its width is what fits at that scale,
// at least panel_two_column_w so the Unit Info page fits in two columns. 1280x720: 192 x 320 at
// exactly 2x; 1616x909: 191 x 320 at about 2.5x. Narrower windows keep the earlier grid.
constexpr int panel_two_column_w=184,panel_page_h=320,panel_page_max_w=200;
inline Layout layout(int w,int h){
    Layout L;
    w=std::max(0,w);h=std::max(0,h);
    const int margin=std::max(0,h/50);
    const int want=w*30/100; // the panel takes about 30% of the width beside a 4:3 play screen
    L.main=viewer_layout::fit(0,0,std::max(0,w-want-3*margin),h);
    L.main.x=margin;
    if(L.main.h<=0)return L;
    const int x=L.main.x+L.main.w+margin,room=std::max(0,w-x-margin);
    // The page's own size, scaled to the play screen's height (room * panel_page_h / main.h DS pixels wide).
    const int fit_w=static_cast<int>(static_cast<int64_t>(room)*panel_page_h/L.main.h);
    if(fit_w>=panel_two_column_w && L.main.h>=panel_page_h){ // never below 1:1 (tiny windows keep the earlier grid)
        L.pw=std::min(fit_w,panel_page_max_w);L.ph=panel_page_h;
        L.k=std::max(1,(L.main.h+panel_page_h/2)/panel_page_h); // nearest whole scale (for reference only)
        L.panel={x,L.main.y,static_cast<int>(static_cast<int64_t>(L.pw)*L.main.h/panel_page_h),L.main.h};
        return L;
    }
    const int coarse=std::max(1,(L.main.h*3+384)/(4*screen_h));
    L.k=coarse;
    L.pw=std::max(0,room/L.k);
    L.ph=std::max(0,L.main.h/L.k);
    if(L.pw<panel_min_w || L.ph<panel_min_h){ // too small: no panel, the play view stays as it is
        L.main=viewer_layout::fit(0,0,w,h);L.k=L.pw=L.ph=0;return L;
    }
    L.pw=std::min(L.pw,200);
    L.panel={x,L.main.y,L.pw*L.k,L.ph*L.k};
    return L;
}
// Window point -> panel? (the panel is not a touch area)
inline bool in_panel(const Layout& L,int x,int y){return L.panel.contains(x,y);}

// ---- newly drawn pixel font (game-style: light glyph, dark drop shadow) ------
// 7-pixel caps, 2-pixel descenders; '#' = ink. Width = row length.
struct Glyph {char c;const char* row[9];};
constexpr Glyph glyphs[]={
    {'A',{".###.","#...#","#...#","#####","#...#","#...#","#...#"}},
    {'B',{"####.","#...#","#...#","####.","#...#","#...#","####."}},
    {'C',{".###.","#...#","#....","#....","#....","#...#",".###."}},
    {'D',{"####.","#...#","#...#","#...#","#...#","#...#","####."}},
    {'E',{"#####","#....","#....","####.","#....","#....","#####"}},
    {'F',{"#####","#....","#....","####.","#....","#....","#...."}},
    {'G',{".###.","#...#","#....","#.###","#...#","#...#",".####"}},
    {'H',{"#...#","#...#","#...#","#####","#...#","#...#","#...#"}},
    {'I',{"###",".#.",".#.",".#.",".#.",".#.","###"}},
    {'J',{"..###","...#.","...#.","...#.","...#.","#..#.",".##.."}},
    {'K',{"#...#","#..#.","#.#..","##...","#.#..","#..#.","#...#"}},
    {'L',{"#....","#....","#....","#....","#....","#....","#####"}},
    {'M',{"#...#","##.##","#.#.#","#.#.#","#...#","#...#","#...#"}},
    {'N',{"#...#","##..#","#.#.#","#..##","#...#","#...#","#...#"}},
    {'O',{".###.","#...#","#...#","#...#","#...#","#...#",".###."}},
    {'P',{"####.","#...#","#...#","####.","#....","#....","#...."}},
    {'Q',{".###.","#...#","#...#","#...#","#.#.#","#..#.",".##.#"}},
    {'R',{"####.","#...#","#...#","####.","#.#..","#..#.","#...#"}},
    {'S',{".####","#....","#....",".###.","....#","....#","####."}},
    {'T',{"#####","..#..","..#..","..#..","..#..","..#..","..#.."}},
    {'U',{"#...#","#...#","#...#","#...#","#...#","#...#",".###."}},
    {'V',{"#...#","#...#","#...#","#...#","#...#",".#.#.","..#.."}},
    {'W',{"#...#","#...#","#...#","#.#.#","#.#.#","##.##","#...#"}},
    {'X',{"#...#","#...#",".#.#.","..#..",".#.#.","#...#","#...#"}},
    {'Y',{"#...#","#...#",".#.#.","..#..","..#..","..#..","..#.."}},
    {'Z',{"#####","....#","...#.","..#..",".#...","#....","#####"}},
    {'a',{".....",".....",".###.","....#",".####","#...#",".####"}},
    {'b',{"#....","#....","####.","#...#","#...#","#...#","####."}},
    {'c',{"....","....",".###","#...","#...","#...",".###"}},
    {'d',{"....#","....#",".####","#...#","#...#","#...#",".####"}},
    {'e',{".....",".....",".###.","#...#","#####","#....",".###."}},
    {'f',{"..##",".#..","####",".#..",".#..",".#..",".#.."}},
    {'g',{".....",".....",".####","#...#","#...#",".####","....#","....#",".###."}},
    {'h',{"#....","#....","####.","#...#","#...#","#...#","#...#"}},
    {'i',{"#",".","#","#","#","#","#"}},
    {'j',{"..#","...","..#","..#","..#","..#","..#","#.#",".#."}},
    {'k',{"#...","#...","#..#","#.#.","##..","#.#.","#..#"}},
    {'l',{"#","#","#","#","#","#","#"}},
    {'m',{".....",".....","####.","#.#.#","#.#.#","#.#.#","#.#.#"}},
    {'n',{"....","....","###.","#..#","#..#","#..#","#..#"}},
    {'o',{".....",".....",".###.","#...#","#...#","#...#",".###."}},
    {'p',{"....","....","###.","#..#","#..#","###.","#...","#...","#..."}},
    {'q',{"....","....",".###","#..#","#..#",".###","...#","...#","...#"}},
    {'r',{"...","...","#.#","##.","#..","#..","#.."}},
    {'s',{"....","....",".###","#...",".##.","...#","###."}},
    {'t',{".#..",".#..","####",".#..",".#..",".#..","..##"}},
    {'u',{"....","....","#..#","#..#","#..#","#..#",".###"}},
    {'v',{".....",".....","#...#","#...#","#...#",".#.#.","..#.."}},
    {'w',{".....",".....","#...#","#...#","#.#.#","#.#.#",".#.#."}},
    {'x',{"....","....","#..#","#..#",".##.","#..#","#..#"}},
    {'y',{"....","....","#..#","#..#","#..#",".###","...#","...#","###."}},
    {'z',{"....","....","####","...#",".##.","#...","####"}},
    {'0',{".###.","#...#","#..##","#.#.#","##..#","#...#",".###."}},
    {'1',{".#.","##.",".#.",".#.",".#.",".#.","###"}},
    {'2',{".###.","#...#","....#","...#.","..#..",".#...","#####"}},
    {'3',{"####.","....#","....#",".###.","....#","....#","####."}},
    {'4',{"...#.","..##.",".#.#.","#..#.","#####","...#.","...#."}},
    {'5',{"#####","#....","####.","....#","....#","#...#",".###."}},
    {'6',{".###.","#....","#....","####.","#...#","#...#",".###."}},
    {'7',{"#####","....#","...#.","..#..",".#...",".#...",".#..."}},
    {'8',{".###.","#...#","#...#",".###.","#...#","#...#",".###."}},
    {'9',{".###.","#...#","#...#",".####","....#","....#",".###."}},
    {' ',{"...","...","...","...","...","...","..."}},
    {'+',{".....","..#..","..#..","#####","..#..","..#..","....."}},
    {'-',{"...","...","...","###","...","...","..."}},
    {'.',{".",".",".",".",".",".","#"}},
    {',',{"..","..","..","..","..",".#",".#","#."}},
    {'\'',{"#","#",".",".",".",".","."}},
    {'"',{"#.#","#.#","...","...","...","...","..."}},
    {'(',{".#","#.","#.","#.","#.","#.",".#"}},
    {')',{"#.",".#",".#",".#",".#",".#","#."}},
    {'/',{"....#","...#.","...#.","..#..",".#...",".#...","#...."}},
    {':',{".","#",".",".",".","#","."}},
    {'!',{"#","#","#","#","#",".","#"}},
    {'?',{".###.","#...#","...#.","..#..","..#..",".....","..#.."}},
    {'&',{".##..","#..#.","#.#..",".#...","#.#.#","#..#.",".##.#"}},
};
constexpr int glyph_rows=9,line_h=10;
inline const Glyph* glyph(char c){
    for(const Glyph& g:glyphs)if(g.c==c)return &g;
    for(const Glyph& g:glyphs)if(g.c=='?')return &g;
    return nullptr;
}
inline int glyph_w(const Glyph* g){return g && g->row[0]?static_cast<int>(std::strlen(g->row[0])):0;}
inline int text_w(const char* s){
    int w=0;for(;s && *s;++s)w+=glyph_w(glyph(*s))+1;
    return w>0?w:0;
}

// v0.4 (owner): the game's soft edge fade inside a Canvas::frame() panel (outline, rim, then the fill at
// inset 2), with the panel's own fill and rim colours (dev_ui_fade.hpp).
inline void frame_fade(uint32_t* out,int pw,int ph,uint32_t fill,uint32_t rim){
    dev_ui_fade::apply(out,pw,ph,fill,rim,2,[&](int x,int y,int k){return dev_ui_fade::rounded_inside(x,y,pw,ph,0,k);});
}

// ---- the shop's colours (sampled from the Buy list) --------------------------
constexpr uint32_t c_outer=0x101028,c_rim=0xb66141,c_rim_shade=0x552424,c_fill=0x7d3420,
                   c_bar=0x4d1c1c,c_bar_text=0xc78665,c_text=0xdfd7cf,c_bright=0xffffef,
                   c_shadow=0x3c1c1c,c_gold=0xffef6d,c_line=0x9e553c,c_dim=0xc78665,c_accent=0xf7961c,
                   c_button=0xe7a634,c_button_light=0xffcf55,c_badge=0xffffef;

// Newly drawn 7x7 element icons; letters pick colours per icon.
struct Icon {const char* row[7];uint32_t a,b,c;};
constexpr Icon element_icon[9]={
    {{"","","","","","",""},0,0,0},
    {{"...a...","..aa...","..aba..",".abbba.",".abcba.",".abcba.","..aaa.."},0xd73c1c,0xf7961c,0xffef6d}, // fire
    {{"..aaa..",".a...a.","....a..","aaaaa..","......b",".bbbbb.","......."},0x45c78a,0x86e7ae,0}, // wind
    {{"...a...","..aba..",".abbba.","abbcbba","abbbbba",".aaaaa.","......."},0x6d4520,0xae7d41,0xdfae65}, // earth
    {{"...a...","..aba..",".abbba.","abbbbba","abcbbba",".abbba.","..aaa.."},0x1c4dae,0x3c8edf,0xdff7ff}, // water
    {{"...a...","a..a..a",".aaba..","aabcbaa","..aba..","a..a..a","...a..."},0x7dc7ef,0xbee7ff,0xffffff}, // ice
    {{"....aa.","...aa..","..aa...",".abbbb.","...aa..","..aa...",".a....."},0xdfae1c,0xffef6d,0}, // lightning
    {{"...a...","...a...","aabcbaa","...a...","...a...","...a...","......."},0xdfc76d,0xfff7be,0xffffff}, // holy
    {{"..aaa..",".abbba.","abbcbba","abccbba","abbbbba",".abbba.","..aaa.."},0x241030,0x6d3c8e,0xae7dcf}, // dark
};

// v0.4 (owner: keep the original screens' icons): the ability-type tag the DS
// shows before each ability. Ability IDs below 822 are action abilities (the
// 822-row ability table); 822-850 are reactions (Reflex 826, Counter 829) and
// 851+ passives (Turbo MP 855, Shieldbearer 867), per the game's ability-name
// list (message group 3) and sysdata member 4's size.
enum AbilityKind {a_ability=1,r_ability=2,p_ability=3};
inline int ability_kind(int id){return id<822?a_ability:id<=850?r_ability:p_ability;}
// Newly drawn tags (9 x 9): an arrow-tag in the type's colour with its letter.
struct Tag {char letter;uint32_t fill,dark,light,ink;};
constexpr Tag ability_tag[4]={{' ',0,0,0,0},{'A',0x41a228,0x086120,0x92cb10,0xdbfb82},
                              {'R',0xc73c1c,0x6d1408,0xef7d45,0xffdf9e},{'P',0x2c6dcf,0x0c2c6d,0x5d9eef,0xd7efff}};
constexpr const char* tag_shape[9]={"#######..","########.","#########","#########","#########","#########","#########","########.","#######.."};

// ---- the game's item icons (v0.4, owner: "extract them from our game") ------------
// Not in the repository or the download: tools/make_widescreen_assets.py copies the
// two icon sheets (menu/icon_rom/itemicon00/01.pak: 256 icons each, 16x16, 4 bits per
// pixel, low half first) and their three palettes (itemicon.plt, BGR555, colour 0
// transparent) from the player's own cartridge dump into the private asset file.
// Item n < 256 uses icon n of the first sheet, n >= 256 icon n-256 of the second.
constexpr int icon_size=16,icon_bytes=128,icon_count=512,icon_palettes=3;
struct ItemIcons {
    std::vector<uint8_t> sheet;             // icon_count * icon_bytes
    std::array<uint32_t,icon_palettes*16> rgb{}; // 0x00RRGGBB
    bool ok() const{return sheet.size()==static_cast<size_t>(icon_count*icon_bytes);}
    bool set(const uint8_t* icons,size_t n,const uint8_t* pal,size_t pn){
        sheet.clear();
        if(!icons || !pal || n!=static_cast<size_t>(icon_count*icon_bytes) || pn!=icon_palettes*32u)return false;
        for(size_t k=0;k<rgb.size();++k){
            const unsigned c=static_cast<unsigned>(pal[2*k]|pal[2*k+1]<<8);
            auto ch=[&](int s){const unsigned v=(c>>s)&31u;return (v<<3)|(v>>2);};
            rgb[k]=ch(0)<<16|ch(5)<<8|ch(10);
        }
        sheet.assign(icons,icons+n);
        return true;
    }
    // Colour index (0 = transparent) of item `id`'s icon at (x, y).
    int at(int id,int x,int y) const{
        if(!ok() || id<1 || id>=icon_count || x<0 || y<0 || x>=icon_size || y>=icon_size)return 0;
        const uint8_t b=sheet[static_cast<size_t>(id*icon_bytes+y*8+x/2)];
        return x&1?b>>4:b&15;
    }
};
// Which of the three palettes an item's icon uses is the game's choice per item
// (steel, bronze, wood/leather: Bronze Helm and X-Potion bronze, Rod and Hi-Potion
// wood) and is not in any data table found so far. The game draws the selected
// item's icon in its Buy/Sell list (x 13, rows 17 apart from y 37), so the viewer
// learns each item's palette there by matching the icon in the three palettes; an
// item not yet seen in a shop list uses the steel palette, the most common.
constexpr int list_icon_x=13,list_icon_y=37,list_row_h=17,list_rows=6;
// `tolerance` (per channel): 0 = the 5-bit colours equal; the Unit Info Item List blends its highlighted
// row a little into its icons (Shortsword on the cursor row: ~5 per channel; other palettes differ by 70+).
inline bool icon_at(const uint32_t* lower,const ItemIcons& icons,int id,int pal,int sx,int sy,int tolerance=0){
    int opaque=0;
    for(int y=0;y<icon_size;++y)for(int x=0;x<icon_size;++x){
        const int v=icons.at(id,x,y);
        if(!v)continue;
        const uint32_t want=icons.rgb[static_cast<size_t>(pal*16+v)],got=lower[(sy+y)*screen_w+sx+x];
        if(!tolerance){if(((want^got)&0xf8f8f8u)!=0)return false;}
        else for(int sh=0;sh<24;sh+=8)if(std::abs(static_cast<int>((want>>sh)&255u)-static_cast<int>((got>>sh)&255u))>tolerance)return false;
        ++opaque;
    }
    return opaque>=8;
}
// v0.4: the Unit Info menu's Item List draws its row icons at x 30, rows 18 apart from y 39 (966-81).
constexpr int unit_list_icon_x=30,unit_list_icon_y=39,unit_list_row_h=18,unit_list_rows=5,unit_list_tolerance=16;
// The Unit Info page (upper screen) draws each equipped item's icon at x 138, rows
// 16 apart from y 15, in the menu's own shades of the same palettes: the icon's
// shape must match exactly (each colour index one screen colour) and the nearest of
// the three palettes must be clearly nearer than the next. -1 = not this icon / unsure.
constexpr int menu_icon_x=138,menu_icon_y=15,menu_row_h=16;
inline int nearest_palette(const uint32_t* screen,const ItemIcons& icons,int id,int sx,int sy){
    if(!screen || !icons.ok() || sx<0 || sy<0 || sx+icon_size>screen_w || sy+icon_size>192)return -1;
    std::array<int64_t,16> seen{};seen.fill(-1);
    int opaque=0,kinds=0;
    for(int y=0;y<icon_size;++y)for(int x=0;x<icon_size;++x){
        const int v=icons.at(id,x,y);
        if(!v)continue;
        const uint32_t c=screen[(sy+y)*screen_w+sx+x]&0xf8f8f8u;
        if(seen[static_cast<size_t>(v)]<0){seen[static_cast<size_t>(v)]=c;++kinds;}
        else if(seen[static_cast<size_t>(v)]!=static_cast<int64_t>(c))return -1;
        ++opaque;
    }
    if(opaque<8 || kinds<2)return -1;
    std::array<int64_t,icon_palettes> d{};
    for(int p=0;p<icon_palettes;++p)for(int v=1;v<16;++v){
        if(seen[static_cast<size_t>(v)]<0)continue;
        const uint32_t a=static_cast<uint32_t>(seen[static_cast<size_t>(v)]),b=icons.rgb[static_cast<size_t>(p*16+v)]&0xf8f8f8u;
        for(int s=0;s<24;s+=8){const int64_t e=static_cast<int64_t>((a>>s)&255u)-static_cast<int64_t>((b>>s)&255u);d[static_cast<size_t>(p)]+=e*e;}
    }
    int best=0;for(int p=1;p<icon_palettes;++p)if(d[static_cast<size_t>(p)]<d[static_cast<size_t>(best)])best=p;
    for(int p=0;p<icon_palettes;++p)
        if(p!=best && d[static_cast<size_t>(p)]!=d[static_cast<size_t>(best)] && d[static_cast<size_t>(best)]*2>d[static_cast<size_t>(p)])return -1;
    return best;
}
// ---- the Unit Info page's own sprites (v0.4, owner: "use the real icons", portrait) ----------
// tools/make_widescreen_assets.py copies, from the player's own cartridge dump, the sprite tiles the
// game loads for its Unit Info page (menu/nc_rom/us/nc.pak, 512 tiles of 8x8, 4 bits per pixel) and
// their 16 palettes, exactly as the game puts them in video memory (checked tile by tile against the
// page's video memory, Moorabella, Luso and Adelle). Never in the repository or the download.
constexpr int page_art_tiles=512,page_art_tile_bytes=32,page_art_palettes=16;
struct PageArt {
    std::vector<uint8_t> tiles;                          // page_art_tiles * 32
    std::array<uint32_t,page_art_palettes*16> rgb{};     // 0x00RRGGBB
    bool ok() const{return tiles.size()==static_cast<size_t>(page_art_tiles*page_art_tile_bytes);}
    bool set(const uint8_t* t,size_t tn,const uint8_t* pal,size_t pn){
        tiles.clear();
        if(!t || !pal || tn!=static_cast<size_t>(page_art_tiles*page_art_tile_bytes) || pn!=page_art_palettes*32u)return false;
        for(size_t k=0;k<rgb.size();++k){
            const unsigned c=static_cast<unsigned>(pal[2*k]|pal[2*k+1]<<8);
            auto ch=[&](int sh){const unsigned v=(c>>sh)&31u;return (v<<3)|(v>>2);};
            rgb[k]=ch(0)<<16|ch(5)<<8|ch(10);
        }
        tiles.assign(t,t+tn);
        return true;
    }
    // Colour index (0 = transparent) of a w-wide sprite starting at `tile` (tiles in rows, as the game maps them).
    int at(int tile,int w,int x,int y) const{
        if(!ok() || x<0 || y<0)return 0;
        const int t=tile+(y/8)*(w/8)+x/8;
        if(t<0 || t>=page_art_tiles)return 0;
        const uint8_t b=tiles[static_cast<size_t>(t*page_art_tile_bytes+(y%8)*4+(x%8)/2)];
        return x&1?b>>4:b&15;
    }
};
// The page's sprites used by the panel (tile, width, height, palette), as the game draws them.
struct PageSprite {int tile,w,h,pal;};
constexpr PageSprite sprite_tag_a{188,16,16,14},sprite_tag_r{192,16,16,14},sprite_tag_p{196,16,16,13},
                     sprite_equipment_1{35,32,8,2},sprite_equipment_2{39,32,8,2},
                     sprite_abilities_1{43,32,8,2},sprite_abilities_2{47,32,8,2},
                     sprite_empty_slot{67,16,16,11},sprite_silhouette{200,32,32,3};
// The medallion's head by the unit's race (the job table's race byte, see viewer_fitting_room::job_race):
// the game's sheet has eight heads in a row, 16 tiles apart, in its race order - 1 Hume, 2 Bangaa,
// 3 Nu Mou, 4 Viera, 5 Moogle, 6 Seeq, 7 Gria, then one for every monster (races 10 and up).
// Checked on the game's own page: Hume for Luso and Adelle, the monster head for an Antlion.
inline PageSprite race_silhouette(int race){
    const int k=race>=1 && race<=7?race-1:race>=8?7:0; // unknown (0): the Hume head, as before
    return {sprite_silhouette.tile+16*k,sprite_silhouette.w,sprite_silhouette.h,sprite_silhouette.pal};
}
struct IconMemory {
    std::array<int8_t,icon_count> pal{};
    IconMemory(){pal.fill(-1);}
    int get(int id) const{return id>0 && id<icon_count && pal[static_cast<size_t>(id)]>=0?pal[static_cast<size_t>(id)]:0;}
    bool known(int id) const{return id>0 && id<icon_count && pal[static_cast<size_t>(id)]>=0;}
    // Look for item `id` in the list rows of the lower screen; true when learned.
    bool learn(const uint32_t* lower,const ItemIcons& icons,int id){
        if(!lower || !icons.ok() || id<1 || id>=icon_count)return false;
        for(int row=0;row<list_rows;++row)
            for(int p=0;p<icon_palettes;++p)
                if(icon_at(lower,icons,id,p,list_icon_x,list_icon_y+row*list_row_h)){pal[static_cast<size_t>(id)]=static_cast<int8_t>(p);return true;}
        for(int row=0;row<unit_list_rows;++row) // the Unit Info Item List's rows
            for(int p=0;p<icon_palettes;++p)
                if(icon_at(lower,icons,id,p,unit_list_icon_x,unit_list_icon_y+row*unit_list_row_h,unit_list_tolerance)){pal[static_cast<size_t>(id)]=static_cast<int8_t>(p);return true;}
        return false;
    }
    // Unit Info: the equipped items (`equipment[k]` in row k; 0 = empty), not yet learned in a shop.
    int learn_menu(const uint32_t* upper,const ItemIcons& icons,const int* equipment,int n){
        int learned=0;
        for(int k=0;k<n && equipment;++k){
            const int id=equipment[k];
            if(id<1 || id>=icon_count || known(id))continue;
            const int p=nearest_palette(upper,icons,id,menu_icon_x,menu_icon_y+k*menu_row_h);
            if(p>=0){pal[static_cast<size_t>(id)]=static_cast<int8_t>(p);++learned;}
        }
        return learned;
    }
};

// ---- panel content --------------------------------------------------------------
enum class Kind : uint8_t {bar,title,stat,element,ability,job,note};
struct Row {Kind kind=Kind::note;const char* text="";char value[8]{};int icon=0,pal=0;};
struct Content {std::array<Row,24> row{};int n=0;void add(const Row& r){if(n<static_cast<int>(row.size()))row[static_cast<size_t>(n++)]=r;}};
// Buy has no wearer to compare against (the fitting room does that), so the
// panel lists what the item itself adds: only fields that are not zero, each
// with its direction and amount, plus its element and the abilities it teaches.
// `with_icon`: the title row carries the item's icon (`pal` = its palette).
inline Content build(const Item& it,bool with_icon=false,int pal=0){
    Content c;
    if(!it.ok)return c;
    c.add({Kind::bar,"ITEM"});
    {Row t{Kind::title,it.name[0]?it.name:"?"};if(with_icon){t.icon=it.id;t.pal=pal;}c.add(t);}
    if(it.plain)return c; // the game's ITEM page shows only these for a non-equipment item
    c.add({Kind::bar,"EFFECTS"});
    int shown=0;
    for(int s=0;s<stat_count;++s){
        const int order[stat_count]={move,jump,evasion,speed,attack,defense,magick,resistance}; // the game's order (its item page)
        const int v=it.stat[static_cast<size_t>(order[s])];
        if(v==0)continue;
        Row r{Kind::stat,stat_label[order[s]]};
        r.value[0]='+';
        int n=1;char d[6];int k=0;int t=v;do{d[k++]=static_cast<char>('0'+t%10);t/=10;}while(t && k<5);
        while(k)r.value[n++]=d[--k];
        r.value[n]=0;
        c.add(r);++shown;
    }
    if(!shown)c.add({Kind::note,"No stat changes"});
    if(it.element){Row r{Kind::element,element_name[it.element]};r.icon=it.element;c.add(r);}
    c.add({Kind::bar,"ABILITIES"});
    if(!it.ability_count)c.add({Kind::note,"Teaches none"});
    // One line per ability, the jobs that learn it under it (a shield can
    // teach the same ability to three jobs; a rod three spells to one job).
    for(int k=0;k<it.ability_count;++k){
        bool seen=false;
        for(int j=0;j<k;++j)seen|=it.ability[static_cast<size_t>(j)]==it.ability[static_cast<size_t>(k)];
        if(seen)continue;
        {Row ar{Kind::ability,it.ability_name[static_cast<size_t>(k)][0]?it.ability_name[static_cast<size_t>(k)].data():"?"};
         ar.icon=ability_kind(it.ability[static_cast<size_t>(k)]);c.add(ar);}
        for(int j=k;j<it.ability_count;++j)
            if(it.ability[static_cast<size_t>(j)]==it.ability[static_cast<size_t>(k)] && it.job_name[static_cast<size_t>(j)][0])
                c.add({Kind::job,it.job_name[static_cast<size_t>(j)].data()});
    }
    return c;
}
// Height of the content at a spacing level: 0 normal, 1 tight, 2 jobs folded away.
inline int content_h(const Content& c,int level){
    int h=4;
    for(int i=0;i<c.n;++i){
        const Kind k=c.row[static_cast<size_t>(i)].kind;
        if(level>=2 && k==Kind::job)continue;
        h+=k==Kind::bar?(level?11:13):k==Kind::title?(c.row[static_cast<size_t>(i)].icon?(level?17:18):(level?11:13)):(level?9:line_h);
    }
    return h;
}
inline int fit_level(const Content& c,int ph){
    for(int level=0;level<2;++level)if(content_h(c,level)<=ph)return level;
    return 2;
}

// ---- shared painting (the shop panel and the fitting-room panel) ------------
// Draws into `out` (pw x ph, 0x00RRGGBB, row stride pw); everything is clipped.
struct Canvas {
    uint32_t* out=nullptr;int pw=0,ph=0;
    bool ok() const{return out && pw>0 && ph>0;}
    void put(int x,int y,uint32_t v) const{if(x>=0 && y>=0 && x<pw && y<ph)out[y*pw+x]=v;}
    void box(int x,int y,int w,int h,uint32_t v) const{for(int j=y;j<y+h;++j)for(int i=x;i<x+w;++i)put(i,j,v);}
    // Text with the game-style drop shadow; past `right_limit` a dot shows that it continues.
    void text(int x,int y,const char* s,uint32_t ink,int right_limit,bool shadow=true) const{
        for(;s && *s;++s){
            const Glyph* g=glyph(*s);const int gw=glyph_w(g);
            if(x+gw>right_limit){
                put(x,y+6,ink);if(shadow)put(x+1,y+7,c_shadow);break;
            }
            for(int j=0;j<glyph_rows;++j){const char* row=g->row[j];if(!row)break;
                for(int i=0;row[i];++i)if(row[i]=='#' && shadow){put(x+i+1,y+j+1,c_shadow);}}
            for(int j=0;j<glyph_rows;++j){const char* row=g->row[j];if(!row)break;
                for(int i=0;row[i];++i)if(row[i]=='#')put(x+i,y+j,ink);}
            x+=gw+1;
        }
    }
    // Frame: dark outline, light rim top/left, shaded rim bottom/right, warm
    // fill, corners cut by one pixel like the game's panels.
    void frame() const{
        box(0,0,pw,ph,c_outer);
        box(1,1,pw-2,ph-2,c_rim);
        box(2,ph-2,pw-3,1,c_rim_shade);box(pw-2,2,1,ph-3,c_rim_shade);
        box(2,2,pw-4,ph-4,c_fill);
        for(int cx:{0,pw-1})for(int cy:{0,ph-1})put(cx,cy,0);
        for(int cx:{1,pw-2})for(int cy:{1,ph-2})put(cx,cy,c_outer);
    }
    // Controls at the foot: a gold button bar with newly drawn A / B badges.
    // Returns the bar's top row.
    int foot(const char* a_label) const{
        const int foot=ph-18;
        box(3,foot,pw-6,14,c_outer);box(4,foot+1,pw-8,12,c_button);box(4,foot+1,pw-8,1,c_button_light);
        put(3,foot,c_fill);put(pw-4,foot,c_fill);put(3,foot+13,c_fill);put(pw-4,foot+13,c_fill);
        auto badge=[&](int x,char letter){
            static constexpr const char* disc[11]={"...#####...","..#######..",".#########.","###########","###########","###########","###########","###########",".#########.","..#######..","...#####..."};
            for(int j=0;j<11;++j)for(int i=0;i<11;++i)if(disc[j][i]=='#')put(x+i,foot+1+j,c_badge);
            const Glyph* g=glyph(letter);
            for(int j=0;j<7 && g && g->row[j];++j)for(int i=0;g->row[j][i];++i)if(g->row[j][i]=='#')put(x+3+i,foot+3+j,c_outer);
        };
        badge(6,'A');text(19,foot+3,a_label,c_outer,pw/2,false);
        badge(pw/2+2,'B');text(pw/2+15,foot+3,"Back",c_outer,pw-6,false);
        return foot;
    }
    void bar(int y,const char* t,const char* right=nullptr) const{
        box(3,y,pw-6,10,c_bar);box(3,y+10,pw-6,1,c_line);
        text(5,y+1,t,c_bar_text,pw-5);
        if(right)text(pw-5-text_w(right)+1,y+1,right,c_bar_text,pw-4);
    }
    void bullet(int x,int y) const{put(x,y+3,c_accent);put(x+1,y+3,c_accent);put(x,y+4,c_accent);put(x+1,y+4,c_accent);}
    // The ability-type tag (A / R / P), newly drawn in the game's tag shape.
    void tag(int x,int y,int type) const{
        if(type<1 || type>3)return;
        const Tag& t=ability_tag[type];
        for(int j=0;j<9;++j)for(int i=0;tag_shape[j][i];++i)if(tag_shape[j][i]=='#'){
            const bool edge=j==0 || j==8 || i==0 || !tag_shape[j][i+1] || tag_shape[j][i+1]=='.';
            put(x+i,y+j-1,edge?t.dark:(j<=2?t.light:t.fill));
        }
        const Glyph* g=glyph(t.letter);
        for(int j=0;j<7 && g && g->row[j];++j)for(int i=0;g->row[j][i];++i)if(g->row[j][i]=='#')put(x+2+i,y+j,t.ink);
    }
    // A job as the game's blue chip with gold lettering.
    void chip(int x,int y,const char* name,int right) const{
        const int w=std::min(text_w(name)+5,right-x);
        if(w<6)return;
        box(x+1,y-1,w-2,1,0x101850);box(x+1,y+8,w-2,1,0x101850);box(x,y,1,8,0x101850);box(x+w-1,y,1,8,0x101850);
        box(x+1,y,w-2,8,0x2c41c7);box(x+1,y,w-2,1,0x4d6def);
        text(x+3,y+1,name,c_gold,x+w-2,false);
    }
    // The game's item icon (16 x 16) in one of its palettes.
    // One of the game's page sprites (PageArt), at its own size.
    void sprite(int x,int y,const PageArt& art,const PageSprite& s) const{
        for(int j=0;j<s.h;++j)for(int i=0;i<s.w;++i){
            const int v=art.at(s.tile,s.w,i,j);
            if(v)put(x+i,y+j,art.rgb[static_cast<size_t>(s.pal*16+v)]);
        }
    }
    void item_icon(int x,int y,const ItemIcons& icons,int id,int pal) const{
        pal=pal>=0 && pal<icon_palettes?pal:0;
        for(int j=0;j<icon_size;++j)for(int i=0;i<icon_size;++i){
            const int v=icons.at(id,i,j);
            if(v)put(x+i,y+j,icons.rgb[static_cast<size_t>(pal*16+v)]);
        }
    }
    void element(int x,int y,int e) const{
        const Icon& ic=element_icon[e>=0 && e<=8?e:0];
        for(int j=0;j<7;++j)for(int k=0;ic.row[j][k];++k){
            const char ch=ic.row[j][k];
            if(ch!='.')put(x+k,y+j,ch=='a'?ic.a:ch=='b'?ic.b:ic.c);
        }
    }
};

// The Unit Info menu's colours for the panel: the shop panel's frame, bars and shading in the
// colours of the game's own Unit Info page (sampled from its upper screen: outline 182038, rim
// 61FBFB, header bars 1859BA, dark field 004979, teal rule 08B2B2). Text, values, the gold A/B bar
// and the green/red differences keep their colours, so both panels read the same way.
constexpr std::array<std::array<uint32_t,2>,8> unit_info_colours{{
    {c_outer,0x182038},{c_rim,0x61fbfb},{c_rim_shade,0x083869},
    {c_fill,0x004979},{c_bar,0x1859ba},{c_bar_text,0x9fe3f3},
    {c_line,0x08b2b2},{c_shadow,0x002830}}};
inline uint32_t unit_info_colour(uint32_t v){
    for(const auto& m:unit_info_colours)if(v==m[0])return m[1];
    return v;
}
// Draw the panel into `out` (pw x ph, 0x00RRGGBB, row stride pw).
// `unit_list` (v0.4): the Unit Info menu's Item List: the game's own (B) tab and Item Info are on its
// lower screen and A does nothing there, so no A/B bar; the panel in the Unit Info colours.
inline void render(const Content& c,uint32_t* out,int pw,int ph,Mode mode=Mode::unknown,const ItemIcons* icons=nullptr,bool unit_list=false){
    const Canvas cv{out,pw,ph};
    if(!cv.ok())return;
    cv.frame();
    const int foot=unit_list?ph-4:cv.foot(mode==Mode::sell?"Sell":mode==Mode::buy?"Buy":"Select");
    int icon_x=-1,icon_y=-1,icon_id=0,icon_pal=0;
    const int level=fit_level(c,foot-4);
    int y=4;
    const int left=5,right=pw-5;
    for(int i=0;i<c.n;++i){
        const Row& r=c.row[static_cast<size_t>(i)];
        if(level>=2 && r.kind==Kind::job)continue;
        const bool icon=r.kind==Kind::title && r.icon && icons && icons->ok();
        const int step=icon?(level?17:18):r.kind==Kind::bar||r.kind==Kind::title?(level?11:13):(level?9:line_h);
        if(y+step>foot-1)break;
        switch(r.kind){
        case Kind::bar:cv.bar(y,r.text);break;
        case Kind::title:
            if(icon){cv.item_icon(left,y+1,*icons,r.icon,r.pal);icon_x=left;icon_y=y+1;icon_id=r.icon;icon_pal=r.pal;cv.text(left+19,y+5,r.text,c_bright,right);}
            else cv.text(left,y+2,r.text,c_bright,right);
            break;
        case Kind::stat:{
            cv.text(left+2,y,r.text,c_text,right);
            const int vw=text_w(r.value);
            cv.text(right-vw,y,r.value,c_gold,right+1);break;
        }
        case Kind::element:{
            cv.element(left+2,y,r.icon);
            cv.text(left+12,y,"Element",c_text,right);
            const int vw=text_w(r.text);
            cv.text(right-vw,y,r.text,c_gold,right+1);break;
        }
        case Kind::ability:
            if(r.icon){cv.tag(left,y,r.icon);cv.text(left+11,y,r.text,c_bright,right);}
            else{cv.bullet(left+1,y);cv.text(left+5,y,r.text,c_bright,right);}
            break;
        case Kind::job:cv.chip(left+11,y,r.text,right);break;
        case Kind::note:cv.text(left+2,y,r.text,c_dim,right);break;
        }
        y+=step;
    }
    // Comparisons with a unit's equipment belong to the fitting room; say so when there is room.
    if(!unit_list && y+2*(line_h)+2<=foot-1){
        cv.text(left+2,foot-2*line_h-1,"Fitting Room:",c_dim,right);
        cv.text(left+2,foot-line_h-1,"compare on a unit",c_dim,right);
    }
    if(unit_list){
        // The Unit Info colours everywhere, then the item's icon again on top in the game's own colours
        // (its transparent pixels show the panel: the shop's brown no longer stays behind it).
        for(size_t i=0,n=static_cast<size_t>(pw)*static_cast<size_t>(ph);i<n;++i)out[i]=unit_info_colour(out[i]);
        if(icon_x>=0)cv.item_icon(icon_x,icon_y,*icons,icon_id,icon_pal);
    }
    // The game's soft edge inside the frame (owner), in this panel's colours.
    frame_fade(out,pw,ph,unit_list?unit_info_colour(c_fill):c_fill,unit_list?unit_info_colour(c_rim):c_rim);
}

} // namespace viewer_shop
