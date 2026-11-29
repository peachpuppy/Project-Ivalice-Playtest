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
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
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
enum class Mode { unknown,buy,sell };
struct Visit {uint32_t list=0; Mode mode=Mode::unknown;};
inline Visit merchant_visit(const Ram& r,uint32_t previous_list){
    const uint32_t list=r.u32(list_ptr_addr);
    if((list&3u) || !r.ok(list,10))return {};
    // Check the live widget type on entry. Its exit animation may release
    // children ahead of the list itself, which still owns the layout.
    if(list!=previous_list && r.u32(r.u32(list_widget_ptr_addr))!=list_widget_class)return {};
    const uint32_t mode=r.u32(list+4);
    if(mode>1)return {};
    return {list,mode?Mode::sell:Mode::buy};
}
constexpr uint32_t item_table_addr=0x022F8C40u;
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
// The game's text bytes -> printable ASCII for the panel font. Bytes 0xC0+
// are control codes with one argument; characters outside ASCII become '?'.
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
        out[n++]=charset_char(r,charset,b);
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
    std::array<int,stat_count> stat{};
    int ability_count=0;
    std::array<int,max_abilities> job{},ability{};
    char name[name_cap]{};
    std::array<std::array<char,name_cap>,max_abilities> ability_name{},job_name{};
};
// Record fields only (no names).
inline Item read_item(const Ram& r,int id){
    Item it;
    if(id<1 || id>equipment_last)return it;
    const uint32_t a=item_table_addr+static_cast<uint32_t>(id*item_size);
    if(!r.ok(a,item_size))return it;
    it.id=id;it.category=r.u16(a);
    if(it.category<1 || it.category>0x23)return it;
    const int e=r.u8(a+4);it.element=e<=8?e:0;
    for(int s=0;s<stat_count;++s)it.stat[s]=r.u8(a+stat_offset[s]);
    for(int k=0;k<max_abilities;++k){
        const int ab=r.u16(a + 0x1E + 2u*k),jb=r.u8(a+0x1B+k);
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
// Upper screen: the blue item page (ITEM label and stat list).
inline bool item_top(const uint32_t* upper){
    return upper && close_to(px(upper,60,4),0x0082a2) && close_to(px(upper,200,4),0x00598a) &&
           close_to(px(upper,20,68),0x00ebdb) && close_to(px(upper,44,70),0x3028aa);
}

// ---- tracker ------------------------------------------------------------------
struct Tracker {
    bool active=false;
    Visit visit;
    bool detail_ready=false;
    unsigned hold=0;
    uint32_t charset=0,item_names=0,ability_names=0,job_names=0;
    unsigned scan_wait=0;   // frames before another whole-RAM search
    int shown_id=-1;
    Item item;
    uint64_t version=0;     // increments when the panel content changes
    unsigned unseen=0;      // frames since the list or Item Info was last seen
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
    void update(const uint32_t* upper,const uint32_t* lower,const uint8_t* ram){
        const Ram r{ram};
        const bool list=buy_list(lower);
        const bool top=item_top(upper);
        const bool start=list && top;
        const Visit current=merchant_visit(r,visit.list);
        if(current.list!=visit.list || current.mode!=visit.mode){
            clear_detail();hold=unseen=0;active=false;
            visit=current;
        }
        if(current.list){
            active=true;
            // The view is already in place. Wait for the genuine detail
            // screen before painting values retained from a previous visit.
            if(!detail_ready && !start)return;
            detail_ready=true;
        }else{
            // Keep the older pixel fallback for layouts where the guest
            // object wasn't recognized. Its footer offers a neutral action.
            const bool page=list || item_info(lower);
            if(page)unseen=0;else if(unseen<bridge_frames)++unseen;
            const bool keep=active && (page || (top && unseen<bridge_frames));
            if(start || keep){active=true;hold=hold_frames;}
            else if(hold>0)--hold;
            else if(active){active=false;clear_detail();}
        }
        if(!active || !r.p)return;
        if(!item_table_ok(r)){if(item.ok){item=Item{};++version;}shown_id=-1;return;}
        find_text(r);
        const uint32_t id=r.u32(selected_item_addr);
        const int want=id>=1 && id<=static_cast<uint32_t>(equipment_last)?static_cast<int>(id):0;
        if(want==shown_id && (!item.ok || item.name[0]))return;
        Item it=read_item(r,want);
        if(it.ok){
            decode(r,charset,item_names,it.id,it.name,name_cap);
            for(int k=0;k<it.ability_count;++k){
                decode(r,charset,ability_names,it.ability[k],it.ability_name[k].data(),name_cap);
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
constexpr int panel_min_w=96,panel_min_h=150;
// The panel takes about 28% of the width; the lower screen fills the rest
// (4:3, never stretched) from the left margin. The panel is drawn on its own
// whole-pixel grid, about 3/4 of the play view's DS scale.
inline Layout layout(int w,int h){
    Layout L;
    w=std::max(0,w);h=std::max(0,h);
    const int margin=std::max(0,h/50);
    const int want=w*28/100;
    L.main=viewer_layout::fit(0,0,std::max(0,w-want-3*margin),h);
    L.main.x=margin;
    if(L.main.h<=0)return L;
    L.k=std::max(1,(L.main.h*3+384)/(4*screen_h));
    const int x=L.main.x+L.main.w+margin;
    L.pw=std::max(0,(w-x-margin)/L.k);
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

// ---- panel content --------------------------------------------------------------
enum class Kind : uint8_t {bar,title,stat,element,ability,job,note};
struct Row {Kind kind=Kind::note;const char* text="";char value[8]{};int icon=0;};
struct Content {std::array<Row,24> row{};int n=0;void add(const Row& r){if(n<static_cast<int>(row.size()))row[static_cast<size_t>(n++)]=r;}};
// Buy has no wearer to compare against (the fitting room does that), so the
// panel lists what the item itself adds: only fields that are not zero, each
// with its direction and amount, plus its element and the abilities it teaches.
inline Content build(const Item& it){
    Content c;
    if(!it.ok)return c;
    c.add({Kind::bar,"ITEM"});
    c.add({Kind::title,it.name[0]?it.name:"?"});
    c.add({Kind::bar,"EFFECTS"});
    int shown=0;
    for(int s=0;s<stat_count;++s){
        const int order[stat_count]={attack,defense,magick,resistance,speed,evasion,move,jump}; // weapon-first reading order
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
        c.add({Kind::ability,it.ability_name[static_cast<size_t>(k)][0]?it.ability_name[static_cast<size_t>(k)].data():"?"});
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
        h+=k==Kind::bar?(level?11:13):k==Kind::title?(level?11:13):(level?9:line_h);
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
    void element(int x,int y,int e) const{
        const Icon& ic=element_icon[e>=0 && e<=8?e:0];
        for(int j=0;j<7;++j)for(int k=0;ic.row[j][k];++k){
            const char ch=ic.row[j][k];
            if(ch!='.')put(x+k,y+j,ch=='a'?ic.a:ch=='b'?ic.b:ic.c);
        }
    }
};

// Draw the panel into `out` (pw x ph, 0x00RRGGBB, row stride pw).
inline void render(const Content& c,uint32_t* out,int pw,int ph,Mode mode=Mode::unknown){
    const Canvas cv{out,pw,ph};
    if(!cv.ok())return;
    cv.frame();
    const int foot=cv.foot(mode==Mode::sell?"Sell":mode==Mode::buy?"Buy":"Select");
    const int level=fit_level(c,foot-4);
    int y=4;
    const int left=5,right=pw-5;
    for(int i=0;i<c.n;++i){
        const Row& r=c.row[static_cast<size_t>(i)];
        if(level>=2 && r.kind==Kind::job)continue;
        const int step=r.kind==Kind::bar||r.kind==Kind::title?(level?11:13):(level?9:line_h);
        if(y+step>foot-1)break;
        switch(r.kind){
        case Kind::bar:cv.bar(y,r.text);break;
        case Kind::title:cv.text(left,y+2,r.text,c_bright,right);break;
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
            cv.bullet(left+1,y);
            cv.text(left+5,y,r.text,c_bright,right);break;
        case Kind::job:cv.text(left+11,y,r.text,c_dim,right);break;
        case Kind::note:cv.text(left+2,y,r.text,c_dim,right);break;
        }
        y+=step;
    }
    // Comparisons with a unit's gear belong to the fitting room; say so when there is room.
    if(y+2*(line_h)+2<=foot-1){
        cv.text(left+2,foot-2*line_h-1,"Fitting Room:",c_dim,right);
        cv.text(left+2,foot-line_h-1,"compare on a unit",c_dim,right);
    }
}

} // namespace viewer_shop
