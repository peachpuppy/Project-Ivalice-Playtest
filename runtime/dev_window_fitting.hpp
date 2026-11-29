#pragma once
/* Fitting room panel for the single-screen viewer (one 16:9 screen).
 *
 * Presentation only. While the game's fitting room is open, the viewer keeps
 * the shop's merchant layout (the DS lower screen, unchanged, at the left) and
 * draws one newly made panel at the right in the shop panel's own style: the
 * unit, its stats and gear, and, while an item is being tried on, each stat
 * now and with the item, plus what the item teaches. The DS upper screen is not
 * shown beside the play view any more; the panel carries what it showed.
 * Nothing here writes guest memory, so the game's instructions, RAM, saves and
 * screens are unchanged.
 *
 * Where the values come from (read-only views of ARM9 main RAM; found on the
 * Wood Village test save, ws6 dev log 2026-11-28):
 *   - 0x02132648 u32: the fitting room's unit, a pointer to its roster record
 *     (records 0x11C bytes apart from 0x0212B120; zero outside the fitting room);
 *   - 0x021326D4 u32: the fitting room's step: 0 choose a unit, 2 choose a
 *     slot, 1 try items from the shop list;
 *   - 0x02132638 u32: the item the game shows (hovered slot or list item), the
 *     same field the shop panel reads;
 *   - roster record (offset from its start): +0x06 job, +0x0C name ID (low 15
 *     bits, into the game's name list of 779 entries), +0x1A level, +0x1C speed,
 *     +0x34 HP, +0x36 max HP, +0x38 MP, +0x3A max MP, +0x3C..+0x42 attack,
 *     defense, magick, resistance (internal, a quarter is shown), +0x44 five
 *     u16 equipped item IDs (a list; 0 = none);
 *   - shown stat = internal / 4 + the gear's bonuses (attack, defense, magick,
 *     resistance); speed = the speed byte + bonuses; evasion = the gear's
 *     evasion. Checked against the game's own Unit Info for Luso (Soldier),
 *     Cristoph (Black Mage) and Karie (White Mage), and its try-on differences
 *     (Dagger for Shortsword: Attack -2, Evasion +2).
 * Every read is bounds-checked and validated; when anything does not check out
 * the panel is not shown and the viewer keeps its usual layout.
 *
 * The Unit Info menu (main menu > Unit Info: the roster, the unit menu and
 * Change Equipment) is the same screen in the game: it sets the same three
 * fields (unit, step, shown item) and shows the same blue info page, so the
 * same layout and panel appear there (widescreen menus, 2026-11-28). One more
 * read-only field tells the two apart:
 *   - 0x02132434 u32: 1 while the shop's fitting room is open (set on entry,
 *     cleared back at the Shop Menu), 0 in the Unit Info menu and during Buy
 *     (Wood Village and town-shop saves, 13 + 15 RAM dumps).
 * In the Unit Info menu the panel takes the colours of the game's own Unit
 * Info page instead of the shop's, and its A button reads "Equip" instead of
 * "Buy"; any other value keeps the fitting room's panel exactly as it was. */
#include <array>
#include <cstdint>
#include <cstdio>
#include "dev_window_shop.hpp"

namespace viewer_fitting {

using viewer_shop::Ram;
using viewer_shop::Item;

constexpr uint32_t unit_ptr_addr=0x02132648u,step_addr=0x021326D4u,fitting_flag_addr=0x02132434u;
constexpr uint32_t roster_addr=0x0212B120u,record_size=0x11Cu;
constexpr int roster_slots=32;   // the active party is the first 8; the rest stay plausible
constexpr int unit_name_count=779,gear_slots=5;
enum class Step : uint8_t {choose_unit,choose_slot,try_item};
// The panel's six stats, in the mock-up's reading order.
constexpr int shown_stats=6;
constexpr viewer_shop::Stat stat_order[shown_stats]={viewer_shop::attack,viewer_shop::defense,viewer_shop::magick,
                                                     viewer_shop::resistance,viewer_shop::speed,viewer_shop::evasion};
constexpr const char* stat_name[shown_stats]={"Attack","Defense","Magick","Resist","Speed","Evade"};

struct Unit {
    bool ok=false;
    uint32_t record=0;
    int job=0,level=0,hp=0,max_hp=0,mp=0,max_mp=0,name_id=0,speed=0;
    std::array<int,4> internal{};          // attack, defense, magick, resistance
    std::array<int,gear_slots> gear{};     // equipped item IDs (0 = none)
};
inline bool record_ok(const Ram& r,uint32_t p){
    if(p<roster_addr || (p-roster_addr)%record_size || (p-roster_addr)/record_size>=static_cast<uint32_t>(roster_slots))return false;
    return r.ok(p,record_size);
}
inline Unit read_unit(const Ram& r,uint32_t p){
    Unit u;
    if(!record_ok(r,p))return u;
    u.record=p;
    u.job=r.u8(p+0x06);u.name_id=r.u16(p+0x0C)&0x7fff;u.level=r.u8(p+0x1A);u.speed=r.u8(p+0x1C);
    u.hp=r.u16(p+0x34);u.max_hp=r.u16(p+0x36);u.mp=r.u16(p+0x38);u.max_mp=r.u16(p+0x3A);
    for(int k=0;k<4;++k)u.internal[static_cast<size_t>(k)]=r.u16(p+0x3C+2u*k);
    for(int k=0;k<gear_slots;++k){
        const int id=r.u16(p+0x44+2u*k);
        u.gear[static_cast<size_t>(k)]=id>=1 && id<=viewer_shop::equipment_last?id:0;
    }
    u.ok=u.max_hp>0 && u.hp<=u.max_hp && u.mp<=u.max_mp && u.level>=1 && u.level<=99 &&
         u.job>=1 && u.job<viewer_shop::job_name_count && u.name_id>=1 && u.name_id<unit_name_count;
    return u;
}
// Shown value of stat `s` with the gear list `gear` (item records looked up in `items`).
inline int stat_value(const Unit& u,viewer_shop::Stat s,const std::array<Item,gear_slots>& items){
    int v=0;
    switch(s){
    case viewer_shop::attack:v=u.internal[0]/4;break;
    case viewer_shop::defense:v=u.internal[1]/4;break;
    case viewer_shop::magick:v=u.internal[2]/4;break;
    case viewer_shop::resistance:v=u.internal[3]/4;break;
    case viewer_shop::speed:v=u.speed;break;
    default:break;
    }
    for(const Item& it:items)if(it.ok)v+=it.stat[static_cast<size_t>(s)];
    return v;
}

// Pixels of the presented screens: the blue Unit/Item Info page on the upper
// screen (the same three points as viewer_hud's info page), and dark frames
// (the fade between the shop room and the fitting room).
inline bool info_top(const uint32_t* upper){
    using viewer_shop::close_to;using viewer_shop::px;
    return upper && close_to(px(upper,60,4),0x0082a2) && close_to(px(upper,200,4),0x00598a) && close_to(px(upper,128,20),0x002830);
}
// The same page while the game fades it in or out: its brightness 0..256 (0 =
// not this page). The fade scales every colour alike, so the three points are
// compared with the page's colours scaled by the level read from the first.
inline int info_level(const uint32_t* upper){
    if(!upper)return 0;
    const int b=static_cast<int>(viewer_shop::px(upper,60,4)&255);
    const int level=std::min(256,(b*256+81)/0xa2);
    if(level<16)return 0;
    auto scaled=[&](uint32_t rgb){
        uint32_t v=0;
        for(int shift=0;shift<24;shift+=8)v|=static_cast<uint32_t>(static_cast<int>((rgb>>shift)&255)*level/256)<<shift;
        return v;
    };
    using viewer_shop::close_to;using viewer_shop::px;
    return close_to(px(upper,60,4),scaled(0x0082a2),14) && close_to(px(upper,200,4),scaled(0x00598a),14) &&
           close_to(px(upper,128,20),scaled(0x002830),14)?level:0;
}
inline bool dark(const uint32_t* s){
    if(!s)return false;
    for(int y=8;y<192;y+=16)for(int x=8;x<256;x+=16){
        const uint32_t v=viewer_shop::px(s,x,y);
        if(((v>>16)&255)>24 || ((v>>8)&255)>24 || (v&255)>24)return false;
    }
    return true;
}

// ---- tracker -------------------------------------------------------------------
struct Tracker {
    bool active=false;
    bool unit_menu=false;                 // the Unit Info menu (not the shop's fitting room)
    Step step=Step::choose_unit;
    Unit unit;
    std::array<Item,gear_slots> gear{};   // the unit's equipped items, named
    Item shown;                           // the item the game shows (slot or list)
    int was_id=0;                         // the slot's item chosen before trying (0 = empty slot)
    char name[viewer_shop::name_cap]{},job_name[viewer_shop::name_cap]{};
    viewer_shop::Tracker text;            // the game's charset and name groups (shared finders)
    uint32_t unit_names=0;unsigned name_wait=0;
    uint64_t version=0,key=0;
    int fade=256;                         // the panel follows the game's fade (0..256)
    unsigned since_info=1000;             // frames since the info page was last seen
    static constexpr unsigned hold_frames=8; // the page redraws for a frame or two between steps
    void named(const Ram& r,Item& it,int id){
        it=viewer_shop::read_item(r,id);
        if(!it.ok)return;
        viewer_shop::decode(r,text.charset,text.item_names,it.id,it.name,viewer_shop::name_cap);
        for(int k=0;k<it.ability_count;++k){
            viewer_shop::decode(r,text.charset,text.ability_names,it.ability[static_cast<size_t>(k)],it.ability_name[static_cast<size_t>(k)].data(),viewer_shop::name_cap);
            viewer_shop::decode(r,text.charset,text.job_names,it.job[static_cast<size_t>(k)],it.job_name[static_cast<size_t>(k)].data(),viewer_shop::name_cap);
        }
    }
    void leave(){if(active){active=false;unit=Unit{};was_id=0;key=0;++version;}}
    void update(const uint32_t* upper,const uint32_t* lower,const uint8_t* ram){
        const Ram r{ram};
        if(!r.p){leave();return;}
        const uint32_t p=r.u32(unit_ptr_addr);
        const uint32_t s=r.u32(step_addr);
        const Unit u=read_unit(r,p);
        // In the fitting room: its unit is set and the screens show its info
        // page (at any brightness while fading), the black between the shop
        // room and it (both screens dark), or a short redraw between steps.
        const int level=info_level(upper);
        const bool black=level==0 && dark(upper) && dark(lower);
        since_info=level>0?0:since_info<1000?since_info+1:since_info;
        const bool here=u.ok && s<=2 && viewer_shop::item_table_ok(r) &&
                        (level>0 || black || (active && since_info<=hold_frames));
        if(!here){leave();return;}
        active=true;
        if(level>0)fade=level;else if(black)fade=0;
        const bool menu=r.u32(fitting_flag_addr)==0; // 1 = fitting room; anything else keeps its panel
        if(menu!=unit_menu){unit_menu=menu;++version;}
        step=s==0?Step::choose_unit:s==2?Step::choose_slot:Step::try_item;
        const uint32_t hovered=r.u32(viewer_shop::selected_item_addr);
        const int hover=hovered>=1 && hovered<=static_cast<uint32_t>(viewer_shop::equipment_last)?static_cast<int>(hovered):0;
        if(step==Step::choose_unit)was_id=0;
        if(step==Step::choose_slot){ // the hovered slot's item becomes the one replaced
            was_id=0;
            for(int g:u.gear)if(g && g==hover)was_id=hover;
        }
        // Rebuild the content only when something it shows changes.
        uint64_t k=1469598103934665603ull;
        auto mix=[&](uint64_t v){k^=v;k*=1099511628211ull;};
        mix(p);mix(s);mix(static_cast<uint64_t>(hover));mix(static_cast<uint64_t>(was_id));
        for(uint32_t o=0;o<0x4E;o+=4)mix(r.u32(p+o));
        text.find_text(r);
        if(!viewer_shop::group_ok(r,unit_names,unit_name_count)){
            unit_names=0;
            if(name_wait>0)--name_wait;
            else{name_wait=viewer_shop::Tracker::scan_frames;unit_names=viewer_shop::find_group(r,unit_name_count);}
        }
        mix(text.charset);mix(text.item_names);mix(text.ability_names);mix(text.job_names);mix(unit_names);
        if(k==key)return;
        key=k;unit=u;
        for(int g=0;g<gear_slots;++g)named(r,gear[static_cast<size_t>(g)],u.gear[static_cast<size_t>(g)]);
        named(r,shown,hover);
        viewer_shop::decode(r,text.charset,unit_names,u.name_id,name,viewer_shop::name_cap);
        viewer_shop::decode(r,text.charset,text.job_names,u.job,job_name,viewer_shop::name_cap);
        ++version;
    }
    // Shown stat now, and with the tried item in place of the slot's item.
    int now(int i) const{return stat_value(unit,stat_order[i],gear);}
    int with_tried(viewer_shop::Stat s) const{
        std::array<Item,gear_slots> g=gear;
        bool replaced=false;
        for(Item& it:g)if(!replaced && it.ok && it.id==was_id){it=shown;replaced=true;}
        if(!replaced)for(Item& it:g)if(!it.ok){it=shown;replaced=true;break;}
        return stat_value(unit,s,g);
    }
};

// ---- panel -------------------------------------------------------------------------
inline void number(char* out,int v,bool sign=false){
    if(sign)std::snprintf(out,8,"%+d",v);else std::snprintf(out,8,"%d",v);
}
inline const char* name_or(const char* s,const char* fallback){return s && s[0]?s:fallback;}
inline void draw_panel(const Tracker& t,uint32_t* out,int pw,int ph){
    using namespace viewer_shop;
    const Canvas cv{out,pw,ph};
    if(!cv.ok())return;
    cv.frame();
    const bool trying=t.step==Step::try_item && t.shown.ok;
    const int foot=cv.foot(trying?(t.unit_menu?"Equip":"Buy"):"Select");
    if(!t.unit.ok)return;
    const int left=5,right=pw-5,bottom=foot-1;
    // Columns of the comparison: now | new | difference.
    const int now_r=pw-46,new_r=pw-24;
    // Tight spacing on small panels (as the shop panel does).
    const int abilities=trying?t.shown.ability_count:0;
    const int want=4+12+line_h+(trying?12+13+9:9+12)+12+shown_stats*line_h+(trying?(abilities?12+2*abilities*line_h:0):12+gear_slots*line_h);
    const bool tight=want>bottom-2;
    const int lh=tight?9:line_h,bh=tight?11:12;
    int y=4;
    auto fits=[&](int h){return y+h<=bottom;};
    char a[8],b[8],d[8];
    // Unit: name and level, then the job (long names and jobs never collide).
    {
        char lv[16];std::snprintf(lv,sizeof lv,"Lv%d",t.unit.level);
        const int w=text_w(lv);
        cv.text(left,y+1,name_or(t.name,"?"),c_bright,right-w-3);
        cv.text(right-w+1,y+1,lv,c_dim,right+2);
        y+=12;
        cv.text(left+2,y,name_or(t.job_name,"?"),c_dim,right);
        y+=lh;
    }
    if(trying){
        cv.bar(y,t.unit_menu?"CHANGE TO":"TRYING ON");y+=bh;
        cv.text(left,y+2,name_or(t.shown.name,"?"),c_bright,right);y+=tight?11:13;
        const char* was=nullptr;
        for(const Item& it:t.gear)if(it.ok && it.id==t.was_id)was=it.name;
        char line[48];std::snprintf(line,sizeof line,"was %s",was?name_or(was,"?"):"nothing");
        cv.text(left+2,y,line,c_dim,right);y+=lh+2;
        cv.bar(y,"STATS","now  new");y+=bh;
        for(int i=0;i<shown_stats && fits(lh);++i){
            const int n=t.now(i),w=t.with_tried(stat_order[i]);
            number(a,n);number(b,w);
            const uint32_t ink=w>n?0x86e7ae:w<n?0xd73c1c:c_text; // green up, red down (the game's element hues)
            cv.text(left+2,y,stat_name[i],c_text,now_r-text_w(a)-2);
            cv.text(now_r-text_w(a),y,a,c_dim,now_r+1);
            cv.text(new_r-text_w(b),y,b,ink,new_r+1);
            if(w!=n){number(d,w-n,true);cv.text(right-text_w(d)+1,y,d,ink,right+2);}
            y+=lh;
        }
        // Move and Jump: only when the tried item changes them.
        for(viewer_shop::Stat s:{viewer_shop::move,viewer_shop::jump}){
            const int n=stat_value(t.unit,s,t.gear),w=t.with_tried(s);
            if(n==w || !fits(lh))continue;
            number(d,w-n,true);
            const uint32_t ink=w>n?0x86e7ae:0xd73c1c;
            cv.text(left+2,y,stat_label[s],c_text,right);cv.text(right-text_w(d)+1,y,d,ink,right+2);
            y+=lh;
        }
        if(abilities && fits(bh+lh)){
            y+=2;cv.bar(y,"TEACHES");y+=bh;
            for(int k=0;k<abilities;++k){
                bool seen=false;
                for(int j=0;j<k;++j)seen|=t.shown.ability[static_cast<size_t>(j)]==t.shown.ability[static_cast<size_t>(k)];
                if(seen || !fits(lh))continue;
                cv.bullet(left+1,y);cv.text(left+5,y,name_or(t.shown.ability_name[static_cast<size_t>(k)].data(),"?"),c_bright,right);y+=lh;
                for(int j=k;j<abilities;++j)
                    if(t.shown.ability[static_cast<size_t>(j)]==t.shown.ability[static_cast<size_t>(k)] && t.shown.job_name[static_cast<size_t>(j)][0] && fits(lh)){
                        cv.text(left+11,y,t.shown.job_name[static_cast<size_t>(j)].data(),c_dim,right);y+=lh;}
            }
        }
        return;
    }
    // Choosing a unit or a slot: HP/MP, the stats as they are, and the gear.
    {
        char line[48];std::snprintf(line,sizeof line,"HP %d/%d  MP %d/%d",t.unit.hp,t.unit.max_hp,t.unit.mp,t.unit.max_mp);
        cv.text(left+2,y,line,c_text,right);y+=lh+2;
    }
    cv.bar(y,"STATS");y+=bh;
    for(int i=0;i<shown_stats && fits(lh);++i){
        number(a,t.now(i));
        cv.text(left+2,y,stat_name[i],c_text,right-text_w(a)-2);
        cv.text(right-text_w(a)+1,y,a,c_gold,right+2);
        y+=lh;
    }
    if(!fits(bh+lh))return;
    y+=2;cv.bar(y,"EQUIPMENT");y+=bh;
    bool any=false;
    for(const Item& it:t.gear){
        if(!it.ok || !fits(lh))continue;
        any=true;
        const bool hovered=t.step==Step::choose_slot && t.shown.ok && it.id==t.shown.id;
        if(hovered)cv.bullet(left+1,y);
        cv.text(left+5,y,name_or(it.name,"?"),hovered?c_bright:c_text,right);
        y+=lh;
    }
    if(!any && fits(lh))cv.text(left+2,y,"Nothing equipped",c_dim,right);
}

// The Unit Info menu's panel: the shop panel's frame, bars and shading in the
// colours of the game's own Unit Info page (sampled from its upper screen:
// outline 182038, rim 61FBFB, header bars 1859BA, dark field 004979, teal rule
// 08B2B2). Text, values, the gold A/B bar and the green/red differences keep
// their colours, so both panels read the same way.
constexpr std::array<std::array<uint32_t,2>,8> unit_info_colours{{
    {viewer_shop::c_outer,0x182038},{viewer_shop::c_rim,0x61fbfb},{viewer_shop::c_rim_shade,0x083869},
    {viewer_shop::c_fill,0x004979},{viewer_shop::c_bar,0x1859ba},{viewer_shop::c_bar_text,0x9fe3f3},
    {viewer_shop::c_line,0x08b2b2},{viewer_shop::c_shadow,0x002830}}};
inline uint32_t unit_info_colour(uint32_t v){
    for(const auto& m:unit_info_colours)if(v==m[0])return m[1];
    return v;
}
// Draw the fitting-room panel into `out` (pw x ph, 0x00RRGGBB, row stride pw),
// at the brightness of the game's fade (black while both screens are black).
inline void render(const Tracker& t,uint32_t* out,int pw,int ph){
    draw_panel(t,out,pw,ph);
    if(out && pw>0 && ph>0 && t.unit_menu)
        for(size_t i=0,n=static_cast<size_t>(pw)*static_cast<size_t>(ph);i<n;++i)out[i]=unit_info_colour(out[i]);
    if(!out || pw<=0 || ph<=0 || t.fade>=256)return;
    const uint32_t f=static_cast<uint32_t>(std::max(0,t.fade));
    for(size_t i=0,n=static_cast<size_t>(pw)*static_cast<size_t>(ph);i<n;++i){
        const uint32_t v=out[i];
        out[i]=(((v>>16&255u)*f/256u)<<16)|(((v>>8&255u)*f/256u)<<8)|((v&255u)*f/256u);
    }
}

} // namespace viewer_fitting
