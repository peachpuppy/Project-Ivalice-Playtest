#pragma once
// R on an item of Change Equipment's inventory: what the item teaches, under the unit's own page or, after L, beside the
// jobs that can wear it (owner, Dec 22: MOCK-equipment-item-info). The unit's half stands where Ability Info has it and
// is drawn by the same code (dev_ability_pages.hpp). The item, its abilities, their AP or MASTER, their jobs and the
// words of the buttons are the game's own lettering, whole.
#include "dev_ability_card_state.hpp"
#include "dev_party_equipment_cards.hpp"

namespace viewer_party_equipment::item_page {
namespace shared=viewer_ability_cards::pages;
constexpr int rows_seen=3;
// The list under the item's name, read from its widget.
struct List {bool ok=false,focused=false;int count=0,row=0;};
inline List read_list(const viewer_shop::Ram& r){
    const auto parts=viewer_unit_pages::read(r);
    const auto widget=parts.part[viewer_unit_pages::item_info];
    if(!parts.ok || !widget || parts.state[viewer_unit_pages::item_info]!=7)return {};
    const auto list=r.u32(widget+8);
    if(list%4 || !r.ok(list,0xc8) || r.u32(list)!=0x020b31e8)return {};
    List found;
    found.count=r.u16(list+0x9c);found.row=r.u16(list+0xa4);
    found.focused=(r.u32(list+0xc4)&0x10)!=0;
    found.ok=found.count<=rows_seen && !r.u16(list+0xa6) && (found.count?found.row<found.count:found.row==0);
    return found;
}
// Where the page stands on the DS screen, measured from recordings (Dec 22: 18 pictures each in English, Spanish and
// French). Only the two headings differ in width. A language never measured has no places: both DS screens then.
struct Places {
    int left=103,bottom=175;                          // the panel's dark rim
    Rect heading{112,25,26,8},icon{105,35,19,17},name{124,34,131,16},list{114,53,51,10};
    int row=64,step=36;                               // the first ability's highlight, and the next one's
    int mark=113,words=124,progress=139,meter=163,meter_w=64,badge=188;
};
inline std::optional<Places> places(const uint8_t* ram){
    const uint8_t language=ram?ram[dev_game_language::language_addr-dev_game_language::main_ram]:255;
    Places at;
    if(language==2){at.heading.w=43;at.list.w=72;}
    else if(language==3){at.heading.w=36;at.list.w=81;}
    else if(language!=0)return {};
    return at;
}
// The panel's head, with the item's name, is free of the Help box. The screen says it, not the memory: the box's first
// picture comes before its memory and its last one after it (4073 and 4136 of Dec 22: a heading of the box's colour).
// The box grows out of the middle of the heading, 3 rows high at first, so its own colour is looked for there too (4137).
inline bool head_free(const uint32_t* lower){
    for(int y=25;y<34;++y)for(int x=106;x<256;++x)if(px(lower,x,y)==0x247d86)return false;
    for(int x:{224,240,252})for(int y=25;y<52;++y)if(px(lower,x,y)!=0x3c6dd7)return false;
    return true;
}
// The inventory's upper screen is at rest: the rim of its panel stands where it stays. On the way back from an item's
// page it slides in for some pictures, and the abilities copied from it would be torn (4247).
inline bool inventory_above(const uint32_t* upper){
    return px(upper,131,60)==0x000830 && px(upper,132,60)==0x69bafb && px(upper,133,60)==0x3071db;
}
inline bool landed(const uint32_t* lower,const Places& at){
    const int x=at.left,y=at.bottom;
    return px(lower,x,150)==0x0c0c24 && px(lower,x+1,150)==0x34beff && px(lower,x+2,150)==0x3c6dd7 && px(lower,x+9,150)==0x143c75 &&
           px(lower,x+11,150)==0x2496a6 && px(lower,250,y-1)==0x1c3c96 && px(lower,250,y)==0x0c0c24;
}
inline bool jobs_above(const uint32_t* upper){return viewer_item_cards::job_palette(upper).light>=246;}
// Everything but the panel's own grounds and lines and the highlight of the marked row.
inline bool cell(uint32_t v){
    return v!=0x3c6dd7 && v!=0x2496a6 && v!=0x2cefb6 && v!=0x0cc7b6 && v!=0x145d86 && v!=0x0cdfcf && v!=0x143c75;
}

// The job's plate and its word.
inline bool plate(uint32_t v){return v==0x0c2455 || v==0x148ebe || v==0x2434d7 || v==0x000c1c || v==0xdfcf75;}

// The item's box. wide: its name beside the heading and each ability in one line; else as on the DS.
struct Box {Rect at;bool wide;
    int inset()const{return at.y+(wide?19:33);}
    int first()const{return inset()+11;}
    // On the DS the job's plate stands right of MASTER. Beside the jobs there is no room for both: it goes below, so a row
    // is 6 higher than the game's.
    int step()const{return wide?22:42;}
    Rect row(int i)const{return {at.x+5,first()+step()*i-2,at.w-10,step()-1};}
};
constexpr Rect beside{1,2,121,175},grid{122,2,260,192};
// `before`: the same page from before the Help box, which lies on the item's name and the headings on the DS.
inline void header(Canvas& c,const DrawData& d,const uint32_t* lower,const Places& at,const Box& b,const Canvas* before){
    const Rect r=b.at;
    viewer_jobs_cards::box(c,r.x,r.y,r.w,r.h,0x0c0c24,0x34beff,0x3c6dd7);
    // Beside the jobs the box stands at the screen's edge: the ornament moves inside, whole.
    if(b.wide)viewer_jobs_cards::decor::diamond(c,d,r.x,r.y,r.x);
    else{
        viewer_jobs_cards::decor::diamond(c,d,r.x+9,r.y+5,r.x+9);
        for(int y=r.y+16;y<b.inset();++y)viewer_clan::band(c,r.x+2,y,18,1,0x3c6dd7); // not its stem, which is the panel's rim
    }
    const int top=b.inset();
    viewer_jobs_cards::box(c,r.x+3,top,r.w-6,r.h-(top-r.y)-4,0x143c75,0x2496a6,0x2496a6);
    if(before){
        for(int y=r.y+2;y<top+at.list.h;++y)
            std::copy_n(before->data()+y*viewer_clan::width+r.x+2,r.w-4,c.data()+y*viewer_clan::width+r.x+2);
        return;
    }
    ink(lower,c,at.heading,r.x+(b.wide?14:19),r.y+4,cell);
    const int icon=b.wide?r.x+at.heading.w+30:r.x+5,top_row=r.y+(b.wide?2:15),name=icon+at.name.x-at.icon.x;
    ink(lower,c,at.icon,icon,top_row,cell);
    ink(lower,c,{at.name.x,at.name.y,std::min(at.name.w,r.x+r.w-3-name),at.name.h},name,top_row+at.name.y-at.icon.y,cell);
    ink(lower,c,at.list,r.x+9,top,cell); // its accents stand on the box's rim, as on the DS
}
// How far the game has filled a meter, of its inner width. Its upper lines are free of the job's plate.
inline int filled(const uint32_t* lower,int x,int y,int w){
    int n=0;
    while(n<w && px(lower,x+n,y)!=0x1c455d && px(lower,x+n,y)!=0x142434)++n;
    return n;
}
// In the wide box name, AP or MASTER and job stand in one line. The longest name of an ability is 99 columns (French; 96
// in Spanish, 86 in English), MASTER at most 62, the job's plate 62.
constexpr int name_x=16,longest=99,least_w=240;
inline void abilities(Canvas& c,Layout& hits,const uint32_t* lower,const Places& at,const Box& b,const List& list,bool input){
    const int mark=shared::marked(lower,list.count,0x2cefb6,list.row,[&](int i){return Rect{at.badge-20,at.row+at.step*i+2,40,1};});
    for(int i=0;i<rows_seen;++i){
        const Rect r=b.row(i);
        const int sy=at.row+at.step*i,y=r.y+2,badge=b.at.x+b.at.w-(b.wide?67:69);
        if(i==mark && list.count){
            viewer_clan::rounded(c,r.x+(b.wide?15:11),r.y+1,r.w-(b.wide?15:11),r.h-1,4,0x0cc7b6);
            viewer_clan::rounded(c,r.x+(b.wide?16:12),r.y+2,r.w-(b.wide?17:13),r.h-3,4,0x2cefb6);
        }
        if(i)viewer_clan::band(c,r.x,r.y-1,r.w,1,0x0cdfcf);
        if(i>=list.count)continue;
        ink(lower,c,{at.mark,sy+2,at.words-at.mark,14},r.x+(b.wide?2:0),y+(b.wide?3:2),cell);
        ink(lower,c,{at.words,sy+1,255-at.words,14},r.x+(b.wide?name_x:13),y+(b.wide?2:1),cell);
        // Under the name on the DS: the AP needed and a meter, or MASTER.
        const int below=sy+15;
        if(px(lower,at.meter+1,below)==0x142434){
            const int w=b.wide?std::clamp(badge-(r.x+name_x+longest)-28,26,54):58,x=b.wide?badge-w-3:r.x+45,my=y+(b.wide?7:16);
            ink(lower,c,{at.progress,below,at.meter-at.progress,8},x-(at.meter-at.progress),my-1,cell);
            viewer_jobs_cards::meter(c,x,my,w,filled(lower,at.meter+1,below+3,at.meter_w-2),at.meter_w-2,0x9ade6d);
        }else ink(lower,c,{at.words,below+1,at.badge-at.words,17},b.wide?badge-63:r.x+13,y+(b.wide?1:13),cell);
        ink(lower,c,{at.badge,sy+20,255-at.badge,13},badge,y+(b.wide?4:27),plate); // the meter shines through beside its corner
        if(input)target(hits,{at.mark,sy,255-at.mark,at.step-2},r);
    }
}
// The yellow mark beside the item the unit wears in the slot that is being changed: it covers the panel's rim there as
// on the DS. Copied by its shape; the icon next to it has the same dark outline.
inline viewer_layout::Point slot_mark_place(Rect gear, int slot) {
    const auto row = shared::up::slot_at(gear, slot, viewer_fitting_room::equipment_slots, 1, shared::pitch);
    return {row.icon_x - 10, row.y + 2};
}
// Whether the page's Help box lies over a slot. Its mark is left out then: it would look out at the box's round corner.
inline bool is_slot_covered(const shared::Places& page, int slot, int help_height) {
    return help_height > 0 && slot_mark_place(page.gear, slot).y >= shared::help_top(page.gear, help_height, page.list.y);
}
inline void slot_mark(Canvas& c,const uint32_t* upper,Rect gear,int slot){
    if(slot<0 || slot>=viewer_fitting_room::equipment_slots)return;
    const auto to=slot_mark_place(gear,slot);
    for(int j=0;j<14;++j){
        const int w=std::min(14,3+2*std::min(j,13-j));
        ink(upper,c,{128,17+16*slot+j,w,1},to.x,to.y+j,[](uint32_t v){
            return v==0x101008 || v==0xfbf300 || v==0xfbfbeb || v==0xeb8a00;});
    }
}
// What the item would change if the unit put it on: the game shows it on this page too, over the MVP monument. Here it
// has a column of its own, so that the monument stays whole (owner, Dec 22): two digits and their sign are 22 columns.
constexpr int change_x=99,change_w=22,change_room=20;
inline void changes(Canvas& c,const uint32_t* upper,Rect stats){
    constexpr int source_y[]={78,91,104,117,134,147,160,173};
    for(int i=0;i<8;++i)
        ink(upper,c,{change_x,source_y[i],change_w,12},stats.x+stats.w-viewer_monument::from_right+1-change_w,stats.y+3+viewer_jobs_cards::unit_page::stat_step*i,[](uint32_t v){
            return v==0x081828 || v==0x28d3e3 || v==0xeb8271;});
}
constexpr Rect info_word{0,177,78,13};
inline Rect info_pill(const uint32_t* lower,bool wide){
    return fitted({4,wide?shared::buttons_upper:196,94,16},info_word,shoulder_label(lower,info_word),false);
}
inline void buttons(Canvas& c,Layout& hits,const uint32_t* lower,bool wide){
    const auto info=shoulder_label(lower,info_word),help=round_label(lower,help_key);
    const Rect left=info_pill(lower,wide);
    Rect right=fitted(help_pill,help_key,help,false);
    if(wide){right.x=4;right.y=197;}
    else{right.x=left.x+left.w+4;right.y=196;}
    control(c,hits,lower,info,left,34);
    control(c,hits,lower,help,right,13);
}
struct Unit {
    const Tracker& tracker;const viewer_shop::IconMemory& icons;const viewer_monument::Layouts& monument;
    dev_game_language::Language language;int slot;
    int help_height = 0; // of the open Help's words
};
// Where the unit's half of this page is: as on Ability Info, but moved to make room for the column of changes.
inline shared::Places unit_places(const DrawData& d, const viewer_jobs_cards::StatWords& words) {
    return shared::places(d, words, change_room);
}
// The page without its Help. False: something does not fit; both DS screens then.
inline bool draw(Canvas& c,Layout& hits,const DrawData& d,const Unit& u,const uint32_t* upper,const uint32_t* lower,
                 const Places& at,const List& list,bool jobs,bool input,const Canvas* before){
    Box b{beside,false};
    if(jobs){
        viewer_jobs_cards::box(c,grid.x,grid.y,grid.w,grid.h,0x0b2437,0x34beff,0x001841);
        for(int y=1;y<188;++y)std::copy_n(upper+y*256,256,c.data()+(y+grid.y+1)*viewer_clan::width+grid.x+2);
    }else{
        const auto words=viewer_jobs_cards::stat_words(d);
        const auto to=unit_places(d, words);
        if(!shared::unit(c,d,u.tracker,upper,u.icons,u.monument,u.language,words,to))return false;
        // The colours of an item's icon are learned from the page without the mark. One not learned is copied, whole but
        // for the columns under the mark's tip.
        for(int i=0;i<viewer_fitting_room::equipment_slots;++i){
            const int id=u.tracker.unit.equipment[static_cast<size_t>(i)],from=i==u.slot?142:138;
            if(!id || u.icons.known(id))continue;
            const auto p=shared::up::slot_at(to.gear,i,viewer_fitting_room::equipment_slots,1,shared::pitch);
            ink(upper,c,{from,15+16*i+(i?0:3),154-from,i?16:13},p.icon_x+from-138,p.y+(i?0:3),[](uint32_t v){
                return v!=0x3071db && v!=0x1859ba && v!=0x2030a2 && v!=0x69bafb;});
        }
        if (!is_slot_covered(to, u.slot, u.help_height)) {
            slot_mark(c, upper, to.gear, u.slot);
        }
        changes(c,upper,to.stats);
        // A longer word on the button beside it (French) makes the box start later; every row keeps its room.
        const auto pill=info_pill(lower,true);
        b={to.list,true};
        const int more=std::max(0,pill.x+pill.w+3-b.at.x);
        b.at.x+=more;b.at.w-=more;
        if(b.at.w<least_w)return false;
    }
    header(c,d,lower,at,b,before);
    abilities(c,hits,lower,at,b,list,input);
    buttons(c,hits,lower,!jobs);
    return true;
}
// The ability in words. Over EQUIPMENT and ABILITIES as on Ability Info, or over the last jobs of the grid: the item, its
// abilities and the cursor stay in sight, and the box has one width from its first picture to its last.
inline void help(Canvas& c,const uint32_t* upper,const uint32_t* lower,Rect area,const DrawData& d,const Unit& u,
                 bool jobs){
    const auto shown = unit_places(d, viewer_jobs_cards::stat_words(d));
    auto to = shown;
    to.gear.x = slot_mark_place(shown.gear, 0).x; // the mark of a visible slot stands on the box's edge
    int foot=to.list.y;
    if(jobs){to.gear.x=grid.x+3;foot=grid.y+grid.h+1;}
    const auto unit = viewer_jobs_cards::accept::from_tracker(u.tracker, upper);
    const shared::UnitLists lists{d, unit, upper, u.icons, shown.gear, shown.skills};
    shared::help(c, lower, area, to, foot, !jobs, &lists);
}
} // namespace viewer_party_equipment::item_page
