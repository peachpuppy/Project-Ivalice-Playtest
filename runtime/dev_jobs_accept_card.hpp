#pragma once
// Included inside viewer_jobs_cards, after the drawing helpers and before State.
//
// v0.4.3 (owner, Dec 12: "New design"): the Change Jobs accept moment in widescreen.
//
// After "Changing jobs will remove some abilities and equipment from the unit. Proceed?" -> Yes the game
// plays its class-change animation on the roster for about two seconds (main PC, jobsaccept route,
// frames 21307-21430): the Unit Menu slides away, the roster settles, a beam of light falls on the
// unit, its sprite becomes the new job, then the portrait comes back and the JOBS list returns. Until
// build 36 the drawn Unit Info page stood beside a 4:3 view; it was removed on Dec 12, so these frames
// showed the game's 16:9 roster with no stats.
//
// This card keeps both DS screens' content on one 16:9 frame:
//  - the lower screen: the game's own 16:9 frame at its native pixel size (the Jobs card's scale, so
//    nothing changes size at entry or exit), bottom-aligned (scene_dy): all 192 rows stay, nothing is
//    shifted out. The 24 rows above it and the 42 columns right of it continue the floor from the same
//    frame (it repeats every 32 columns and every 16 rows: native frames 21250/21560/21900). On the
//    settled roster every unit and plinth lies in x 0-265 and the beam's top is at y ~60; the game's
//    portrait and nameplate (start and end of the animation) lie in the bottom-left; the card stays
//    outside all of them (measured on the real frames);
//  - the upper screen: the unit's page as the game draws it, in the Jobs card's style: a band at the
//    top (name, job, Lv., EXP., MVP, the eight stats in the page's order with the page's change column)
//    and a column at the right (race medallion, HP/MP, EQUIPMENT with the game's item icons and its
//    empty-slot sprite, ABILITIES with the A/A/R/P tags).
//
// Values: exactly what the game's upper page shows on that frame (owner, Dec 12: "I dont want anything
// missing from the original dual screen"; values come from the game, never invented). The unit Tracker
// follows that page: the game rewrites the unit's record mid-beam (RAM snapshots: between frames 21330
// and 21360) but redraws its page about a second later (~21425); the Tracker keeps the unit as the page
// shows it until the page's own digits show the new unit (job_change_pending), and the stat digits are
// read from the page itself. The change column (0x021326E0) is the one the page draws beside Move, Jump,
// Evasion and Speed (kept for the one frame the page draws it after memory clears it). So no cell is ever
// blank or derived, and none changes before the game's page does.
// A name too wide for its place is drawn with the page's own compact lettering; a stat row that cannot
// fit makes the card stand down for the rest of the change (the game's own screen), never cutting.
#include <string>

namespace accept {

// The game's frame sits where the Jobs card shown just before and after places it (owner, Dec 12: "i think we
// shouldn't have much snapping"; build 62 put it 31 px right and 5 px up of the Jobs card's roster, so the units
// jumped at entry and exit): canvas = frame + (RosterBackdrop::frame_dx, frame_dy), the floor is the Jobs card's own
// (draw_backdrop) and only the frame's other pixels (units, plinths, beam, portrait, nameplate) are laid on it.
constexpr int scene_dy=viewer_jobs::roster_y; // 24: the frame's 192 rows end on the canvas's last row
inline int scene_dx(int){return viewer_jobs::roster_x;} // 0: the frame's left edge on the canvas's (nothing cut)
// The game's portrait and nameplate move left by this much (runtime left-only shift), so they land at the canvas's
// left edge (x 0), where the Jobs card draws the same portrait: DS x 0 is frame x (stride-256)/2.
constexpr int edge_shift=viewer_jobs::RosterBackdrop::left-viewer_jobs::RosterBackdrop::frame_left; // 12
constexpr int roster_right=266-31;   // first canvas column the card may use beside the roster (frame x 266)
// v0.4.3 decorations: the column sits at x 270 so the heading ornaments (4 px left of their panels) stay clear of the
// roster; the HP/MP box is tall enough for the emblem disc (32 rows) with the race head.
constexpr Rect band_box{3,3,261,44},vitals_box{270,3,113,37},gear_box{270,40,113,94},skills_box{270,136,113,77};
// Rows of the slots and of the ability tags (16 apart: a tag is 16 rows tall, none may cover the next).
inline int slot_y(int i){return gear_box.y+11+16*i;}
inline int skill_y(int i){return skills_box.y+11+16*i;}
constexpr int band_left=8,band_right=259; // the stat columns' room inside the band's rim
constexpr int name_end=379;          // last column for a slot or ability name (inside the column's rim)
constexpr int icon_x=gear_box.x+decor::row_icon,name_x=gear_box.x+decor::row_name; // slot icon/name, ability tag/name (DS spacing)
constexpr int mvp_x=233,meter_end=228;
constexpr int medallion_x=272,vitals_x=301; // the emblem (disc 27 wide, race head), then HP/MP
constexpr int figure_x=228;           // the faint figure at the band's right end, behind the right-hand stats

// The game's 16:9 lower frame at the Jobs card's place, whole; around it the same floor the Jobs card draws
// (viewer_jobs::draw_backdrop: the frame's own floor pattern and shading, continued above and to the right).
// mark (optional): set to 0xff000000|pixel on every pixel: the scene is the game's own (moving) picture, floor included,
// which the hand-off dissolve never fades (State::dissolve); the card's panels drawn later clear their pixels' marks.
inline void scene(Canvas& c,const uint32_t* wide,int stride,std::vector<uint32_t>* mark=nullptr){
    viewer_jobs::roster_scene(c,wide,stride);
    if(mark){mark->resize(c.size());for(size_t i=0;i<c.size();++i)(*mark)[i]=0xff000000u|(c[i]&0xffffffu);}
}

struct Sheet {
    bool ok=false;
    int number=0,level=0,exp=0,hp=0,max_hp=0,mp=0,max_mp=0,race=0;
    std::string name,job;
    std::array<int,8> stat{};                       // viewer_fitting_room::page_stats order; -1 = not shown
    std::array<int,8> change{};                     // the page's change column (0 = none drawn)
    std::array<int,viewer_fitting_room::equipment_slots> item{};
    std::array<std::string,viewer_fitting_room::equipment_slots> item_name;
    std::array<std::string,4> ability;
    bool page=false;                                // the game's Unit Info page is on the upper screen
};

// The page draws its change column one frame after the game's memory: when the column clears (0x021326E0 -> 0,
// frame 21429 on the jobsaccept route) the page still shows it for that frame. A row whose change is still
// drawn on the page (its +/- colours right of the value cells) keeps the game's last value for it.
inline bool page_change_ink(const uint32_t* upper,int row){
    const int top=viewer_fitting_room::PageDigits::row_y[row];
    for(int y=top-2;y<top+10;++y)for(int x=96;x<126;++x){
        const auto p=px(upper,x,y);
        if(p==0x28d3e3 || p==0xeb8271)return true;
    }
    return false;
}
// The unit as the game's page shows it (the Tracker, and the page's own digits). `shown`: the change column
// of the previous frame (nullptr: none).
inline Sheet from_tracker(const Tracker& t,const uint32_t* upper,const std::array<int,8>* shown=nullptr){
    Sheet s;
    const auto& u=t.unit;
    s.ok=u.ok && t.name[0] && t.job_name[0];
    s.number=u.unit_number;s.level=u.level;s.exp=u.exp;s.hp=u.hp;s.max_hp=u.max_hp;s.mp=u.mp;s.max_mp=u.max_mp;s.race=u.race;
    s.name=t.name;s.job=t.job_name;
    s.page=upper && viewer_fitting_room::info_top(upper);
    const bool column=t.step==viewer_fitting_room::Step::change_job;
    for(int i=0;i<8;++i){
        const auto st=viewer_fitting_room::page_stats[i];
        const int native=s.page?t.digits.read(upper,i):-1;
        s.stat[static_cast<size_t>(i)]=native>=0?native:t.value(st);
        int change=column?t.job_change.of(st):0;
        if(!change && shown && s.page && i<4 && page_change_ink(upper,i))change=(*shown)[static_cast<size_t>(i)];
        s.change[static_cast<size_t>(i)]=change;
    }
    for(int i=0;i<viewer_fitting_room::equipment_slots;++i){
        const auto& it=t.equipment[static_cast<size_t>(i)];
        s.item[static_cast<size_t>(i)]=it.ok?it.id:0;
        s.item_name[static_cast<size_t>(i)]=it.ok?it.name:"";
    }
    for(int i=0;i<4;++i)s.ability[static_cast<size_t>(i)]=t.ability_line[static_cast<size_t>(i)].data();
    return s;
}

// The widest compact lettering the page draws in `r` (0 = none).
inline int compact_width(const uint32_t* upper,Rect r){
    int w=0;
    for(int y=r.y;y<r.y+r.h;++y)for(int x=r.x;x<r.x+r.w;++x){
        const auto p=px(upper,x,y);
        if(p==0xcbe3db || p==0x182038)w=std::max(w,x-r.x+1);
    }
    return w;
}
// A name in the card's font, or the page's own compact lettering when the font is too wide. False when
// neither fits between x and end (nothing is drawn then).
inline bool fits(const DrawData& d,const uint32_t* upper,Rect original,bool page,int x,int end,const std::string& s){
    if(s.empty() || viewer_shop_cards::advance(d,s)<=end-x)return true;
    const int w=page && upper?compact_width(upper,original):0;
    return w>0 && w<=end-x;
}
inline void name(Canvas& c,const DrawData& d,const uint32_t* upper,Rect original,int x,int y,int end,const std::string& s){
    if(s.empty())return;
    if(viewer_shop_cards::advance(d,s)<=end-x){text(c,d,x,y,s);return;}
    original.w=compact_width(upper,original);
    viewer_shop_cards::ink(upper,c,original,x,y+3,[](uint32_t v){return v==0xcbe3db || v==0x182038;});
}
inline std::string signed_change(int v){return (v>0?"+":"")+std::to_string(v);}

struct Row1 {int job_x=0,lv_x=0,exp_x=0,meter_x=0;};
inline Row1 row1(const DrawData& d,const Sheet& s,std::string& numbered,std::string& level,std::string& exp){
    numbered=(s.number<10?"0":"")+std::to_string(s.number)+" "+s.name;
    level="Lv. "+std::to_string(s.level);exp="EXP. "+std::to_string(s.exp);
    Row1 r;
    r.job_x=std::max(66,10+viewer_shop_cards::advance(d,numbered)+8);
    r.lv_x=std::max(124,r.job_x+viewer_shop_cards::advance(d,s.job)+8);
    r.exp_x=r.lv_x+viewer_shop_cards::advance(d,level)+8;
    r.meter_x=r.exp_x+viewer_shop_cards::advance(d,exp)+5;
    return r;
}
// The band's four stat columns (upper row Move/Jump/Evasion/Speed with the change column, lower row
// Attack/Defense/Magick/Resistance), sized from the actual words and numbers; the spare room goes
// between the columns. ok=false when they cannot fit with at least 6 pixels between columns.
struct Columns {bool ok=false;std::array<int,4> x{},value{};};
inline Columns columns(const DrawData& d,const Sheet& s){
    Columns c;
    std::array<int,4> need{};
    for(int k=0;k<4;++k){
        const int top=k,bottom=k+4;
        auto adv=[&](const std::string& t){return viewer_shop_cards::advance(d,t);};
        const int label=std::max(adv(viewer_shop::stat_label[viewer_fitting_room::page_stats[top]]),
                                 adv(viewer_shop::stat_label[viewer_fitting_room::page_stats[bottom]]));
        auto num=[&](int i){const int v=s.stat[static_cast<size_t>(i)];return v>=0?adv(std::to_string(v)):0;};
        const int value=std::max(num(top),num(bottom));
        const int ch=s.change[static_cast<size_t>(top)]?2+adv(signed_change(s.change[static_cast<size_t>(top)])):0;
        c.value[static_cast<size_t>(k)]=label+3+value; // offset of the values' right edge from the column start
        need[static_cast<size_t>(k)]=label+3+value+ch;
    }
    const int used=need[0]+need[1]+need[2]+need[3],room=band_right-band_left-used;
    if(room<18)return c;
    int x=band_left;
    for(int k=0;k<4;++k){
        c.x[static_cast<size_t>(k)]=x;c.value[static_cast<size_t>(k)]+=x;
        x+=need[static_cast<size_t>(k)]+room/3;
    }
    c.ok=true;
    return c;
}
// Every name and number fits its place (checked before anything is drawn).
inline bool fits_all(const DrawData& d,const Sheet& s,const uint32_t* upper){
    if(!s.ok)return false;
    std::string numbered,level,exp;
    const Row1 r=row1(d,s,numbered,level,exp);
    if(meter_end-r.meter_x<16 || !columns(d,s).ok)return false;
    const std::string hp=viewer_fitting_cards::health(s.hp,s.max_hp),mp=viewer_fitting_cards::health(s.mp,s.max_mp);
    const int label=std::max(viewer_shop_cards::advance(d,"HP"),viewer_shop_cards::advance(d,"MP"));
    if(vitals_x+label+4+std::max(viewer_shop_cards::advance(d,hp),viewer_shop_cards::advance(d,mp))>378)return false;
    for(int i=0;i<viewer_fitting_room::equipment_slots;++i)
        if(s.item[static_cast<size_t>(i)] && !fits(d,upper,{154,15+16*i,100,14},s.page,name_x,name_end,s.item_name[static_cast<size_t>(i)]))return false;
    for(int i=0;i<4;++i)
        if(!fits(d,upper,{154,105+16*i,100,12},s.page,name_x,name_end,s.ability[static_cast<size_t>(i)]))return false;
    return true;
}

} // namespace accept
#include "dev_unit_page.hpp"
namespace accept {

// The unit's page in the accept card's fixed places (band, emblem with HP / MP, EQUIPMENT, ABILITIES). The Unit Menu
// card draws the same panels at the same places, so going between the two never moves them (owner, Dec 12: fixed,
// accept-card-style places). Call fits_all first.
inline void panels(Canvas& c,const DrawData& d,const Sheet& s,const uint32_t* upper,const viewer_shop::IconMemory& icons){
    const auto& a=*d.assets;
    auto sprite=[&](const viewer_shop::PageSprite& p,int x,int y){viewer_fitting_cards::page_sprite(c,a.page_art,p,x,y);};
    // Band: identity and the eight stats (the page's order, its words and colours, its change column).
    unit_page::band(c,d,s,upper,band_box,true);
    // Emblem (the disc with the race head; without the decorations the head alone, as before), HP / MP.
    box(c,vitals_box.x,vitals_box.y,vitals_box.w,vitals_box.h,0x112738,0x32698a,0x144d7d);
    if(decor::on(d))decor::emblem(c,d,s.race,medallion_x,vitals_box.y+2);
    else sprite(viewer_shop::race_silhouette(s.race),medallion_x,vitals_box.y+2);
    text(c,d,vitals_x,2,"HP",0x96cdf3);right(c,d,378,2,viewer_fitting_cards::health(s.hp,s.max_hp),0xffffef);
    meter(c,vitals_x,15,379-vitals_x,s.hp,s.max_hp,0x3ccad9);
    text(c,d,vitals_x,17,"MP",0xf39c8d);right(c,d,378,17,viewer_fitting_cards::health(s.mp,s.max_mp),0xffffef);
    meter(c,vitals_x,30,379-vitals_x,s.mp,s.max_mp,0xef8445);
    // EQUIPMENT (the game's item icons, an empty slot the game's empty-slot sprite) and ABILITIES (A, A, R, P).
    unit_page::gear(c,d,s,upper,icons,gear_box,1,true);
    unit_page::skills(c,d,s,upper,skills_box,1,true);
}
inline bool draw(Canvas& c,const DrawData& d,const Sheet& s,const uint32_t* upper,const uint32_t* wide,int stride,
                 const viewer_shop::IconMemory& icons,std::vector<uint32_t>* mark=nullptr){
    if(!wide || stride<=256 || !d.assets || !fits_all(d,s,upper))return false;
    scene(c,wide,stride,mark);
    panels(c,d,s,upper,icons);
    return true;
}

} // namespace accept
