#pragma once
/* Fitting room panel for the single-screen viewer (one 16:9 screen).
 *
 * Presentation only. While the game's fitting room is open, the viewer keeps
 * the shop's merchant layout (the DS lower screen, unchanged, at the left) and
 * draws one newly made panel at the right in the shop panel's own style: the
 * unit, its stats and equipment, and, while an item is being tried on, each stat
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
 *   - v0.4 Unit Info (2026-11-30, Moorabella RAM dumps, checked against the game's
 *     own page for Luso and Adelle): +0x09 unit number (01, 07), +0x1B EXP (77, 69),
 *     +0x0F the second A-Ability set (86 = Items), +0x4E R-Ability and +0x50
 *     P-Ability (u16 ability IDs, 0 = none; Adelle 829 = Counter); the first
 *     A-Ability set is the job's own: the job table at 0x022F5E40 (72-byte rows by
 *     job ID) +0x2E (Soldier 1 = Arts of War, Thief 2 = Thievery). Set names are the
 *     game's 96-entry message group (in RAM), ability names its 891-entry one.
 *   - shown stat = internal / 4 + the equipment's bonuses (attack, defense, magick,
 *     resistance); speed = the speed byte + bonuses; evasion = the equipment's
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
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "dev_unit_pages.hpp"
#include "dev_window_shop.hpp"
#include "dev_ui_fade.hpp"
#include "dev_window_law.hpp" // the game's text with inline element icons (effect lines)
#include "dev_window_jobs.hpp" // Change Jobs: the step and the change column (v0.4)

namespace viewer_fitting_room {

using viewer_shop::Ram;
using viewer_shop::Item;

constexpr uint32_t unit_ptr_addr=0x02132648u,fitting_room_step_addr=0x021326D4u,fitting_room_flag_addr=0x02132434u;

// The step (fitting_room_step_addr) is 1 on the shop's list. It is 0 where the player chooses a unit, but also for about 25
// pictures after L has closed the jobs table: the game loads the unit's page again, and the list has not gone anywhere.
// The list itself tells the two apart. The game makes it for the visit and closes it when the player leaves.
inline bool is_choosing_an_item(const Ram& ram) {
    constexpr uint32_t on_the_list = 1;
    constexpr uint32_t on_the_units_or_loading = 0;
    const uint32_t step = ram.u32(fitting_room_step_addr);
    const bool has_list = ram.u32(viewer_shop::list_ptr_addr) != 0 && !viewer_shop::is_list_closed(ram);
    return step == on_the_list || (step == on_the_units_or_loading && has_list);
}
// With B from the shop's list to the unit's items the step is 0 as well for a while, and no unit is shown then. Where the
// player chooses a unit, the game has a part for the page with that unit's numbers.
constexpr uint32_t unit_numbers_part = 0x020e34a4u;
inline bool has_unit_page(const Ram& ram) {
    for (const viewer_parts::OpenPart& part : viewer_parts::open_parts(ram)) {
        if (part.kind == unit_numbers_part && !viewer_parts::part(ram, part.object).closing) {
            return true;
        }
    }
    return false;
}
constexpr uint32_t roster_addr=0x0212B120u,unit_record_size=0x11Cu;
constexpr int roster_slots=32;   // the active party is the first 8; the rest stay plausible
constexpr int unit_name_count=779,equipment_slots=5;
// Unit 1 is the hero, whom the player names at the start: the list of names only has the suggestion for that keyboard.
constexpr uint32_t hero_name_addr=0x0212B0CCu;
constexpr int hero_name_id=1,hero_name_bytes=20;
constexpr int icon_row_h=16; // an equipment row with the game's 16x16 item icon
constexpr uint32_t job_table_addr=0x022F5E40u,job_row_size=72u,job_a_ability_set=0x2Eu;
constexpr uint32_t job_move=0x11u,job_jump=0x12u; // the job's Move and Jump (Soldier 4/2, Thief 4/3: as on the game's page)
constexpr uint32_t job_race=0x0Eu; // the job's race: 1 Hume (jobs 1-13), 2 Bangaa, 3 Nu Mou, 4 Viera, 5 Moogle, 6 Seeq, 7 Gria, 10+ monsters
constexpr int ability_set_name_count=96;
enum class Step : uint8_t {choose_unit,choose_slot,try_item,change_job}; // change_job: Unit Info > Change Jobs (dev_window_jobs.hpp)
// The panel's six stats, in the mock-up's reading order.
constexpr int shown_stats=6;
// In the game's own order (owner, 2026-11-30: "order of stats matters"; the Unit Info page lists
// Move, Jump, Evasion, Speed, Attack, Defense, Magick, Resistance).
constexpr viewer_shop::Stat stat_order[shown_stats]={viewer_shop::evasion,viewer_shop::speed,viewer_shop::attack,
                                                     viewer_shop::defense,viewer_shop::magick,viewer_shop::resistance};
constexpr const char* stat_name[shown_stats]={"Evasion","Speed","Attack","Defense","Magick","Resistance"}; // the DS Unit Info words

// v0.4 battle units outside the roster (enemies, guests): records of the same layout in the
// battle's own array, each listed in the game's battle unit list while it is on the field.
constexpr uint32_t battle_records_addr=0x02129FB4u,battle_unit_list_addr=0x021310B0u;
constexpr int battle_record_slots=12,battle_unit_list_count=16;
// A unit that asks to join the clan after a battle ("Someone wants to join the clan!"). It has no place in the roster yet:
// the game keeps it in a record of its own, in the same form, and copies it into the first free place after "Yes"
// (memory of a recording, 2026-12-23: the same values here at the question and in the ninth place afterwards).
constexpr uint32_t recruit_addr = 0x02143cccu;

struct Unit {
    bool ok=false;
    bool is_recruit=false;                // not in the clan yet: its pages offer no Item List and no other unit
    bool roster=true;                     // false: a battle unit outside the roster (Attack and Evasion not shown)
    uint32_t record=0;
    int job=0,level=0,hp=0,max_hp=0,mp=0,max_mp=0,name_id=0,speed=0;
    int unit_number=0,exp=0;              // the page's "01" and EXP. (0..99)
    int mvp=0;                            // how many times MVP (0..20): the page's monument
    int move=0,jump=0;                    // the job's Move and Jump (before equipment)
    int race=0;                           // the job's race (picks the medallion's head; 0 = unknown)
    int evasion_base=0;                   // Evasion besides the equipment's (from the game's own page values)
    int a_ability_set_1=0,a_ability_set_2=0,r_ability=0,p_ability=0; // ABILITIES (0 = none)
    std::array<int,4> internal{};          // attack, defense, magick, resistance
    std::array<int,equipment_slots> equipment{};     // equipped item IDs (0 = none)
};
inline bool record_ok(const Ram& r,uint32_t p){
    if(p<roster_addr || (p-roster_addr)%unit_record_size || (p-roster_addr)/unit_record_size>=static_cast<uint32_t>(roster_slots))return false;
    return r.ok(p,unit_record_size);
}
// A battle unit outside the roster: in the battle array AND listed by the game as on the field.
inline bool battle_record_ok(const Ram& r,uint32_t p){
    if(p<battle_records_addr || (p-battle_records_addr)%unit_record_size ||
       (p-battle_records_addr)/unit_record_size>=static_cast<uint32_t>(battle_record_slots) || !r.ok(p,unit_record_size))return false;
    if(!r.ok(battle_unit_list_addr,4u*battle_unit_list_count))return false;
    for(int k=0;k<battle_unit_list_count;++k)if(r.u32(battle_unit_list_addr+4u*static_cast<uint32_t>(k))==p)return true;
    return false;
}
inline Unit read_unit(const Ram& r,uint32_t p){
    Unit u;
    u.is_recruit = p == recruit_addr && r.ok(p, unit_record_size);
    const bool roster = record_ok(r, p) || u.is_recruit; // its page has the values of a unit of the clan
    if(!roster && !battle_record_ok(r,p))return u;
    u.roster=roster;
    u.record=p;
    u.job=r.u8(p+0x06);u.name_id=r.u16(p+0x0C)&0x7fff;u.level=r.u8(p+0x1A);u.speed=r.u8(p+0x1C);
    u.hp=r.u16(p+0x34);u.max_hp=r.u16(p+0x36);u.mp=r.u16(p+0x38);u.max_mp=r.u16(p+0x3A);
    for(int k=0;k<4;++k)u.internal[static_cast<size_t>(k)]=r.u16(p+0x3C+2u*k);
    for(int k=0;k<equipment_slots;++k){
        const int id=r.u16(p+0x44+2u*k);
        u.equipment[static_cast<size_t>(k)]=id>=1 && id<=viewer_shop::equipment_last?id:0;
    }
    u.unit_number=r.u8(p+0x09);u.exp=r.u8(p+0x1B);u.mvp=r.u8(p+0x14);
    const uint32_t job_row=job_table_addr+static_cast<uint32_t>(u.job)*job_row_size;
    auto set_or_none=[](int v){return v>0 && v<ability_set_name_count?v:0;};
    auto ability_or_none=[](int v){return v>0 && v<viewer_shop::ability_name_count?v:0;};
    u.a_ability_set_1=r.ok(job_row,job_row_size)?set_or_none(r.u16(job_row+job_a_ability_set)):0;
    if(r.ok(job_row,job_row_size)){u.move=r.u8(job_row+job_move);u.jump=r.u8(job_row+job_jump);u.race=r.u8(job_row+job_race);}
    u.a_ability_set_2=set_or_none(r.u8(p+0x0F));
    u.r_ability=ability_or_none(r.u16(p+0x4E));u.p_ability=ability_or_none(r.u16(p+0x50));
    u.ok=u.max_hp>0 && u.hp<=u.max_hp && u.mp<=u.max_mp && u.level>=1 && u.level<=99 &&
         u.job>=1 && u.job<viewer_shop::job_name_count && u.name_id>=1 && u.name_id<unit_name_count;
    return u;
}
// Shown value of stat `s` with the equipment list `equipment` (item records looked up in `items`).
inline int stat_value(const Unit& u,viewer_shop::Stat s,const std::array<Item,equipment_slots>& items){
    int v=0;
    switch(s){
    case viewer_shop::attack:v=u.internal[0]/4;break;
    case viewer_shop::defense:v=u.internal[1]/4;break;
    case viewer_shop::magick:v=u.internal[2]/4;break;
    case viewer_shop::resistance:v=u.internal[3]/4;break;
    case viewer_shop::speed:v=u.speed;break;
    case viewer_shop::move:v=u.move;break;
    case viewer_shop::jump:v=u.jump;break;
    case viewer_shop::evasion:v=u.evasion_base;break;
    default:break;
    }
    for(const Item& it:items)if(it.ok)v+=it.stat[static_cast<size_t>(s)];
    return v;
}

// The game's own values for the Unit Info page (2026-11-30, Moorabella dumps): while the page is
// up the game keeps ten u16 for it in its working memory: two not yet known, then Attack, Defense,
// Magick, Resistance, Move, Jump, Evasion, Speed (Adelle 70 66 36 40 4 3 7 70, Luso 57 61 22 35 4 2
// 5 62, as on the page). Evasion is more than the equipment's (Adelle 7 = Khukuri 2 + 5), so the
// game's own Evasion is taken from that block. The block is in the heap (its address may change),
// so it is found by its seven other values, which the panel computes itself; no match = no block.
// Returns the game's Evasion, or -1.
inline int page_evasion(const Ram& r,int attack,int defense,int magick,int resistance,int move,int jump,int speed){
    if(!r.p)return -1;
    const uint16_t want[6]={static_cast<uint16_t>(attack),static_cast<uint16_t>(defense),static_cast<uint16_t>(magick),
                            static_cast<uint16_t>(resistance),static_cast<uint16_t>(move),static_cast<uint16_t>(jump)};
    for(uint32_t o=0;o+16<=viewer_shop::ram_size;o+=2){
        const uint8_t* q=r.p+o;
        if((q[0]|q[1]<<8)!=want[0])continue;
        bool ok=true;
        for(int k=1;k<6 && ok;++k)ok=(q[2*k]|q[2*k+1]<<8)==want[k];
        if(!ok || (q[14]|q[15]<<8)!=speed)continue;
        const int e=q[12]|q[13]<<8;
        if(e<256)return e;
    }
    return -1;
}
// Pixels of the presented screens: the blue Unit/Item Info page on the upper
// screen (the same three points as viewer_hud's info page), and dark frames
// (the fade between the shop room and the fitting room).
// The first point is on the top row, above the unit's name: at 60,4 a name of about 11 letters covered it, and none of
// our pages came up for that unit (recorded Dec 22).
inline bool info_top(const uint32_t* upper){
    using viewer_shop::close_to;using viewer_shop::px;
    return upper && close_to(px(upper,60,0),0x0082a2) && close_to(px(upper,200,4),0x00598a) && close_to(px(upper,128,20),0x002830);
}
// The same page while the game fades it in or out: its brightness 0..256 (0 =
// not this page). The fade scales every colour alike, so the three points are
// compared with the page's colours scaled by the level read from the first.
inline int info_level(const uint32_t* upper){
    if(!upper)return 0;
    const int b=static_cast<int>(viewer_shop::px(upper,60,0)&255);
    const int level=std::min(256,(b*256+81)/0xa2);
    if(level<16)return 0;
    auto scaled=[&](uint32_t rgb){
        uint32_t v=0;
        for(int shift=0;shift<24;shift+=8)v|=static_cast<uint32_t>(static_cast<int>((rgb>>shift)&255)*level/256)<<shift;
        return v;
    };
    using viewer_shop::close_to;using viewer_shop::px;
    return close_to(px(upper,60,0),scaled(0x0082a2),14) && close_to(px(upper,200,4),scaled(0x00598a),14) &&
           close_to(px(upper,128,20),scaled(0x002830),14)?level:0;
}
// The same brightness where the page is already known to be this one. The game lets a gleam run along
// the title bar, and for a picture it covers one of the three points (Item List back, 2980: the second
// reads 143061 at level 115). Two that agree are enough here; info_level would answer "no page".
// Almost black, the jobs table has the same colours: it read as this page at level 22 for a picture.
inline int info_light(const uint32_t* upper){
    constexpr int darkest_sure_level=32;
    if(!upper)return 0;
    using viewer_shop::px;
    static constexpr struct {int x,y;uint32_t rgb;} points[3]={{60,0,0x0082a2},{200,4,0x00598a},{128,20,0x002830}};
    for(int base=0;base<2;++base){
        const int blue=static_cast<int>(points[base].rgb&255);
        const int level=std::min(256,(static_cast<int>(px(upper,points[base].x,points[base].y)&255)*256+blue/2)/blue);
        if(level<darkest_sure_level)continue;
        int agree=0;
        for(const auto& p:points){
            uint32_t v=0;
            for(int shift=0;shift<24;shift+=8)v|=static_cast<uint32_t>(static_cast<int>((p.rgb>>shift)&255)*level/256)<<shift;
            agree+=viewer_shop::close_to(px(upper,p.x,p.y),v,8);
        }
        if(agree>=2)return level;
    }
    return 0;
}
// v0.4 (2026-11-30): Unit Info > Set Abilities shows the chosen set's ability
// list (CATEGORY page, with MASTER marks) on the same blue page. That list is
// what the player decides with, so the drawn panel (stats and equipment) stands
// down there and the viewer's info-page layout shows the game's page instead.
// Six points: the category arrows, the list outline and the ABILITIES rule;
// they hold on the abilities page and differ on 462 other info-page captures
// (Unit Info, fitting room, item details, Change Jobs). Ability names and
// marks are never probed.
inline bool abilities_top(const uint32_t* upper){
    using viewer_shop::close_to;using viewer_shop::px;
    return upper && close_to(px(upper,223,55),0x101008) && close_to(px(upper,247,56),0x101008) &&
           close_to(px(upper,24,75),0x182038) && close_to(px(upper,52,75),0x08b2b2) &&
           close_to(px(upper,75,77),0x08b2b2) && close_to(px(upper,29,98),0x182038);
}
inline bool dark(const uint32_t* s){
    if(!s)return false;
    for(int y=8;y<192;y+=16)for(int x=8;x<256;x+=16){
        const uint32_t v=viewer_shop::px(s,x,y);
        if(((v>>16)&255)>24 || ((v>>8)&255)>24 || (v&255)>24)return false;
    }
    return true;
}

// ---- the numbers the game drew on its own page -----------------------------------
// v0.4 (battle units, owner/lead): Attack and Evasion of a battle unit are not in its record
// (the game adds values it does not store), so they are read from the digits the game drew on
// its Unit Info page (upper screen, full brightness). No glyphs are stored in the source: the
// digit shapes come from the page's own value sprites in the player's ROM (the page art that
// Setup copies, viewer_shop::PageArt; seed()), and without that art they are learned at run time
// from the page's rows whose values are known exactly (Move, Jump, Speed, Defense, Magick,
// Resistance). Either way a page is used only once it has stayed the same for a few frames and
// all its known rows agree; a value is read only when every digit matches.
struct PageDigits {
    static constexpr uint32_t ink=0x61fbfb;          // the page's value colour
    static constexpr int row_y[8]={80,93,106,119,136,149,162,175}; // Move Jump Evasion Speed Attack Defense Magick Resistance
    static constexpr int cell_right=91,cell_w=7,cells=3,glyph_h=8;
    using Glyph=std::array<uint8_t,glyph_h>;
    std::array<Glyph,10> glyph{};std::array<bool,10> known{};
    // The page draws each value digit as an 8x16 sprite (VRAM dump of the battle page, 966-57):
    // tiles 159 + 2*digit for 0..8 and tile 0 for 9 (the game's own mapping); the digit's ink is
    // colour 10, its outline colour 9, and the glyph starts on the sprite's second row.
    static constexpr int digit_tile(int d){return d==9?0:159+2*d;}
    static constexpr int digit_ink=10;
    void seed(const viewer_shop::PageArt& art){
        if(!art.ok())return;
        for(int d=0;d<10;++d){
            Glyph g{};
            for(int y=0;y<glyph_h;++y)for(int x=0;x<cell_w;++x)
                if(art.at(digit_tile(d),8,x,y+1)==digit_ink)g[static_cast<size_t>(y)]|=static_cast<uint8_t>(1u<<x);
            if(empty(g))continue;
            bool unique=true;for(int e=0;e<d;++e)unique&=!(known[static_cast<size_t>(e)] && glyph[static_cast<size_t>(e)]==g);
            if(unique){glyph[static_cast<size_t>(d)]=g;known[static_cast<size_t>(d)]=true;}
        }
    }
    static Glyph cell(const uint32_t* s,int row,int c){
        Glyph g{};const int x0=cell_right-cell_w*(c+1)+1;
        for(int y=0;y<glyph_h;++y)for(int x=0;x<cell_w;++x)
            if((viewer_shop::px(s,x0+x,row_y[row]+y)&0xffffffu)==ink)g[static_cast<size_t>(y)]|=static_cast<uint8_t>(1u<<x);
        return g;
    }
    static bool empty(const Glyph& g){for(uint8_t v:g)if(v)return false;return true;}
    // The value in row `row`, or -1 (an unknown or unmatched digit, nothing drawn, ink left of the cells).
    int read(const uint32_t* s,int row) const{
        int v=0,mul=1,n=0;
        for(int c=0;c<cells;++c){
            const Glyph g=cell(s,row,c);
            if(empty(g))break;
            int d=-1;for(int k=0;k<10;++k)if(known[static_cast<size_t>(k)] && glyph[static_cast<size_t>(k)]==g){d=k;break;}
            if(d<0)return -1;
            v+=d*mul;mul*=10;++n;
        }
        if(!n)return -1;
        for(int c=n;c<cells;++c)if(!empty(cell(s,row,c)))return -1;
        for(int y=0;y<glyph_h;++y)for(int x=cell_right-cell_w*(cells+1)+1;x<=cell_right-cell_w*cells;++x)
            if((viewer_shop::px(s,x,row_y[row]+y)&0xffffffu)==ink)return -1;
        return v;
    }
    // Learns from rows with known values; false (nothing learned) when they disagree with each other
    // or with what was learned before, or have the wrong number of digits.
    bool learn(const uint32_t* s,const int* rows,const int* values,int count){
        std::array<Glyph,10> g=glyph;std::array<bool,10> k=known;
        for(int i=0;i<count;++i){
            int v=values[i];if(v<0 || v>999)return false;
            int c=0;
            do{
                const Glyph m=cell(s,rows[i],c);const int d=v%10;
                if(empty(m))return false;
                if(k[static_cast<size_t>(d)]){if(g[static_cast<size_t>(d)]!=m)return false;}
                else{for(int e=0;e<10;++e)if(k[static_cast<size_t>(e)] && g[static_cast<size_t>(e)]==m)return false; // one shape, one digit
                    g[static_cast<size_t>(d)]=m;k[static_cast<size_t>(d)]=true;}
                v/=10;++c;
            }while(v && c<cells);
            if(v)return false;
            for(;c<cells;++c)if(!empty(cell(s,rows[i],c)))return false;
        }
        glyph=g;known=k;return true;
    }
};

// ---- tracker -------------------------------------------------------------------
struct Tracker {
    bool active=false;                    // the panel is shown (tracking, and every number it shows is exact)
    bool tracking=false;                  // the game shows this unit's page (or the dark between)
    bool unit_menu=false;                 // the Unit Info menu (not the shop's fitting room)
    Step step=Step::choose_unit;
    Unit unit;
    std::array<Item,equipment_slots> equipment{};   // the unit's equipped items, named
    Item shown;                           // the item the game shows (slot or list)
    bool set_abilities=false;             // Unit Info > Set Abilities: the game's ability page is up (shows_game_page)
    viewer_jobs::UnitMenuState menu_state; // Focused native list and selected row for the validated unit.
    viewer_jobs::JobChange job_change;    // Change Jobs: the highlighted job's change column (Step::change_job only)
    int was_id=0;                         // the slot's item chosen before trying (0 = empty slot)
    char name[viewer_shop::name_cap]{},job_name[viewer_shop::name_cap]{};
    // ABILITIES: the two A-Ability set names, the R- and P-Ability names ("" = none).
    std::array<std::array<char,viewer_shop::name_cap>,4> ability_line{};
    // The equipment's effect lines in the game's words ("Immune: Stone"), one per item that has one,
    // in slot order without repeats. Their text comes from the private asset file (`effect_texts`,
    // set by the window; viewer_law::Assets::effects), decoded with the game's character list.
    const std::vector<std::string>* effect_texts=nullptr;
    const viewer_shop::PageArt* page_art=nullptr; // the page's sprites (value digits; set by the window)
    bool digits_seeded=false;
    static constexpr int effect_cap=64;
    std::array<std::array<char,effect_cap>,equipment_slots> effect_line{};int effect_lines=0;
    std::array<char,effect_cap> shown_effect_line{}; // the shown (hovered or tried) item's effect line
    viewer_shop::Tracker text;            // the game's charset and name groups (shared finders)
    uint32_t unit_names=0,set_names=0;unsigned name_wait=0,set_wait=0;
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
    // The unit's own Evasion from the game's page values (page_evasion); false while not found.
    bool evasion_known=false;unsigned evasion_retry=0;
    static constexpr unsigned evasion_retry_frames=15;
    // The game keeps its page values for one picture only while the page is still black. In English and French that is the
    // picture in which the unit's address comes, in Spanish the one after it. So the first pictures are all looked at.
    static constexpr unsigned evasion_first_tries = 8;
    bool is_time_to_find_evasion() {
        ++evasion_retry;
        return evasion_retry <= evasion_first_tries || evasion_retry % evasion_retry_frames == 0;
    }
    bool find_evasion(const Ram& r){
        if(!unit.roster){evasion_known=false;unit.evasion_base=0;return false;} // not shown for them
        int items=0;for(const Item& it:equipment)if(it.ok)items+=it.stat[viewer_shop::evasion];
        Unit u=unit;u.evasion_base=0;
        const int e=page_evasion(r,stat_value(u,viewer_shop::attack,equipment),stat_value(u,viewer_shop::defense,equipment),
                                 stat_value(u,viewer_shop::magick,equipment),stat_value(u,viewer_shop::resistance,equipment),
                                 stat_value(u,viewer_shop::move,equipment),stat_value(u,viewer_shop::jump,equipment),
                                 stat_value(u,viewer_shop::speed,equipment));
        evasion_known=e>=items;
        unit.evasion_base=evasion_known?e-items:0;
        return evasion_known;
    }
    // Attack/Evasion read from the game's drawn page (-1 = not read); see PageDigits.
    PageDigits digits;int drawn_attack=-1,drawn_evasion=-1;
    // v0.4 Change Jobs: a roster unit whose page shows another Attack than the record rule gives (an
    // unarmed Thief after a job change: the page 47, the rule 32) shows the page's Attack.
    bool page_attack=false;
    uint64_t page_hash=0;unsigned page_stable=0,pending=0;bool was_shown=false;
    static constexpr unsigned page_stable_frames=4,pending_frames=30;
    void leave(){menu_state={};if(tracking || active){tracking=active=false;was_shown=false;pending=0;unit=Unit{};was_id=0;key=0;drawn_attack=drawn_evasion=-1;page_attack=false;job_hold=0;set_abilities=false;++version;}}
    bool complete() const{return unit.roster?(evasion_known || drawn_evasion>=0):(drawn_attack>=0 && drawn_evasion>=0);}
    // A roster unit's Attack from the game's page (see page_attack).
    bool attack_from_page() const{return !unit.roster || page_attack;}
    // Reads the page's Attack and Evasion once it has stayed the same for a few frames.
    void read_page(const uint32_t* upper,int level){
        if(page_art && !digits_seeded){digits.seed(*page_art);digits_seeded=true;}
        // The unit's page (also on Change Jobs, whose change column lies right of the value cells).
        if(taking_ability_page || !upper || level<256 || (step!=Step::choose_unit && step!=Step::change_job) || !info_top(upper)){page_stable=0;return;}
        uint64_t h=1469598103934665603ull;
        for(int row=0;row<8;++row)for(int c=0;c<PageDigits::cells+1;++c){
            const PageDigits::Glyph g=PageDigits::cell(upper,row,c);
            for(uint8_t v:g){h^=v;h*=1099511628211ull;}
        }
        if(h!=page_hash){page_hash=h;page_stable=0;return;}
        if(++page_stable<page_stable_frames)return;
        using namespace viewer_shop;
        int rows[7]={0,1,3,5,6,7,4},values[7]={stat_value(unit,move,equipment),stat_value(unit,jump,equipment),stat_value(unit,speed,equipment),
            stat_value(unit,defense,equipment),stat_value(unit,magick,equipment),stat_value(unit,resistance,equipment),stat_value(unit,attack,equipment)};
        // Six rows exact from the record teach and check the digits. A roster unit's Attack teaches too
        // only once the game's page values confirmed it (evasion_known: that block holds the Attack);
        // otherwise it is read like the others, and where the page shows another Attack than the
        // record rule (an unarmed Thief after a job change: page 47, rule 32) the page's is shown.
        const int count=unit.roster && evasion_known?7:6;
        if(!digits.learn(upper,rows,values,count))return;
        for(int i=0;i<count;++i)if(digits.read(upper,rows[i])!=values[i])return;
        const int a=digits.read(upper,4),e=digits.read(upper,2);
        if(unit.roster && !evasion_known && a<0)return;   // the Attack is not confirmed yet
        const bool pa=unit.roster && a>=0 && a!=values[6];
        if(a!=drawn_attack || e!=drawn_evasion || pa!=page_attack){drawn_attack=a;drawn_evasion=e;page_attack=pa;++version;}
    }
    // ---- Change Jobs (v0.4): the page the game still shows during a job change -------------------
    // After Yes the game writes the new job (and takes off equipment the job cannot use) into the
    // unit's record at once, but its page keeps the unit as it was through the change animation
    // (~150 frames on the Moorabella capture, change column included) and redraws it when the JOBS
    // list returns. So while on Change Jobs the panel keeps the unit it shows until the game's own
    // page shows the new numbers: the six rows whose values are exact from the record (Move, Jump,
    // Speed, Defense, Magick, Resistance) read from the page's digits. Without readable digits the
    // record is used at once (as before). A hold never lasts past job_hold_frames.
    unsigned job_hold=0;
    static constexpr unsigned job_hold_frames=600;
    bool page_shows(const uint32_t* upper,const Unit& u,const std::array<Item,equipment_slots>& items) const{
        using namespace viewer_shop;
        static constexpr int rows[6]={0,1,3,5,6,7};
        static constexpr Stat stats[6]={move,jump,speed,defense,magick,resistance};
        for(int i=0;i<6;++i)if(digits.read(upper,rows[i])!=stat_value(u,stats[i],items))return false;
        return true;
    }
    bool job_change_pending(const uint32_t* upper,int level,const Ram& r,const Unit& u){
        if(step!=Step::change_job || !was_shown || !unit.ok || !u.ok || u.record!=unit.record ||
           (u.job==unit.job && u.equipment==unit.equipment)){job_hold=0;return false;}
        std::array<Item,equipment_slots> next{};
        for(int g=0;g<equipment_slots;++g)next[static_cast<size_t>(g)]=viewer_shop::read_item(r,u.equipment[static_cast<size_t>(g)]);
        Unit after=u;after.evasion_base=0;
        const bool page=upper && level>=256 && info_top(upper);
        if(page && page_shows(upper,after,next)){job_hold=0;return false;}         // the game's page is the new unit
        const bool old=page && page_shows(upper,unit,equipment);                    // still the unit as it was
        // After the game restores list focus, an old comparison must not keep
        // the previous job on screen if its numbers are no longer visible.
        if(menu_state.page==viewer_jobs::UnitMenuPage::jobs && !old){job_hold=0;return false;}
        if(!old && job_hold==0){return false;}                                       // nothing readable: the record
        if(++job_hold>job_hold_frames){job_hold=0;return false;}
        return true;
    }
    // ---- Unit Info: another unit (L, R, a tap) ----------------------------------------------------
    // The game changes its unit pointer one picture before it draws that unit's page, whole, in one picture.
    // Until then the page's digits and icons are still the old unit's: so is everything shown here. The page's
    // number and name (never the same for two units of the clan) tell when it has been drawn. On Change Jobs the page
    // follows four pictures later (spare, Dec 22: L at 2430, the page at 2435).
    uint64_t page_owner=0;      // number and name as drawn at the last update
    unsigned unit_wait=0;
    static constexpr unsigned unit_wait_frames=12;
    static uint64_t owner_ink(const uint32_t* upper){
        uint64_t h=1469598103934665603ull;
        for(int y=0;y<14;++y)for(int x=0;x<118;++x){h^=upper[y*256+x]&0xffffffu;h*=1099511628211ull;}
        return h;
    }
    bool unit_change_pending(const uint32_t* upper,int level,bool menu,uint32_t s,const Unit& u){
        const bool page=upper && level>=256 && info_top(upper);
        const uint64_t now=page?owner_ink(upper):0,before=page_owner;
        page_owner=now;
        const bool same_page=(s==0 && step==Step::choose_unit) || (s==viewer_jobs::change_jobs_step && step==Step::change_job);
        if(!page || !before || !menu || !unit_menu || !same_page || !was_shown ||
           !unit.ok || !unit.roster || !u.ok || !u.roster || u.record==unit.record || now!=before ||
           ++unit_wait>unit_wait_frames){unit_wait=0;return false;}
        return true;
    }
    // Set Abilities with L or R: the same one picture between the game's pointer and its page (number and name above).
    bool ability_unit_pending(const uint32_t* upper,int level){
        const bool page=upper && level>=256;
        const uint64_t now=page?owner_ink(upper):0,before=page_owner;
        page_owner=now;
        if(!page || !before || now!=before || ++unit_wait>unit_wait_frames){unit_wait=0;return false;}
        return true;
    }
    void show(){
        if(complete()){active=true;was_shown=true;pending=0;}
        // A unit change while shown: kept (its two rows blank) only while the game is still redrawing
        // its page; once the page is settled and a value cannot be read, the game's page is shown.
        else active=was_shown && page_stable<page_stable_frames && ++pending<pending_frames;
    }
    bool taking_ability_page=false; // this picture: a unit is taken over on Set Abilities, not on its own page
    void update(const uint32_t* upper,const uint32_t* lower,const uint8_t* ram){
        taking_ability_page=false;
        read(upper,lower,ram);
        if(!taking_ability_page || !unit.ok)return;
        // That page shows none of the unit's numbers, and its card needs only the record: no waiting for them.
        active=was_shown=true;pending=0;
        if(!set_abilities){set_abilities=true;++version;}
        taking_ability_page=false;
    }
    // The Item List's upper screen has the colours of the unit's page, and after a look at the jobs of an item it also
    // has the step of Change Equipment. No unit is shown there, and none may be taken over when the list closes: its
    // card would be drawn in the light of the upper screen, which is still black then.
    static bool is_item_list_at_equipment_step(const Ram& ram, uint32_t step) {
        return step != 0 && viewer_unit_pages::items(ram).open;
    }
    void read(const uint32_t* upper,const uint32_t* lower,const uint8_t* ram){
        const Ram r{ram};
        if(!r.p){leave();return;}
        const uint32_t p=r.u32(unit_ptr_addr);
        const uint32_t s=r.u32(fitting_room_step_addr);
        if (is_item_list_at_equipment_step(r, s)) {
            leave();
            return;
        }
        const Unit u=read_unit(r,p);
        const bool menu=r.u32(fitting_room_flag_addr)==0;
        const bool same_ability_page=active && (u.record==unit.record || set_abilities) && menu_state.shows_abilities();
        menu_state=u.ok && u.roster && !u.is_recruit && menu?viewer_jobs::read_unit_menu(r,s,same_ability_page):viewer_jobs::UnitMenuState{};
        // In the fitting room: its unit is set and the screens show its info
        // page (at any brightness while fading), the black between the shop
        // room and it (both screens dark), or a short redraw between steps.
        const int level=info_level(upper);
        // Set Abilities: the game's ability page (CATEGORY list with MASTER marks) is what the player decides
        // with. v0.4 (lead, 2026-12-01: no snapping): when the drawn page is already up for this unit, the
        // layout stays and the game's own page is shown in the panel's place (shows_game_page); otherwise
        // the viewer's info-page layout shows it, as before.
        const bool own_abilities=upper && menu_state.shows_abilities(); // a unit of the roster, by the game's own menu
        if((own_abilities && (active || level>=256)) || (level>0 && abilities_top(upper))){
            if(active && u.ok && u.record==unit.record && s<=2){
                ability_unit_pending(upper,level);unit_wait=0; // remembers whose page is drawn
                if(!set_abilities){set_abilities=true;++version;}
                tracking=true;since_info=0;fade=level;
                return;
            }
            // Another unit by L or R (or the page was up before this unit was read): taken over here. An empty slot
            // has no category arrows, so abilities_top alone does not know this page.
            if(!own_abilities || s!=0){leave();return;}
            if(active && set_abilities && ability_unit_pending(upper,level))return;
            taking_ability_page=true;
        }
        if(set_abilities && !taking_ability_page){set_abilities=false;++version;}
        const bool black=level==0 && dark(upper) && dark(lower);
        since_info=level>0?0:since_info<1000?since_info+1:since_info;
        const bool jobs=s==viewer_jobs::change_jobs_step; // Change Jobs: the same page with a change column
        const bool here=u.ok && (s<=2 || jobs) && viewer_shop::item_table_ok(r) &&
                        (level>0 || black || (tracking && since_info<=hold_frames));
        if(!here){leave();return;}
        if(!taking_ability_page && unit_change_pending(upper,level,menu,s,u)){show();return;}
        tracking=true;
        if(level>0)fade=level;else if(black)fade=0;
        if(menu!=unit_menu){unit_menu=menu;++version;}
        step=jobs?Step::change_job:s==0?Step::choose_unit:s==2?Step::choose_slot:Step::try_item;
        job_change=jobs?viewer_jobs::read_job_change(r):viewer_jobs::JobChange{};
        const uint32_t hovered=r.u32(viewer_shop::selected_item_addr);
        const int hover=hovered>=1 && hovered<=static_cast<uint32_t>(viewer_shop::equipment_last)?static_cast<int>(hovered):0;
        if(step==Step::choose_unit || step==Step::change_job)was_id=0;
        if(step==Step::choose_slot){ // the hovered slot's item becomes the one replaced
            was_id=0;
            for(int g:u.equipment)if(g && g==hover)was_id=hover;
        }
        // Rebuild the content only when something it shows changes.
        uint64_t k=1469598103934665603ull;
        auto mix=[&](uint64_t v){k^=v;k*=1099511628211ull;};
        mix(p);mix(s);mix(static_cast<uint64_t>(hover));mix(static_cast<uint64_t>(was_id));
        for(int d:job_change.d)mix(static_cast<uint64_t>(static_cast<uint32_t>(d)));
        for(uint32_t o=0;o<0x54;o+=4)mix(r.u32(p+o));
        mix(static_cast<uint64_t>(u.a_ability_set_1));
        if(u.name_id==hero_name_id)for(int o=0;o<hero_name_bytes;o+=4)mix(r.u32(hero_name_addr+static_cast<uint32_t>(o)));
        text.find_text(r);
        if(!viewer_shop::group_ok(r,unit_names,unit_name_count)){
            unit_names=0;
            if(name_wait>0)--name_wait;
            else{name_wait=viewer_shop::Tracker::scan_frames;unit_names=viewer_shop::find_group(r,unit_name_count);}
        }
        if(!viewer_shop::group_ok(r,set_names,ability_set_name_count)){
            set_names=0;
            if(set_wait>0)--set_wait;
            else{set_wait=viewer_shop::Tracker::scan_frames;set_names=viewer_shop::find_group(r,ability_set_name_count);}
        }
        mix(text.charset);mix(text.item_names);mix(text.ability_names);mix(text.job_names);mix(unit_names);mix(set_names);
        if(k!=key && job_change_pending(upper,level,r,u)){show();return;} // Change Jobs: the game's page is not redrawn yet
        if(k==key){ // the game writes its page values a few frames after the page appears
            if(!evasion_known && is_time_to_find_evasion() && find_evasion(r))++version;
            read_page(upper,level);show();
            return;
        }
        // Change Jobs (v0.4): the game keeps no page values there, so a unit whose Evasion was known on
        // its unit page keeps it while only the step or the change column changes (same unit, job and
        // equipment: the same Evasion; the column is drawn beside it, not added to it).
        // The same holds for Attack/Evasion read from the game's drawn page: the fitting room's slot and
        // try-on pages show no stat digits, so a reading from the unit page is kept for the same unit
        // (before, the panel fell back to the side-by-side view there after 30 frames: candidate 5).
        const bool same=unit.ok && unit.record==u.record && unit.job==u.job && unit.equipment==u.equipment;
        const bool same_unit=evasion_known && same;
        const int kept_evasion=unit.evasion_base;
        const int kept_attack=same?drawn_attack:-1,kept_drawn_evasion=same?drawn_evasion:-1;const bool kept_page_attack=same && page_attack;
        key=k;unit=u;drawn_attack=drawn_evasion=-1;page_attack=false;page_stable=0;
        for(int g=0;g<equipment_slots;++g)named(r,equipment[static_cast<size_t>(g)],u.equipment[static_cast<size_t>(g)]);
        evasion_known=false;evasion_retry=0;
        if(!find_evasion(r) && same_unit){evasion_known=true;unit.evasion_base=kept_evasion;}
        if(!evasion_known && kept_drawn_evasion>=0){drawn_evasion=kept_drawn_evasion;drawn_attack=kept_attack;page_attack=kept_page_attack;}
        // After a job change the game's redrawn page already shows the new unit: its Attack and Evasion
        // are read from it at once (the six exact rows agree), so no row is ever blank.
        if(!evasion_known && step==Step::change_job && upper && level>=256 && info_top(upper) && page_shows(upper,unit,equipment)){
            const int a=digits.read(upper,4),e=digits.read(upper,2);
            if(a>=0 && e>=0){drawn_attack=a;drawn_evasion=e;page_attack=unit.roster && a!=stat_value(unit,viewer_shop::attack,equipment);}}
        effect_lines=0;
        if(effect_texts)for(int g=0;g<equipment_slots;++g){
            const int fx=equipment[static_cast<size_t>(g)].ok?equipment[static_cast<size_t>(g)].effect:0;
            if(fx<1 || fx>static_cast<int>(effect_texts->size()))continue;
            bool seen=false;for(int h=0;h<g;++h)seen|=equipment[static_cast<size_t>(h)].ok && equipment[static_cast<size_t>(h)].effect==fx;
            if(seen)continue;
            const std::string& raw=(*effect_texts)[static_cast<size_t>(fx-1)];
            viewer_law::decode(r,text.charset,reinterpret_cast<const uint8_t*>(raw.data()),raw.size(),
                               effect_line[static_cast<size_t>(effect_lines)].data(),effect_cap);
            if(effect_line[static_cast<size_t>(effect_lines)][0])++effect_lines;
        }
        named(r,shown,hover);
        shown_effect_line[0]=0;
        if(effect_texts && shown.ok && shown.effect>=1 && shown.effect<=static_cast<int>(effect_texts->size())){
            const std::string& raw=(*effect_texts)[static_cast<size_t>(shown.effect-1)];
            viewer_law::decode(r,text.charset,reinterpret_cast<const uint8_t*>(raw.data()),raw.size(),shown_effect_line.data(),effect_cap);
        }
        viewer_shop::decode(r,text.charset,unit_names,u.name_id,name,viewer_shop::name_cap);
        if(u.name_id==hero_name_id && r.u8(hero_name_addr)){
            int n=0;
            for(int o=0;o<hero_name_bytes;++o){
                const uint8_t b=r.u8(hero_name_addr+static_cast<uint32_t>(o));
                if(!b || b>=0xC0)break;
                name[n++]=viewer_shop::charset_char(r,text.charset,b);
            }
            name[n]=0;
        }
        viewer_shop::decode(r,text.charset,text.job_names,u.job,job_name,viewer_shop::name_cap);
        {
            const int sets[2]={u.a_ability_set_1,u.a_ability_set_2},abilities[2]={u.r_ability,u.p_ability};
            for(int j=0;j<2;++j){
                char* a=ability_line[static_cast<size_t>(j)].data();char* b=ability_line[static_cast<size_t>(j+2)].data();a[0]=b[0]=0;
                if(sets[j])viewer_shop::decode(r,text.charset,set_names,sets[j],a,viewer_shop::name_cap);
                if(abilities[j])viewer_shop::decode(r,text.charset,text.ability_names,abilities[j],b,viewer_shop::name_cap);
            }
        }
        ++version;
        read_page(upper,level);show();
    }
    // The page's value of stat `s`: Attack and Evasion of a battle unit outside the roster, and
    // Evasion when the game's working value was not found, as the game drew them (drawn_attack/_evasion).
    int value(viewer_shop::Stat s) const{
        if(s==viewer_shop::attack && attack_from_page())return drawn_attack;
        if(s==viewer_shop::evasion && !(unit.roster && evasion_known))return drawn_evasion;
        return stat_value(unit,s,equipment);
    }
    // Shown stat now, and with the tried item in place of the slot's item.
    int now(int i) const{return stat_value(unit,stat_order[i],equipment);}
    // Whether the value of stat `s` is known exactly (see value()).
    bool stat_known(viewer_shop::Stat s) const{return value(s)>=0;}
    int with_tried(viewer_shop::Stat s) const{
        std::array<Item,equipment_slots> g=equipment;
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
// v0.4 Unit Info colours, sampled from the game's own Unit Info page (Moorabella,
// frame 19440): the unit number, the Lv./EXP. labels, the HP and MP labels, the
// bars' outline and empty part, the HP bar, and the EXP bar's yellow-to-orange run.
// The MP bar is drawn in the MP label's pink (MP is 0 outside battles, so the page's
// own MP fill has not been sampled yet).
constexpr uint32_t c_unit_number=0x28b2e3,c_exp_label=0xbaa238,c_hp_label=0x49aaaa,c_mp_label=0xeba292,
                   c_meter_edge=0x002838,c_meter_empty=0x003051,c_hp_fill=0x28d3e3,c_mp_fill=0xeba292,
                   c_exp_from=0xf3ba20,c_exp_to=0xe35920;
inline uint32_t blend(uint32_t a,uint32_t b,int i,int n){
    if(n<=0)return a;
    uint32_t v=0;
    for(int s=0;s<24;s+=8){const int x=static_cast<int>((a>>s)&255u),y=static_cast<int>((b>>s)&255u);v|=static_cast<uint32_t>(x+(y-x)*i/n)<<s;}
    return v;
}
// How the Unit Info page's content fits a panel: spacing, stats in two columns,
// the game's item icons, and the empty ABILITIES rows (the DS shows an empty tag).
// `icon_rows`: when not every item can have its icon, how many rows still get one (owner:
// "no shrinking, but icons for weapons are very important": weapons first, at full size).
struct InfoFit {int lh=10,bh=12;bool two_columns=false,icons=false,empty_rows=true;int icon_rows=0;
                int gap() const{return lh<10?0:2;}}; // the space above each section bar (none when tight)
inline int info_height(const InfoFit& f,int equipment_rows,int ability_rows,int empty_rows){
    const int head=3+12+f.lh;                       // number, name, Lv.; the job
    const int meters=3*f.lh;                        // EXP., HP, MP
    const int stats=f.gap()+f.bh+(f.two_columns?3:shown_stats)*f.lh;
    const int with_icon=f.icons?equipment_rows:std::min(f.icon_rows,equipment_rows);
    const int gear=f.gap()+f.bh+std::max(1,equipment_rows)*f.lh+with_icon*(icon_row_h-f.lh);
    const int abilities=f.gap()+f.bh+(ability_rows+(f.empty_rows?empty_rows:0))*f.lh;
    return head+meters+stats+gear+abilities;
}
// Two stat columns (owner, 2026-11-30: the left value ran into the right word, "57 Defense"):
// the left column (Attack, Magick, Speed) as wide as its longest word and a two-digit value,
// the right column (Defense, Resistance, Evasion) ending at the panel's right edge, and the
// space between them split by a thin rule in the panel's line colour.
struct InfoColumns {int left_value=0,divider=0,right_word=0;};
inline InfoColumns info_columns(int left,int right){
    int w0=0,w1=0;
    for(int i=0;i<shown_stats;++i)(i%2?w1:w0)=std::max(i%2?w1:w0,viewer_shop::text_w(stat_name[i]));
    InfoColumns c;
    c.left_value=left+2+w0+1+viewer_shop::text_w("99");
    c.right_word=std::max(c.left_value+3,right-w1-1-viewer_shop::text_w("99"));
    c.divider=(c.left_value+c.right_word)/2;
    return c;
}
// The first layout that fits `bottom` (else the last; rows that do not fit are left out).
// `two_columns_ok`: every stat's word and value fit their half (stats reach three digits; owner
// 2026-11-30), else the stats stay in one column as on the game's page.
inline InfoFit info_fit(int bottom,bool icons,int equipment_rows,int ability_rows,int empty_rows,bool two_columns_ok=true){
    const InfoFit options[]={{10,12,false,true,true},{10,12,true,true,true},{9,11,true,true,true},{9,11,true,true,false},
                             {10,12,false,false,true},{10,12,true,false,true},{9,11,true,false,true},{9,11,true,false,false}};
    InfoFit last{};
    for(InfoFit f:options){
        if(!f.icons)break;
        if(!icons || (f.two_columns && !two_columns_ok))continue;
        last=f;
        if(info_height(f,equipment_rows,ability_rows,empty_rows)<=bottom)return f;
    }
    // Not every item fits with its icon: the text layout that fits and leaves room for the most
    // full-size icon rows (the earlier, roomier layout on a tie).
    InfoFit best{};bool found=false;
    for(InfoFit f:options){
        if(f.icons || (f.two_columns && !two_columns_ok))continue;
        const int spare=bottom-info_height(f,equipment_rows,ability_rows,empty_rows);
        if(spare<0){last=f;continue;}
        f.icon_rows=icons?std::min(equipment_rows,spare/(icon_row_h-f.lh)):0;
        if(!found || f.icon_rows>best.icon_rows){best=f;found=true;}
    }
    return found?best:last;
}
// Item icons to paint after the Unit Info recolouring (so the game's icon colours stay as they are).
struct IconDraws {bool wide=false; // the blocks of render_wide: no change column, so the numbers may stand further right
    bool words=true; // false: the page without its texts (dev_battle_unit_info.hpp writes them)
    std::array<std::array<int,4>,equipment_slots+1> d{};int n=0;
    void add(int x,int y,int id,int pal){if(n<static_cast<int>(d.size()))d[static_cast<size_t>(n++)]={x,y,id,pal};}
    // The game's page sprites (painted after the recolouring too).
    struct Sprite {int x=0,y=0;viewer_shop::PageSprite s{0,0,0,0};};
    std::array<Sprite,24> sprites{};int sprite_n=0;
    void sprite(int x,int y,const viewer_shop::PageSprite& s){if(sprite_n<static_cast<int>(sprites.size()))sprites[static_cast<size_t>(sprite_n++)]={x,y,s};}};
// ---- the Unit Info page in the panel (v0.4; owner: fixed spots, the game's own art) ------------
// As the game lays out its own page, compact (owner: "push things down so there's not so much
// spacing"): at the top the portrait circle with the game's silhouette, the number, name and job;
// Lv./EXP., HP and MP with their bars across the panel; then the eight stats in the game's order
// (left) beside EQUIPMENT (right: five rows with item icons, the game's empty-slot disc); then
// ABILITIES with the game's A / R / P tags. The game's pieces (tags, header lettering, empty-slot
// disc, silhouette) come from the player's own cartridge (viewer_shop::PageArt); without that file
// the panel draws its own stand-ins in the same places. Every row has a fixed place.
constexpr viewer_shop::Stat page_stats[8]={viewer_shop::move,viewer_shop::jump,viewer_shop::evasion,viewer_shop::speed,
                                           viewer_shop::attack,viewer_shop::defense,viewer_shop::magick,viewer_shop::resistance};
constexpr int page_row=13,page_item_row=17,page_tag_row=16,page_top_h=36,page_header_h=11,page_effect_row=11;
constexpr int page_columns_y=4+page_top_h+3*page_row+4;                                    // stats | EQUIPMENT
constexpr int page_columns_h=std::max(8*page_row,page_header_h+5*page_item_row);
constexpr int page_abilities_y=page_columns_y+page_columns_h+4;                            // ABILITIES
constexpr int page_min_h=page_abilities_y+page_header_h+4*page_tag_row+4;                 // the page's last row
inline bool two_column_page(int pw,int ph){return pw>=viewer_shop::panel_two_column_w && ph>=page_min_h;}
// The game's empty equipment slot: a plain 15 x 15 disc in the page's darker blue (stand-in for its sprite).
constexpr const char* empty_slot[15]={".....#####.....","...#########...","..###########..",".#############.",".#############.",
    "###############","###############","###############","###############","###############",".#############.",
    ".#############.","..###########..","...#########...",".....#####....."};
// The portrait circle's colours (the game's page: dark ring, blue face).
constexpr uint32_t c_portrait_ring=0x002849,c_portrait_face=0x0069aa;
// The page's stat numbers and, while an item is tried on, its changes (the game's page: light
// cyan numbers, cyan "+2", salmon "-2"; fitting room, frame 4680).
constexpr uint32_t c_page_value=0x61fbfb,c_page_up=0x28d3e3,c_page_down=0xeb8271;
inline void draw_info_page(const Tracker& t,const viewer_shop::Canvas& cv,int pw,int ph,const viewer_shop::ItemIcons* icons,
                           const viewer_shop::IconMemory* memory,IconDraws* draws,const viewer_shop::PageArt* art){
    using namespace viewer_shop;
    const bool game_art=art && art->ok() && draws;
    const int l0=5,r1=pw-5,mid=pw/2,lc1=mid-4,rc0=mid+4,lh=page_row;
    const bool words=!draws || draws->words;
    auto text=[&](int x,int y,const char* s,uint32_t ink,int right){if(words)cv.text(x,y,s,ink,right);};
    auto sprite=[&](int x,int y,const PageSprite& s){if(game_art)draws->sprite(x,y,s);};
    auto header=[&](int x0,int x1,int y,const PageSprite* a,const PageSprite* b,const char* label){
        cv.box(x0-2,y+page_header_h-2,x1-x0+4,1,c_line);
        if(game_art){sprite(x0,y,*a);sprite(x0+a->w,y,*b);}
        else cv.text(x0,y,label,c_bar_text,x1);
    };
    // Top: the portrait circle with the unit's race silhouette (as the game picks it), the number, name and job.
    {
        const int cx=4+17,cy=4+17;
        for(int y=-17;y<=17;++y)for(int x=-17;x<=17;++x){const int d=x*x+y*y;
            if(d<=17*17)cv.put(cx+x,cy+y,d>=15*15?c_portrait_ring:c_portrait_face);}
        // The figure is not centred in its sprite (its box: x 3..21, y 4..29 of 32): centre the figure, not the sprite.
        // The game draws every head at the same spot, so the offset is the same for all eight.
        sprite(cx-12,cy-16,race_silhouette(t.unit.race));
        const int x0=4+36;
        int nx=x0;
        if(t.unit.unit_number>0 || !t.unit.roster || t.unit.is_recruit){char no[8];std::snprintf(no,sizeof no,"%02d",t.unit.unit_number);text(x0,8,no,c_unit_number,r1);nx+=text_w(no)+3;}
        text(nx,8,name_or(t.name,"?"),c_bright,r1);
        text(x0+2,22,name_or(t.job_name,"?"),c_dim,r1);
    }
    // Lv. and EXP., HP, MP across the panel (the bars run to the right edge).
    int y=4+page_top_h;
    auto bar=[&](int bx,int yy,int filled,int total,uint32_t from,uint32_t to){
        const int bw=r1-bx;if(bw<8)return;
        cv.box(bx,yy+1,bw,6,c_meter_edge);cv.box(bx+1,yy+2,bw-2,4,c_meter_empty);
        const int inner=bw-2,n=total>0?std::clamp(inner*filled/total,0,inner):0;
        for(int i=0;i<n;++i)cv.box(bx+1+i,yy+2,1,4,blend(from,to,i,inner-1));
    };
    {
        const int vx=l0+text_w("EXP.")+3+text_w("999/999"); // the values' right edge (HP, MP)
        char lv[8],ex[8],v[16];std::snprintf(lv,sizeof lv,"%d",t.unit.level);std::snprintf(ex,sizeof ex,"%d",t.unit.exp);
        text(l0,y,"Lv.",c_exp_label,r1);text(l0+text_w("Lv. 99")-text_w(lv),y,lv,c_bright,r1);
        const int ex_x=l0+text_w("Lv. 99")+6;
        text(ex_x,y,"EXP.",c_exp_label,r1);
        const int exv=ex_x+text_w("EXP.")+2;
        text(exv,y,ex,c_bright,exv+text_w("99")+1);
        bar(exv+text_w("99")+3,y,t.unit.exp,100,c_exp_from,c_exp_to);y+=lh;
        std::snprintf(v,sizeof v,"%d/%d",t.unit.hp,t.unit.max_hp);
        text(l0,y,"HP",c_hp_label,r1);text(vx-text_w(v),y,v,c_bright,vx+1);bar(vx+4,y,t.unit.hp,t.unit.max_hp,c_hp_fill,c_hp_fill);y+=lh;
        std::snprintf(v,sizeof v,"%d/%d",t.unit.mp,t.unit.max_mp);
        text(l0,y,"MP",c_mp_label,r1);text(vx-text_w(v),y,v,c_bright,vx+1);bar(vx+4,y,t.unit.mp,t.unit.max_mp,c_mp_fill,c_mp_fill);
    }
    // The eight stats (left) beside EQUIPMENT (right), split by a thin rule.
    y=page_columns_y;
    cv.box(mid,y,1,page_columns_h,c_line);
    // Each stat: its value, and beside it (a fixed column, as on the game's page) the change the
    // tried item makes ("+2" / "-2"; blank when none).
    const bool trying=t.step==Step::try_item && t.shown.ok;
    int value_right=lc1-text_w("+99")-1;
    // One fixed column, wide enough for the longest word beside three digits ("Resistance 999" was cut).
    if(draws && draws->wide)for(viewer_shop::Stat st:page_stats)
        value_right=std::max(value_right,l0+2+text_w(stat_label[st])-1+text_w("999")+1);
    for(viewer_shop::Stat st:page_stats){
        // Never a guessed number (see Tracker::value): the panel is only shown once every value is known.
        const int n=t.value(st);
        char v[8];number(v,n);
        if(n<0)v[0]=0; // only while the game redraws its page for the next unit (Tracker::show)
        text(l0+2,y,stat_label[st],c_text,value_right-text_w(v)-1);
        text(value_right-text_w(v)+1,y,v,c_page_value,value_right+2);
        if(trying){
            const int base=stat_value(t.unit,st,t.equipment),w=t.with_tried(st); // the change the item makes
            if(n>=0 && w!=base){char d[8];number(d,w-base,true);text(lc1-text_w(d)+1,y,d,w>base?c_page_up:c_page_down,lc1+2);}
        }else if(t.step==Step::change_job){ // Change Jobs: the game's own change column for the highlighted job
            const int c=t.job_change.of(st);
            if(n>=0 && c){char d[8];number(d,c,true);text(lc1-text_w(d)+1,y,d,c>0?c_page_up:c_page_down,lc1+2);}
        }
        y+=lh;
    }
    y=page_columns_y;
    header(rc0,r1,y,&sprite_equipment_1,&sprite_equipment_2,"EQUIPMENT");y+=page_header_h;
    const bool with_icons=icons && icons->ok() && draws;
    auto pal_of=[&](int id){return memory?memory->get(id):0;};
    if(trying){ // as on the game's page: only the item being tried on
        if(with_icons)draws->add(rc0,y+1,t.shown.id,pal_of(t.shown.id));
        text(rc0+18,y+5,name_or(t.shown.name,"?"),c_bright,r1);
    }else for(int slot=0;slot<equipment_slots;++slot){
        const Item& it=t.equipment[static_cast<size_t>(slot)];
        if(!it.ok){
            if(game_art)sprite(rc0,y+1,sprite_empty_slot);
            else for(int j=0;j<15;++j)for(int i=0;i<15;++i)if(empty_slot[j][i]=='#')cv.put(rc0+i,y+1+j,c_bar);
        }else{
            const bool hovered=t.step==Step::choose_slot && t.shown.ok && it.id==t.shown.id;
            if(hovered)cv.bullet(rc0-4,y+5);
            if(with_icons)draws->add(rc0,y+1,it.id,pal_of(it.id));
            text(rc0+18,y+5,name_or(it.name,"?"),hovered?c_bright:c_text,r1);
        }
        y+=page_item_row;
    }
    // ABILITIES: the job's A-Ability set, the second set, R, P, each with the game's tag.
    y=page_abilities_y;
    header(l0,r1,y,&sprite_abilities_1,&sprite_abilities_2,"ABILITIES");y+=page_header_h;
    static constexpr const PageSprite* tag_sprite[4]={&sprite_tag_a,&sprite_tag_a,&sprite_tag_r,&sprite_tag_p};
    constexpr int kinds[4]={viewer_shop::a_ability,viewer_shop::a_ability,viewer_shop::r_ability,viewer_shop::p_ability};
    if(trying){ // the abilities the tried item teaches (as on the game's page), each with its type's tag
        for(int k=0;k<t.shown.ability_count && k<viewer_shop::max_abilities;++k){
            bool seen=false;for(int j=0;j<k;++j)seen|=t.shown.ability[static_cast<size_t>(j)]==t.shown.ability[static_cast<size_t>(k)];
            if(seen)continue;
            const int kind=viewer_shop::ability_kind(t.shown.ability[static_cast<size_t>(k)]);
            const PageSprite& s=kind==viewer_shop::r_ability?sprite_tag_r:kind==viewer_shop::p_ability?sprite_tag_p:sprite_tag_a;
            if(game_art)sprite(l0,y,s);else cv.tag(l0+3,y+4,kind);
            text(l0+19,y+4,name_or(t.shown.ability_name[static_cast<size_t>(k)].data(),"?"),c_bright,r1);
            y+=page_tag_row;
        }
        y=page_abilities_y+page_header_h+4*page_tag_row;
    }else for(int k=0;k<4;++k){
        if(game_art)sprite(l0,y,*tag_sprite[k]);else cv.tag(l0+3,y+4,kinds[k]);
        const char* line=t.ability_line[static_cast<size_t>(k)].data();
        if(line[0])text(l0+19,y+4,line,c_bright,r1);
        y+=page_tag_row;
    }
    // The equipment's effects, in the game's own lines (no header: each line says what it is).
    const int bottom=trying?ph-20:ph-2; // the try-on view keeps its A Buy / A Equip bar
    if(trying && t.shown_effect_line[0]){
        y+=3;cv.box(l0-2,y,r1-l0+4,1,c_line);y+=4;
        const viewer_law::Painter paint{cv.out,cv.pw,cv.ph};
        if(y+page_effect_row<=bottom)paint.text(l0+2,y,t.shown_effect_line.data(),c_text,c_shadow,r1);
    }else if(!trying && t.effect_lines>0){
        y+=3;cv.box(l0-2,y,r1-l0+4,1,c_line);y+=4;
        const viewer_law::Painter paint{cv.out,cv.pw,cv.ph};
        for(int k=0;k<t.effect_lines && y+page_effect_row<=bottom;++k){
            paint.text(l0+2,y,t.effect_line[static_cast<size_t>(k)].data(),c_text,c_shadow,r1);
            y+=page_effect_row;
        }
    }
}
inline void draw_panel(const Tracker& t,uint32_t* out,int pw,int ph,const viewer_shop::ItemIcons* icons=nullptr,
                       const viewer_shop::IconMemory* memory=nullptr,IconDraws* draws=nullptr,const viewer_shop::PageArt* art=nullptr){
    using namespace viewer_shop;
    const Canvas cv{out,pw,ph};
    if(!cv.ok())return;
    cv.frame();
    const bool trying=t.step==Step::try_item && t.shown.ok;
    // Unit and slot views (owner, 2026-11-30): no A/B bar here. The game's own (B) tab is the B,
    // which leaves the panel's height to the item icons. Trying an item on keeps the bar: "A Buy" / "A Equip".
    const int foot=trying?cv.foot(t.unit_menu?"Equip":"Buy"):ph-1;
    if(!t.unit.ok)return;
    if(two_column_page(pw,ph)){draw_info_page(t,cv,pw,ph,icons,memory,draws,art);return;}
    const int left=5,right=pw-5,bottom=foot-1;
    // Columns of the comparison: now | new | difference.
    const int now_r=pw-46,new_r=pw-24;
    // Tight spacing on small panels (as the shop panel does).
    const int abilities=trying?t.shown.ability_count:0;
    const int want=4+12+line_h+(trying?12+13+9:9+12)+12+shown_stats*line_h+(trying?(abilities?12+2*abilities*line_h:0):12+equipment_slots*line_h);
    bool tight=want>bottom-2;
    // The game's item icons (v0.4): 16-pixel equipment rows (18 for the tried item's
    // title). They take tight text spacing if needed; without room for that, no icons.
    int equipment_rows=0;for(const Item& it:t.equipment)equipment_rows+=it.ok?1:0;
    auto need=[&](int lh,int bh){
        const int head=4+12+lh;                                    // name, job
        if(trying)return head+bh+18+lh+2+bh+shown_stats*lh+(abilities?2+bh+2*abilities*lh:0);
        return head+lh+2+bh+shown_stats*lh+2+bh+equipment_rows*icon_row_h; // HP/MP, stats, equipment
    };
    bool with_icons=false;
    if(icons && icons->ok() && draws){
        if(need(line_h,12)<=bottom)with_icons=true,tight=false;
        else if(need(9,11)<=bottom)with_icons=true,tight=true;
    }
    InfoFit info{};
    if(!trying){ // the Unit Info page's content (v0.4)
        int ability_rows=0,empty_rows=0;
        for(const auto& line:t.ability_line)(line[0]?ability_rows:empty_rows)+=1;
        bool two_ok=true; // each stat's word and value fit their half of the panel
        {const InfoColumns c=info_columns(left,right);char v[8];
         for(int i=0;i<shown_stats;++i){number(v,t.now(i));
             const int x0=i%2?c.right_word:left+2,x1=i%2?right:c.left_value;
             two_ok&=x0+text_w(stat_name[i])<=x1-text_w(v)-1;}}
        info=info_fit(bottom,icons && icons->ok() && draws,equipment_rows,ability_rows,empty_rows,two_ok);
        tight=info.lh<line_h;with_icons=info.icons || info.icon_rows>0;
    }
    const int lh=tight?9:line_h,bh=tight?11:12;
    auto pal_of=[&](int id){return memory?memory->get(id):0;};
    int y=trying?4:3;
    auto fits=[&](int h){return y+h<=bottom;};
    char a[8],b[8],d[8];
    // Unit: name and level, then the job (long names and jobs never collide).
    {
        char lv[16];std::snprintf(lv,sizeof lv,"Lv. %d",t.unit.level); // the DS Unit Info wording
        const int w=text_w(lv);
        int nx=left;
        if(!trying && (t.unit.unit_number>0 || !t.unit.roster || t.unit.is_recruit)){ // the page's unit number ("01"; a guest's "00")
            char no[8];std::snprintf(no,sizeof no,"%02d",t.unit.unit_number);
            cv.text(left,y+1,no,c_unit_number,right-w-3);nx+=text_w(no)+3;
        }
        cv.text(nx,y+1,name_or(t.name,"?"),c_bright,right-w-3);
        cv.text(right-w+1,y+1,lv,c_dim,right+2);
        y+=12;
        cv.text(left+2,y,name_or(t.job_name,"?"),c_dim,right);
        y+=lh;
    }
    if(trying){
        cv.bar(y,t.unit_menu?"CHANGE TO":"TRYING ON");y+=bh;
        if(with_icons){draws->add(left,y+1,t.shown.id,pal_of(t.shown.id));cv.text(left+19,y+5,name_or(t.shown.name,"?"),c_bright,right);y+=18;}
        else{cv.text(left,y+2,name_or(t.shown.name,"?"),c_bright,right);y+=tight?11:13;}
        const char* was=nullptr;
        for(const Item& it:t.equipment)if(it.ok && it.id==t.was_id)was=it.name;
        char line[48];std::snprintf(line,sizeof line,"was %s",was?name_or(was,"?"):"nothing");
        cv.text(left+2,y,line,c_dim,right);y+=lh+2;
        cv.bar(y,"STATS","now  new");y+=bh;
        // All eight stats in the game's order, now and with the tried item (fixed rows).
        for(viewer_shop::Stat s:page_stats){
            if(!fits(lh))break;
            const int n=stat_value(t.unit,s,t.equipment),w=t.with_tried(s);
            number(a,n);number(b,w);
            const uint32_t ink=w>n?0x86e7ae:w<n?0xd73c1c:c_text; // green up, red down (the game's element hues)
            cv.text(left+2,y,stat_label[s],c_text,now_r-text_w(a)-2);
            cv.text(now_r-text_w(a),y,a,c_dim,now_r+1);
            cv.text(new_r-text_w(b),y,b,ink,new_r+1);
            if(w!=n){number(d,w-n,true);cv.text(right-text_w(d)+1,y,d,ink,right+2);}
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
    // Choosing a unit or a slot: the game's Unit Info page (v0.4): EXP., HP and MP
    // with their bars, the stats as they are, the equipment and the abilities.
    {
        const int vx=left+2+text_w("EXP.")+2+text_w("999/999"); // the values' right edge
        auto meter=[&](const char* label,uint32_t label_ink,const char* value,int filled,int total,uint32_t from,uint32_t to){
            if(!fits(lh))return;
            cv.text(left+2,y,label,label_ink,vx);
            cv.text(vx-text_w(value),y,value,c_bright,vx+1);
            const int bx=vx+3,bw=right-bx;
            if(bw>=8){
                cv.box(bx,y+1,bw,6,c_meter_edge);cv.box(bx+1,y+2,bw-2,4,c_meter_empty);
                const int inner=bw-2,n=total>0?std::clamp(inner*filled/total,0,inner):0;
                for(int i=0;i<n;++i)cv.box(bx+1+i,y+2,1,4,blend(from,to,i,inner-1));
            }
            y+=lh;
        };
        char v[16];
        std::snprintf(v,sizeof v,"%d",t.unit.exp);meter("EXP.",c_exp_label,v,t.unit.exp,100,c_exp_from,c_exp_to);
        std::snprintf(v,sizeof v,"%d/%d",t.unit.hp,t.unit.max_hp);meter("HP",c_hp_label,v,t.unit.hp,t.unit.max_hp,c_hp_fill,c_hp_fill);
        std::snprintf(v,sizeof v,"%d/%d",t.unit.mp,t.unit.max_mp);meter("MP",c_mp_label,v,t.unit.mp,t.unit.max_mp,c_mp_fill,c_mp_fill);
    }
    y+=info.gap();cv.bar(y,"STATS");y+=bh;
    if(info.two_columns){ // three rows of two: Attack Defense / Magick Resistance / Speed Evasion
        const InfoColumns c=info_columns(left,right);
        cv.box(c.divider,y,1,3*lh-1,c_line);
        for(int row=0;row<3 && fits(lh);++row){
            for(int col=0;col<2;++col){
                const int i=row*2+col,x0=col?c.right_word:left+2,x1=col?right:c.left_value;
                number(a,t.now(i));
                cv.text(x0,y,stat_name[i],c_text,x1-text_w(a)-1);
                cv.text(x1-text_w(a)+1,y,a,c_gold,x1+2);
            }
            y+=lh;
        }
    }else for(int i=0;i<shown_stats && fits(lh);++i){
        number(a,t.now(i));
        cv.text(left+2,y,stat_name[i],c_text,right-text_w(a)-2);
        cv.text(right-text_w(a)+1,y,a,c_gold,right+2);
        y+=lh;
    }
    if(!fits(bh+lh))return;
    y+=info.gap();cv.bar(y,"EQUIPMENT");y+=bh;
    bool any=false;
    // Which items show their icon: all, or (short of room) weapons first, then the rest in slot order.
    std::array<bool,equipment_slots> icon_row{};
    if(with_icons){
        int left_rows=info.icons?equipment_slots:info.icon_rows;
        for(int pass=0;pass<2;++pass)
            for(int k=0;k<equipment_slots && left_rows>0;++k){
                const Item& it=t.equipment[static_cast<size_t>(k)];
                if(!it.ok || icon_row[static_cast<size_t>(k)] || (pass==0)!=viewer_shop::is_weapon(it))continue;
                icon_row[static_cast<size_t>(k)]=true;--left_rows;
            }
    }
    for(int slot=0;slot<equipment_slots;++slot){
        const Item& it=t.equipment[static_cast<size_t>(slot)];
        const bool with_icon=icon_row[static_cast<size_t>(slot)];
        const int rh=with_icon?icon_row_h:lh;
        if(!it.ok || !fits(rh))continue;
        any=true;
        const bool hovered=t.step==Step::choose_slot && t.shown.ok && it.id==t.shown.id;
        if(with_icon){
            if(hovered)cv.bullet(left+1,y+3);
            draws->add(left+4,y,it.id,pal_of(it.id));
            cv.text(left+22,y+3,name_or(it.name,"?"),hovered?c_bright:c_text,right);
        }else{ // names line up with the icon rows' names when some rows have icons
            const int nx=with_icons?left+22:left+5;
            if(hovered)cv.bullet(nx-4,y);
            cv.text(nx,y,name_or(it.name,"?"),hovered?c_bright:c_text,right);
        }
        y+=rh;
    }
    if(!any && fits(lh)){cv.text(left+2,y,"Nothing equipped",c_dim,right);y+=lh;}
    // ABILITIES as on the game's page: the job's A-Ability set, the second set, R, P.
    if(!fits(bh+lh))return;
    y+=info.gap();cv.bar(y,"ABILITIES");y+=bh;
    constexpr int kinds[4]={viewer_shop::a_ability,viewer_shop::a_ability,viewer_shop::r_ability,viewer_shop::p_ability};
    for(int k=0;k<4 && fits(lh);++k){
        const char* line=t.ability_line[static_cast<size_t>(k)].data();
        if(!line[0] && !info.empty_rows)continue;
        cv.tag(left+1,y,kinds[k]);
        if(line[0])cv.text(left+12,y,line,c_bright,right);
        y+=lh;
    }
}

using viewer_shop::unit_info_colours;using viewer_shop::unit_info_colour; // the Unit Info menu's panel colours
// Draw the fitting-room panel into `out` (pw x ph, 0x00RRGGBB, row stride pw),
// at the brightness of the game's fade (black while both screens are black).
// ---- the game's bottom tab on the play screen ---------------------------------------------
// The game shows its own button tabs at the play screen's right edge: an orange tab with a white
// button disc ("(X) Item List" at the bottom of the Unit Info list). Colours sampled from the
// game's tab (Moorabella, frame 19300). v0.4.3 (decision 3 "Delete"): the newly drawn "(A) Select"
// tab the non-widescreen layout stacked above it (draw_a_tab, a_tab_label) is gone; the selected-unit
// card still looks for the game's tab.
constexpr uint32_t c_tab_edge=0x652c0c,c_tab_light=0xffcf55,c_tab_body=0xe7a634,c_tab_shade=0xae5d14,c_tab_black=0x000000;
// Is the game's bottom tab ("(X) Item List", rows 177..190) at the play screen's lower right? Its top edge,
// highlight, body, lower shade and bottom edge along the right end (all 14 rows). The body only at the very end: a longer
// label (Spanish) has its letters up to column 250.
inline bool x_tab_at_bottom(const uint32_t* lower){
    using viewer_shop::close_to;using viewer_shop::px;
    if(!lower)return false;
    for(int x:{236,246,254})
        if(!close_to(px(lower,x,177),c_tab_edge,8) || !close_to(px(lower,x,178),c_tab_light,8) ||
           !close_to(px(lower,x,189),c_tab_shade,8) || !close_to(px(lower,x,190),c_tab_black,8))return false;
    return close_to(px(lower,254,182),c_tab_body,8);
}
// v0.4 (lead, 2026-12-01): on the slot step (fitting room and Unit Info > Change Equipment) the game's own
// upper page shows the highlighted item's abilities with AP progress, MASTER marks and the teaching job:
// information players plan with, which the drawn page does not carry (AP is not mapped). So on that step
// the game's own page is shown in the panel's place (same fixed panel column, one scale, never stretched),
// and the layout stays as it is (nothing snaps).
// Unit Info > Set Abilities likewise: the game's ability page (CATEGORY list, MASTER marks).
inline bool shows_game_page(const Tracker& t){return t.active && (t.step==Step::choose_slot || t.set_abilities);}
// The game's empty-slot disc on the brown shop / fitting-room panel (owner, 2026-12-01: the blue disc belongs
// to the blue Unit Info page only). The same sprite, its shades moved onto the brown panel's own ramp: its
// darkest pixel takes the panel's dark bar colour, its lightest the panel's line colour, in between by
// brightness, so the disc keeps the game's shading and sits darker than the panel's fill.
constexpr uint32_t c_slot_dark=viewer_shop::c_bar,c_slot_light=viewer_shop::c_line;
inline int luma(uint32_t c){return static_cast<int>(((c>>16)&255u)*77u+((c>>8)&255u)*150u+(c&255u)*29u)>>8;}
inline void empty_slot_brown(const viewer_shop::Canvas& cv,int x,int y,const viewer_shop::PageArt& art,const viewer_shop::PageSprite& s){
    int lo=256,hi=-1;
    for(int j=0;j<s.h;++j)for(int i=0;i<s.w;++i){const int v=art.at(s.tile,s.w,i,j);
        if(v){const int l=luma(art.rgb[static_cast<size_t>(s.pal*16+v)]);lo=std::min(lo,l);hi=std::max(hi,l);}}
    for(int j=0;j<s.h;++j)for(int i=0;i<s.w;++i){const int v=art.at(s.tile,s.w,i,j);
        if(v)cv.put(x+i,y+j,blend(c_slot_dark,c_slot_light,luma(art.rgb[static_cast<size_t>(s.pal*16+v)])-lo,std::max(1,hi-lo)));}
}
inline void render(const Tracker& t,uint32_t* out,int pw,int ph,const viewer_shop::ItemIcons* icons=nullptr,
                   const viewer_shop::IconMemory* memory=nullptr,const viewer_shop::PageArt* art=nullptr,bool edge_fade=true,bool words=true){
    IconDraws draws;draws.wide=!edge_fade;draws.words=words;
    draw_panel(t,out,pw,ph,icons,memory,&draws,art);
    if(out && pw>0 && ph>0 && t.unit_menu)
        for(size_t i=0,n=static_cast<size_t>(pw)*static_cast<size_t>(ph);i<n;++i)out[i]=unit_info_colour(out[i]);
    // The game's soft edge inside the frame (owner), in the page's colours (not for render_wide's blocks).
    if(out && pw>0 && ph>0 && edge_fade)
        viewer_shop::frame_fade(out,pw,ph,t.unit_menu?unit_info_colour(viewer_shop::c_fill):viewer_shop::c_fill,
                                t.unit_menu?unit_info_colour(viewer_shop::c_rim):viewer_shop::c_rim);
    if(icons && icons->ok()){
        const viewer_shop::Canvas cv{out,pw,ph};
        for(int k=0;k<draws.n;++k){const auto& d=draws.d[static_cast<size_t>(k)];cv.item_icon(d[0],d[1],*icons,d[2],d[3]);}
    }
    if(art && art->ok()){
        const viewer_shop::Canvas cv{out,pw,ph};
        for(int k=0;k<draws.sprite_n;++k){const auto& d=draws.sprites[static_cast<size_t>(k)];
            if(!t.unit_menu && d.s.tile==viewer_shop::sprite_empty_slot.tile)empty_slot_brown(cv,d.x,d.y,*art,d.s);
            else cv.sprite(d.x,d.y,*art,d.s);}
    }
    if(!out || pw<=0 || ph<=0 || t.fade>=256)return;
    const uint32_t f=static_cast<uint32_t>(std::max(0,t.fade));
    for(size_t i=0,n=static_cast<size_t>(pw)*static_cast<size_t>(ph);i<n;++i){
        const uint32_t v=out[i];
        out[i]=(((v>>16&255u)*f/256u)<<16)|(((v>>8&255u)*f/256u)<<8)|((v&255u)*f/256u);
    }
}

// ---- battle Unit Info: one wide panel (v0.4, owner) ---------------------------------------------
// Inside a battle the 16:9 battlefield stays put; the page lies over it as one wide panel, flush with
// the field's bottom-left (the game's nameplate behind it), below the game's description box and
// left of its UNIT MENU, at the same scale as the roster page (no shrinking). The owner's layout:
// left column = the page's header (medallion, number, name, job, Lv/EXP/HP/MP) and its stats;
// right column = EQUIPMENT (names with the game's item icons) on top, ABILITIES below. The blocks
// are the page's own (render() into a page-sized buffer, then placed), so every value, icon, tag
// and word is exactly as on the roster page.
constexpr int wide_gap=4,wide_border=2;
constexpr int wide_equipment_y=3,wide_abilities_y=page_columns_h+5;         // the right column's two headings
constexpr int wide_page_h=page_columns_y+page_columns_h+4;                 // 191: header + stats
static_assert(page_columns_h+5+(page_min_h-page_abilities_y)<=wide_page_h,"right column fits");
inline int wide_page_w(int pw){return 2*pw+wide_gap;}
// The UNIT MENU card's colours (battle Unit Info, lower screen, 966-86 frame 11800): fill, the light
// bevel line, the softer one inside it, the dark outline. Pixels left wide_clear are not drawn.
constexpr uint32_t wide_fill=0x084d69,wide_bevel=0x108e92,wide_outline=0x100804,wide_clear=0xff000000u;
// The page's empty equipment slot (the game's disc sprite) and its teal stand-in on the battle panel.
constexpr uint32_t page_slot_blue=0x185abd,wide_slot=0x08697d;
// The panel's shape: attached to the field's left and bottom edges; its top-right corner is the UNIT MENU card's 5-px
// bottom-left diagonal, mirrored (owner).
inline dev_ui_fade::Shape wide_shape(int w,int h){
    dev_ui_fade::Shape s;s.w=w;s.h=h;s.left=false;s.bottom=false;s.tr=dev_ui_fade::Corner::chamfer;return s; // owner: like the card's bottom-left
}
inline void render_wide(const Tracker& t,uint32_t* out,int pw,int ph,const viewer_shop::ItemIcons* icons=nullptr,
                        const viewer_shop::IconMemory* memory=nullptr,const viewer_shop::PageArt* art=nullptr,bool words=true){
    const int ww=wide_page_w(pw),wh=wide_page_h;
    if(!out || pw<=0 || ph<page_min_h)return;
    std::vector<uint32_t> page(static_cast<size_t>(pw)*static_cast<size_t>(ph),0);
    render(t,page.data(),pw,ph,icons,memory,art,false,words); // the plain page: render_wide adds its own edge
    const uint32_t bg=page[static_cast<size_t>(ph-3)*static_cast<size_t>(pw)+static_cast<size_t>(pw/2)];
    const uint32_t edge=page[static_cast<size_t>(ph/2)*static_cast<size_t>(pw)];
    for(size_t i=0,n=static_cast<size_t>(ww)*static_cast<size_t>(wh);i<n;++i)out[i]=bg;
    auto copy=[&](int sx,int sy,int w,int h,int dx,int dy){
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            const int X=dx+x,Y=dy+y;
            if(X<0 || Y<0 || X>=ww || Y>=wh || sx+x>=pw || sy+y>=ph)continue;
            out[static_cast<size_t>(Y)*static_cast<size_t>(ww)+static_cast<size_t>(X)]=page[static_cast<size_t>(sy+y)*static_cast<size_t>(pw)+static_cast<size_t>(sx+x)];
        }
    };
    // The page's own 2-px border columns stay out (the panel draws its own edge), and so does the
    // divider between stats and EQUIPMENT (they are no longer side by side).
    const int half=pw/2,right=pw+wide_gap,b=wide_border;
    copy(b,b,pw-2*b,page_columns_y-b,b,b);                                                // header
    copy(b,page_columns_y,half-1-b,page_columns_h,b,page_columns_y);                      // stats
    copy(half+2,page_columns_y-2,pw-b-half-2,page_columns_h+2,right,wide_equipment_y-2);                   // EQUIPMENT
    copy(b,page_abilities_y,pw-2*b,page_min_h-page_abilities_y,right,wide_abilities_y);   // ABILITIES
    // The page ends a long item name with a dot at its narrow column. Here the panel is free beside it: the whole name.
    if(words && two_column_page(pw,ph))for(int slot=0;slot<equipment_slots;++slot){
        const Item& it=t.equipment[static_cast<size_t>(slot)];
        const int room=pw-5-(half+4+18);
        if(!it.ok || viewer_shop::text_w(it.name)-1<=room)continue;
        const int x=right+20,y=wide_equipment_y+page_header_h+5+slot*page_item_row;
        const viewer_shop::Canvas cv{out,ww,wh};
        cv.box(x,y,room+4,viewer_shop::glyph_rows,bg);
        cv.text(x,y,it.name,viewer_shop::c_text,ww-8);
        for(int j=y;j<y+viewer_shop::glyph_rows+1;++j)for(int i=x;i<ww-6;++i){
            uint32_t& v=out[static_cast<size_t>(j)*static_cast<size_t>(ww)+static_cast<size_t>(i)];
            if(v==viewer_shop::c_shadow)v=viewer_shop::unit_info_colour(v);
        }
    }
    (void)edge;
    // Owner: "round the edges a bit and match the colour of the UNIT MENU": the page's plain fill
    // becomes the UNIT MENU card's teal, and the panel gets that card's frame (dark outline, two
    // bevel lines) with rounded corners; corners outside it are left `wide_clear` (not drawn).
    for(size_t i=0,n=static_cast<size_t>(ww)*static_cast<size_t>(wh);i<n;++i)if(out[i]==bg)out[i]=wide_fill;
    // The empty equipment slots in the teal palette (lead: keep the bright blue for the blue pages).
    for(int y=1;y<page_columns_h+3 && y<wh;++y)for(int x=right;x<ww;++x){
        uint32_t& v=out[static_cast<size_t>(y)*static_cast<size_t>(ww)+static_cast<size_t>(x)];
        if(v==page_slot_blue)v=wide_slot;
    }
    // The UNIT MENU card's frame and soft edge, on the free sides only: the panel slides in from the
    // field's left edge and rests on its bottom edge, so those sides have none (it looks like it extends
    // from there, as the game's cards do); its one free corner (top right) is the card's top notch.
    dev_ui_fade::frame(out,wide_shape(ww,wh),wide_fill,wide_outline,wide_bevel,wide_clear);
}
// Where the wide panel lies over the 16:9 battlefield `field` (screen px), at the roster page's scale
// (panel_h screen px for ph page px): flush with the field's left and bottom edges.
inline viewer_layout::Rect battle_page_rect(const viewer_layout::Rect& field,int pw,int panel_h,int ph){
    if(field.w<=0 || ph<=0)return {};
    const int w=static_cast<int>(static_cast<int64_t>(wide_page_w(pw))*panel_h/ph),h=static_cast<int>(static_cast<int64_t>(wide_page_h)*panel_h/ph);
    return {field.x,field.y+field.h-h,w,h};
}
// The wide panel's slide (one step per game frame, `frames` steps). The panel copies the game's own
// page, so it is redrawn only while that page is at full brightness and otherwise keeps its last
// picture. It slides in once it has a full picture, and slides out as soon as the game's page starts
// to fade out or is gone. Checked headless frame by frame (966-77, Pearls 11940-11994): before this
// it went dark with the game's fade and left ~20 frames after the game had closed its UNIT MENU.
struct BattlePageSlide {
    unsigned slide=0;   // 0 = out of sight .. frames = fully in
    bool good=false;    // a full-brightness picture of this opening exists
    bool redraw=false;  // this frame: copy the game's page into the panel
    void step(bool page,int fade,unsigned frames){
        redraw=page && fade>=256;
        if(redraw)good=true;
        const bool in=redraw && good;
        if(in && slide<frames)++slide;else if(!in && slide>0)--slide;
        if(!page && slide==0)good=false;
    }
};

} // namespace viewer_fitting_room
