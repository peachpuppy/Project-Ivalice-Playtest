#pragma once
// The unit's page (what the upper DS screen says about a unit) in pieces, so that every Unit Info card can lay it out
// around the roster: the band (number and name, job, level, experience, MVP, eight stats with their changes), EQUIPMENT in
// one to three columns, and ABILITIES. Positions count from the box of each piece.
//
// The values are the page's own (accept::Sheet). A name that is too wide is drawn closer (accept::whole_name). The
// functions with "fits" in their name tell, before anything is drawn, whether the numbers have room.
#include "dev_job_bar.hpp"
#include "dev_jobs_ornaments.hpp"
#include "dev_jobs_sheet.hpp"
#include "dev_jobs_sheet_places.hpp"

namespace viewer_jobs_cards::unit_page {
using accept::Sheet;
using viewer_jobs_cards::stat_words;

constexpr int row_h=16,heading_h=11;
// Where a slot's or an ability's icon, name and name end are in a box laid out in `cols` columns, `pitch` rows apart.
struct Slot {int icon_x=0,name_x=0,name_end=0,y=0;};
inline Slot slot_at(Rect box,int i,int count,int cols,int pitch=row_h){
    const int rows=(count+cols-1)/cols,col=i/rows,row=i%rows,cw=(box.w-8)/cols;
    Slot s;
    s.icon_x=box.x+decor::row_icon+col*cw;s.name_x=box.x+decor::row_name+col*cw;
    s.name_end=box.x+4+(col+1)*cw-(col+1<cols?4:0);
    s.y=box.y+heading_h+pitch*row;
    return s;
}
// The right-hand column of the Unit Menu, Change Jobs and the roster's abilities (accept::grown).
inline Slot grown(Slot s){s.icon_x-=accept::row_shift;s.name_x-=accept::row_shift;s.name_end+=1;return s;}

// Every name and number fits (checked before anything is drawn).
inline bool header_fits(const DrawData& d,const Sheet& s,int meter_end=accept::meter_end){
    std::string numbered,level,exp;
    return s.ok && accept::header_places(d,s,numbered,level,exp,meter_end).ok;
}
// Only the roster has space below EQUIPMENT. Keep the normal and compact
// one-line paths first. Record the same break for measurement and painting.
struct GearWrap {
    std::array<size_t,viewer_fitting_room::equipment_slots> split{};
    int extra=0;
    static constexpr int step=6;
};
inline size_t gear_break(const DrawData& d,const std::string& name,int room){
    size_t best=0;
    int widest=room+1;
    for(size_t i=1;i+1<name.size();++i){
        if(name[i]!=' ' && name[i-1]!='-')continue;
        const int w=std::max(viewer_shop_cards::advance(d,name.substr(0,i)),
                             viewer_shop_cards::advance(d,name.substr(i+(name[i]==' '))));
        if(w<widest){best=i;widest=w;}
    }
    return best;
}
inline GearWrap wrap_names(const DrawData& d,const Sheet& s,Rect gear){
    GearWrap wrap;
    for(int i=0;i<viewer_fitting_room::equipment_slots;++i){
        const Slot p=slot_at(gear,i,viewer_fitting_room::equipment_slots,1);
        const auto k=static_cast<size_t>(i);
        if(!s.item[k] || viewer_shop_cards::advance(d,s.item_name[k])<=p.name_end-p.name_x)continue;
        wrap.split[k]=gear_break(d,s.item_name[k],p.name_end-p.name_x);
        if(wrap.split[k])wrap.extra+=GearWrap::step; // otherwise one line, drawn closer (whole_name)
    }
    return wrap;
}

// The header strip's words (number and name, job, Lv., EXP. and its meter, MVP), dx/dy from the accept card's band.
// mvp false: the plate stands under the monument (dev_unit_monument.hpp) and the meter runs on to meter_end.
inline void header_text(Canvas& c,const DrawData& d,const Sheet& s,const uint32_t* upper,int dx,int dy,
                        bool mvp=true,int meter_end=accept::meter_end){
    std::string numbered,level,exp;
    const accept::HeaderPlaces r=accept::header_places(d,s,numbered,level,exp,meter_end);
    constexpr int job_bar_y=17,least_job_bar=30;
    viewer_job_bar::draw(c,r.job_x+dx,job_bar_y+dy,std::max(least_job_bar,viewer_shop_cards::advance(d,s.job)),s.job_bar);
    accept::whole_name(c,d,10+dx,5+dy,r.name_room,numbered);text(c,d,r.job_x+dx,5+dy,s.job);
    text(c,d,r.level_x+dx,5+dy,level,0xf3c773);text(c,d,r.exp_x+dx,5+dy,exp,0xf3c773);
    meter(c,r.meter_x+dx,10+dy,meter_end-r.meter_x,s.exp,100,0xf3aa32);
    if(s.page && mvp)viewer_shop_cards::ink(upper,c,{98,176,26,8},accept::mvp_x+dx,10+dy,[&](uint32_t v){return v!=px(upper,94,175);});
}
// The header strip alone, in a box of header_h rows and the band's width (the roster, whose MVP plate has its own place).
constexpr int header_h=20,header_meter_end=256;
inline void header(Canvas& c,const DrawData& d,const Sheet& s,const uint32_t* upper,Rect bx){
    box(c,bx.x,bx.y,bx.w,bx.h,0x073455,0x55bfdb,0x004979);
    viewer_clan::rounded(c,bx.x+4,bx.y+3,bx.w-8,14,2,0x003051);
    header_text(c,d,s,upper,bx.x-accept::band_box.x,bx.y-accept::band_box.y,false,header_meter_end);
}
// The roster's stats panel (owner, Dec 22: the MVP monument inside it, right of the numbers, as on the DS): the eight
// words and values in the page's order, then the monument's column. It lies over the left end of the formation.
constexpr int stats_x = 3;
constexpr int stats_y = 25;
constexpr int stats_w=107,stats_h=113,stat_step=13,stat_inset=5,stat_room=66;
// A longer word (another language) makes the panel wider, never the letters smaller. Always counted with three digits,
// so the panel keeps its size from one unit to the next.
inline Rect stats_box(const DrawData& d,const StatWords& words,int x,int y){
    int need=0;
    for(const char* word:words)need=std::max(need,viewer_shop_cards::advance(d,word)+3+viewer_shop_cards::advance(d,"888"));
    return {x,y,stats_w+std::max(0,need-stat_room),stats_h};
}
// `keep`: columns of the box that stay free between the numbers and the monument.
inline int stat_value_edge(Rect box, int keep = 0) {
    return box.x + stat_inset + stat_room + box.w - stats_w - keep;
}
inline void stats(Canvas& c,const DrawData& d,const Sheet& s,const StatWords& words,Rect bx,int keep=0,
                  bool figure = false){
    box(c,bx.x,bx.y,bx.w,bx.h,0x073455,0x55bfdb,0x004979);
    const int value = stat_value_edge(bx, keep);
    if (figure) {
        decor::figure(c, d, value + 1, bx.y + 5 - decor::figure_above_move,
                      {value + 1, bx.y + 2, bx.x + bx.w - 3 - value, bx.h - 4});
    }
    for(int i=0;i<8;++i){
        const int y=bx.y+1+stat_step*i,v=s.stat[static_cast<size_t>(i)];
        text(c,d,bx.x+stat_inset,y,words[static_cast<size_t>(i)]);
        if(v>=0)right(c,d,value,y,std::to_string(v),0x61fbfb);
    }
}

// The band: the header strip (number and name, job, Lv., EXP. and its meter, MVP) and the eight stats in four columns.
inline void band(Canvas& c,const DrawData& d,const Sheet& s,const uint32_t* upper,Rect bx,bool decorations){
    const int dx=bx.x-accept::band_box.x,dy=bx.y-accept::band_box.y,edge=bx.x+bx.w-5;
    box(c,bx.x,bx.y,bx.w,bx.h,0x073455,0x55bfdb,0x004979);
    viewer_clan::rounded(c,bx.x+4,bx.y+3,bx.w-8,14,2,0x003051);
    // The faint figure (decorations): 8 rows above the Move lettering as on the page, clipped by the band below the
    // header strip; drawn before the stats, so every letter and digit stays on top.
    if(decorations)decor::figure(c,d,accept::figure_x+dx,19+dy+4-decor::figure_above_move,{bx.x,20+dy,edge-bx.x+1,bx.y+bx.h-3-(20+dy)});
    header_text(c,d,s,upper,dx,dy);
    const auto at=accept::stat_places(d,s,bx.x+5,edge);
    const auto words=stat_words(d);
    for(size_t i=0;i<8;++i){
        const int y=19+dy+12*at.row[i],v=s.stat[i],change=s.change[i];
        text(c,d,at.x[i],y,words[i]);
        if(v>=0)right(c,d,at.value[i],y,std::to_string(v),0x61fbfb);
        if(change)text(c,d,at.value[i]+2,y,accept::signed_change(change),change>0?0x28d3e3:0xeb8271,0x081828);
    }
}
// `slots`: how many of the slots to draw, from the top.
// EQUIPMENT in `cols` columns: the game's item icons (an empty slot is the game's empty-slot sprite) and their names.
inline void gear(Canvas& c,const DrawData& d,const Sheet& s,const uint32_t* upper,const viewer_shop::IconMemory& icons,Rect bx,int cols,bool decorations,const GearWrap* wrap=nullptr,int pitch=row_h,bool wide=false,
                 int slots=viewer_fitting_room::equipment_slots){
    if(wrap)bx.h+=wrap->extra;
    const Rect in=wide?accept::grown(bx):bx;
    const auto& a=*d.assets;
    auto sprite=[&](const viewer_shop::PageSprite& p,int x,int y){viewer_fitting_cards::page_sprite(c,a.page_art,p,x,y);};
    if(decorations && decor::on(d))box(c,in.x,in.y,in.w,in.h,decor::border_dark,decor::equipment_light,0x3071db);
    else box(c,in.x,in.y,in.w,in.h,0x0c3469,0x557de7,0x3071db);
    if(decorations)decor::diamond(c,d,bx.x,bx.y,in.x);
    const int heading=bx.x+decor::equipment_heading;
    sprite(viewer_shop::sprite_equipment_1,heading,bx.y+2);sprite(viewer_shop::sprite_equipment_2,heading+32,bx.y+2);
    int shift=0;
    for(int i=0;i<slots;++i){
        Slot p=slot_at(bx,i,viewer_fitting_room::equipment_slots,cols,pitch);
        if(wide)p=grown(p);
        const size_t split=wrap?wrap->split[static_cast<size_t>(i)]:0;
        p.y+=shift+(split?GearWrap::step/2:0);
        if(split)shift+=GearWrap::step;
        const int id=s.item[static_cast<size_t>(i)],sy=15+16*i;
        if(!id){sprite(viewer_shop::sprite_empty_slot,p.icon_x,p.y);continue;}
        const int pal=icons.known(id)?icons.get(id):s.page?viewer_shop::nearest_palette(upper,a.icons,id,138,sy):-1;
        if(pal>=0 && a.icons.ok())viewer_shop::Canvas{c.data(),width,height}.item_icon(p.icon_x,p.y,a.icons,id,pal);
        else if(s.page)viewer_shop_cards::ink(upper,c,{138,sy+(i==0?3:0),16,i==0?13:16},p.icon_x,p.y+(i==0?3:0),
                                             [](uint32_t v){return v!=0x3071db && v!=0x1859ba;});
        const auto& name=s.item_name[static_cast<size_t>(i)];
        if(split){
            text(c,d,p.name_x,p.y-6,name.substr(0,split));
            text(c,d,p.name_x,p.y+5,name.substr(split+(name[split]==' ')));
        }else accept::whole_name(c,d,p.name_x,p.y-1,p.name_end-p.name_x,name);
    }
}
// The height of a box with this many lines: the heading, the lines, the last of which is as high as its letter tag, and
// the frame. The names need 14 rows from line to line: at 13 a tail touches the accent below it.
constexpr int close_row_h = 14;
constexpr int skills_height(int lines, int pitch) {
    constexpr int tag_h = 16, frame = 2;
    return heading_h + pitch * (lines - 1) + tag_h + frame;
}
constexpr int most_abilities = static_cast<int>(viewer_fitting_room::AbilityLines::max_count);
inline bool has_fifth_ability(const Sheet& sheet) { return sheet.abilities.has_items_line(); }

// Which lines of ABILITIES a box shows. The Alchemist has five ("Items" besides its two sets). A box that is too low
// for that leaves "Items" out, so that no other line loses its place.
struct ShownAbilities {
    std::array<size_t, viewer_fitting_room::AbilityLines::max_count> line{};
    size_t count = 0;
};
inline ShownAbilities shown_abilities(const Sheet& sheet, int box_height, int pitch) {
    using viewer_fitting_room::AbilityLines;
    const bool has_room = skills_height(static_cast<int>(sheet.abilities.count), pitch) <= box_height;
    ShownAbilities shown;
    for (size_t i = 0; i < sheet.abilities.count; ++i) {
        const bool is_items_line = sheet.abilities.has_items_line() && i == AbilityLines::items_line;
        if (has_room || !is_items_line) {
            shown.line[shown.count++] = i;
        }
    }
    return shown;
}
inline const viewer_shop::PageSprite& ability_tag(viewer_fitting_room::AbilityKind kind) {
    using viewer_fitting_room::AbilityKind;
    if (kind == AbilityKind::reaction) {
        return viewer_shop::sprite_tag_r;
    }
    return kind == AbilityKind::passive ? viewer_shop::sprite_tag_p : viewer_shop::sprite_tag_a;
}
// ABILITIES in `cols` columns: the letter (A, R or P) and the name of each line.
// `slots`: how many lines to draw, from the top.
inline void skills(Canvas& c,const DrawData& d,const Sheet& s,Rect bx,int cols,bool decorations,int pitch=row_h,
                   bool wide=false,int slots=most_abilities){
    const Rect in=wide?accept::grown(bx):bx;
    const auto& a=*d.assets;
    auto sprite=[&](const viewer_shop::PageSprite& p,int x,int y){viewer_fitting_cards::page_sprite(c,a.page_art,p,x,y);};
    if(decorations && decor::on(d))box(c,in.x,in.y,in.w,in.h,decor::border_dark,decor::abilities_light,0x08b2b2);
    else box(c,in.x,in.y,in.w,in.h,0x00656d,0x53cecb,0x08b2b2);
    if(decorations)decor::dot(c,d,bx.x,bx.y,in.x);
    const int heading=bx.x+decor::abilities_heading;
    sprite(viewer_shop::sprite_abilities_1,heading,bx.y+2);sprite(viewer_shop::sprite_abilities_2,heading+32,bx.y+2);
    const ShownAbilities shown=shown_abilities(s,bx.h,pitch);
    const int count=static_cast<int>(shown.count);
    for(int i=0;i<std::min(slots,count);++i){
        const size_t line=shown.line[static_cast<size_t>(i)];
        Slot p=slot_at(bx,i,count,cols,pitch);
        if(wide)p=grown(p);
        sprite(ability_tag(s.abilities.line[line].kind),p.icon_x,p.y);
        accept::whole_name(c,d,p.name_x,p.y-1,p.name_end-p.name_x,s.ability[line]);
    }
}

} // namespace viewer_jobs_cards::unit_page
