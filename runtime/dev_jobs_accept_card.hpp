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
//    nothing changes size at entry or exit), bottom-aligned (viewer_jobs::roster_y): all 192 rows stay, nothing is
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
// jumped at entry and exit): canvas = frame + (roster_x, roster_y).
// v0.4.3 decorations: the column sits at x 270 so the heading ornaments (4 px left of their panels) stay clear of the
// roster; the HP/MP box is tall enough for the emblem disc (32 rows) with the race head.
constexpr Rect band_box{3,3,261,44},vitals_box{270,3,113,37},gear_box{270,40,113,94},skills_box{270,136,113,77};
// The column is drawn this much further to the left, for every unit alike: the longest item name has 94 columns. More is
// not free: the Unit Menu's description box ends at 265 and its shadow at 266. Heading, ornament, emblem and HP / MP stay.
constexpr int column_grow=3;
inline Rect grown(Rect r){return {r.x-column_grow,r.y,r.w+column_grow,r.h};}
constexpr int band_left=8,band_right=259; // the stat columns' room inside the band's rim
constexpr int row_shift=5;           // the rows of the grown column begin right behind its rim ...
constexpr int name_end=380;          // ... and end right before the other: 95 columns for a name
constexpr int icon_x=gear_box.x+decor::row_icon-row_shift,name_x=gear_box.x+decor::row_name-row_shift; // slot icon/name, ability tag/name (DS spacing)
constexpr int mvp_x=233,meter_end=228;
constexpr int medallion_x=272,vitals_x=301; // the emblem (disc 27 wide, race head), then HP/MP
constexpr int figure_x=228;           // the faint figure at the band's right end, behind the right-hand stats

// The game's 16:9 lower frame at the Jobs card's place, whole; around it what the Jobs card shows there (roster_scene).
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

// A name of one line, whole, in `room` columns whatever its length. One that is too long gets narrower word spaces, down to
// 2 columns; only then its letters stand one column closer. Of the game's own names only "Intensification magique" (97) needs
// it, 2 columns in the Unit Menu and Change Jobs, and no name ever takes the page away.
inline std::vector<int> name_steps(const DrawData& d,const std::string& s,int room){
    std::vector<int> step;
    int over=-room;
    for(const char k:s){step.push_back(viewer_shop_cards::advance(d,std::string(1,k)));over+=step.back();}
    for(int pass=0;pass<2;++pass)for(size_t i=0;i<s.size() && over>0;++i){
        const int least=pass?1:2;
        if((s[i]==' ')==!pass && step[i]>least){const int less=pass?1:std::min(over,step[i]-least);step[i]-=less;over-=less;}
    }
    return step;
}
inline void whole_name(Canvas& c,const DrawData& d,int x,int y,int room,const std::string& s,uint32_t ink=0xcfe7df){
    if(viewer_shop_cards::advance(d,s)<=room){text(c,d,x,y,s,ink);return;}
    const auto step=name_steps(d,s,room);
    for(size_t i=0;i<s.size();++i){if(s[i]!=' ')text(c,d,x,y,std::string(1,s[i]),ink);x+=step[i];}
}
inline std::string signed_change(int v){return (v>0?"+":"")+std::to_string(v);}

// The band's first row up to `end`, the meter's last column. Long names with a high level leave less than 16 columns for
// the meter: then the words stand closer together and the meter may be as short as 8. The hero's name can have nine wide
// letters: then they stand 3 apart with a meter of 4, and a name longer still is drawn closer (whole_name).
struct Row1 {int job_x=0,lv_x=0,exp_x=0,meter_x=0,name_room=0;bool ok=false;}; // name_room: for the number and name
inline Row1 row1(const DrawData& d,const Sheet& s,std::string& numbered,std::string& level,std::string& exp,int end=meter_end){
    numbered=(s.number<10?"0":"")+std::to_string(s.number)+" "+s.name;
    level=d.word(viewer_words::level)+(" "+std::to_string(s.level));exp=d.word(viewer_words::exp)+(" "+std::to_string(s.exp));
    Row1 r;
    r.name_room=viewer_shop_cards::advance(d,numbered);
    r.job_x=std::max(66,10+viewer_shop_cards::advance(d,numbered)+8);
    r.lv_x=std::max(124,r.job_x+viewer_shop_cards::advance(d,s.job)+8);
    r.exp_x=r.lv_x+viewer_shop_cards::advance(d,level)+8;
    r.meter_x=r.exp_x+viewer_shop_cards::advance(d,exp)+5;
    r.ok=end-r.meter_x>=16;
    if(r.ok)return r;
    r.job_x=10+viewer_shop_cards::advance(d,numbered)+4;
    r.lv_x=r.job_x+viewer_shop_cards::advance(d,s.job)+4;
    r.exp_x=r.lv_x+viewer_shop_cards::advance(d,level)+4;
    r.meter_x=r.exp_x+viewer_shop_cards::advance(d,exp)+3;
    r.ok=end-r.meter_x>=8;
    if(r.ok)return r;
    const int rest=viewer_shop_cards::advance(d,s.job)+viewer_shop_cards::advance(d,level)+viewer_shop_cards::advance(d,exp)+3*3+1+4;
    r.name_room=std::min(r.name_room,end-10-rest);
    r.job_x=10+r.name_room+3;
    r.lv_x=r.job_x+viewer_shop_cards::advance(d,s.job)+3;
    r.exp_x=r.lv_x+viewer_shop_cards::advance(d,level)+3;
    r.meter_x=r.exp_x+viewer_shop_cards::advance(d,exp)+1;
    const auto step=name_steps(d,numbered,r.name_room);
    int drawn=0;for(const int n:step)drawn+=n;
    r.ok=drawn<=r.name_room;
    return r;
}
// The band's four stat columns (upper row Move/Jump/Evasion/Speed with the change column, lower row
// Attack/Defense/Magick/Resistance), sized from the actual words and numbers; the spare room goes
// between the columns. ok=false when they cannot fit with at least 6 pixels between columns.
struct Columns {bool ok=false;std::array<int,4> x{},value{};};
inline Columns columns(const DrawData& d,const Sheet& s,int left=band_left,int right=band_right){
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
    const int used=need[0]+need[1]+need[2]+need[3],room=right-left-used;
    if(room<18)return c;
    int x=left;
    for(int k=0;k<4;++k){
        c.x[static_cast<size_t>(k)]=x;c.value[static_cast<size_t>(k)]+=x;
        x+=need[static_cast<size_t>(k)]+room/3;
    }
    c.ok=true;
    return c;
}
// Where each stat stands in the band: its word, its row and its value's right edge. English: the columns above, where they
// fit. French has the same order, but wider words: a value with a change beside it moves left as far as it must. Spanish has the
// widest ones: Move over Speed, Jump over Evasion, then the two pairs of attack and defence, so three digits fit
// everywhere. With the change column (the accept card) that is too much for two rows: there Spanish always has three.
struct StatPlaces {bool ok=false;std::array<int,8> x{},row{},value{};};
inline int stat_rows(const DrawData& d,bool changes){return changes && d.language()==dev_game_language::Language::spanish?3:2;}
inline StatPlaces stat_places(const DrawData& d,const Sheet& s,int left=band_left,int right=band_right,int rows=2){
    using dev_game_language::Language;
    StatPlaces p;
    if(d.language()==Language::english){
        const Columns c=columns(d,s,left,right);
        for(size_t i=0;i<8;++i){p.x[i]=c.x[i%4];p.row[i]=static_cast<int>(i/4);p.value[i]=c.value[i%4];}
        p.ok=c.ok;
        if(p.ok)return p;
        // Three digits and changes (a high level) are too much for the columns: closer together, as in French.
    }
    constexpr int spanish_column[8]={0,1,1,0,2,2,3,3},spanish_row[8]={0,0,1,1,0,1,0,1};
    const auto words=stat_words(d);
    const auto adv=[&](const std::string& t){return viewer_shop_cards::advance(d,t);};
    std::array<int,8> column{},end{},after{};
    std::array<int,4> edge{},need{};
    for(size_t i=0;i<8;++i){
        const int n=static_cast<int>(i),v=s.stat[i];
        column[i]=rows==3?n/3:d.language()==Language::spanish?spanish_column[i]:n%4;
        p.row[i]=rows==3?n%3:d.language()==Language::spanish?spanish_row[i]:n/4;
        end[i]=adv(words[i])+3+(v>=0?adv(std::to_string(v)):0);
        after[i]=s.change[i]?2+adv(signed_change(s.change[i])):0;
        auto& k=edge[static_cast<size_t>(column[i])];k=std::max(k,end[i]);
        auto& w=need[static_cast<size_t>(column[i])];w=std::max(w,end[i]+after[i]);
    }
    const int gaps=rows==3?2:3,room=right-left-need[0]-need[1]-need[2]-need[3];
    if(room<2*gaps)return p; // every letter and digit has a free column of its own besides
    std::array<int,4> at{};
    at[0]=left;
    for(size_t k=1;k<4;++k)at[k]=at[k-1]+need[k-1]+room/gaps;
    for(size_t i=0;i<8;++i){
        const auto k=static_cast<size_t>(column[i]);
        p.x[i]=at[k];p.value[i]=at[k]+std::min(edge[k],need[k]-after[i]);
    }
    p.ok=true;return p;
}
// Every name and number fits its place (checked before anything is drawn).
inline bool fits_all(const DrawData& d,const Sheet& s,const uint32_t*,int rows=2){
    if(!s.ok)return false;
    std::string numbered,level,exp;
    const Row1 r=row1(d,s,numbered,level,exp);
    if(!r.ok || !stat_places(d,s,band_left,band_right,rows).ok)return false;
    const std::string hp=viewer_fitting_cards::health(s.hp,s.max_hp),mp=viewer_fitting_cards::health(s.mp,s.max_mp);
    const int label=std::max(viewer_shop_cards::advance(d,d.word(viewer_words::hp)),viewer_shop_cards::advance(d,d.word(viewer_words::mp)));
    if(vitals_x+label+4+std::max(viewer_shop_cards::advance(d,hp),viewer_shop_cards::advance(d,mp))>378)return false;
    return true; // the names of items and abilities are always whole (whole_name)
}

} // namespace accept
#include "dev_unit_page.hpp"
namespace accept {

// The unit's page in the accept card's fixed places (band, emblem with HP / MP, EQUIPMENT, ABILITIES). The Unit Menu
// card draws the same panels at the same places, so going between the two never moves them (owner, Dec 12: fixed,
// accept-card-style places). Call fits_all first.
inline void panels(Canvas& c,const DrawData& d,const Sheet& s,const uint32_t* upper,const viewer_shop::IconMemory& icons,int rows=2){
    const auto& a=*d.assets;
    auto sprite=[&](const viewer_shop::PageSprite& p,int x,int y){viewer_fitting_cards::page_sprite(c,a.page_art,p,x,y);};
    // Band: identity and the eight stats (the page's order, its words and colours, its change column).
    unit_page::band(c,d,s,upper,band_box,true,rows);
    // Emblem (the disc with the race head; without the decorations the head alone, as before), HP / MP.
    const Rect vitals=grown(vitals_box);
    box(c,vitals.x,vitals.y,vitals.w,vitals.h,0x112738,0x32698a,0x144d7d);
    if(decor::on(d))decor::emblem(c,d,s.race,medallion_x,vitals_box.y+2);
    else sprite(viewer_shop::race_silhouette(s.race),medallion_x,vitals_box.y+2);
    text(c,d,vitals_x,2,d.word(viewer_words::hp),0x96cdf3);right(c,d,378,2,viewer_fitting_cards::health(s.hp,s.max_hp),0xffffef);
    meter(c,vitals_x,15,379-vitals_x,s.hp,s.max_hp,0x3ccad9);
    text(c,d,vitals_x,17,d.word(viewer_words::mp),0xf39c8d);right(c,d,378,17,viewer_fitting_cards::health(s.mp,s.max_mp),0xffffef);
    meter(c,vitals_x,30,379-vitals_x,s.mp,s.max_mp,0xef8445);
    // EQUIPMENT (the game's item icons, an empty slot the game's empty-slot sprite) and ABILITIES (A, A, R, P).
    unit_page::gear(c,d,s,upper,icons,gear_box,1,true,nullptr,unit_page::row_h,true);
    unit_page::skills(c,d,s,skills_box,1,true,unit_page::row_h,true);
}
inline bool draw(Canvas& c,const DrawData& d,const Sheet& s,const uint32_t* upper,const uint32_t* wide,int stride,
                 const viewer_shop::IconMemory& icons,std::vector<uint32_t>* mark=nullptr){
    const int rows=stat_rows(d,true);
    if(!wide || stride<=256 || !d.assets || !fits_all(d,s,upper,rows))return false;
    scene(c,wide,stride,mark);
    panels(c,d,s,upper,icons,rows);
    return true;
}

} // namespace accept
