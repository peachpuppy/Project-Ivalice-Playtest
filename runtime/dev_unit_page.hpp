#pragma once
// Included inside viewer_jobs_cards, after dev_jobs_accept_card.hpp.
//
// v0.4.3 (owner, Dec 12: "Yes, B + rework"): the unit's page (the DS upper screen's content) as movable pieces, so every
// Unit Info card can lay it out around the roster the way the Change Jobs accept card does: a band (number and name, job,
// Lv., EXP. and its meter, MVP, the eight stats in the page's order with its change column), EQUIPMENT (the game's item
// icons and empty-slot sprite, in one to three columns) and ABILITIES (A, A, R, P with their names, one per row). The
// values are the page's own (accept::Sheet: the Tracker and the page's digits), so nothing is invented or ahead of the
// game; a name too wide for its place uses the page's own compact lettering, and a layout that cannot fit them all says
// so (fits) before anything is drawn. Positions are relative to each piece's box: the accept card's boxes give exactly
// the accept card (dev_jobs_accept_card_test pins it).
namespace unit_page {
using accept::Sheet;

constexpr int band_h=44,row_h=16,heading_h=11;
// The stat columns between left and right (accept::columns between other edges).
inline accept::Columns columns_between(const DrawData& d,const Sheet& s,int left,int right){
    accept::Columns c;
    std::array<int,4> need{};
    for(int k=0;k<4;++k){
        const int top=k,bottom=k+4;
        auto adv=[&](const std::string& t){return viewer_shop_cards::advance(d,t);};
        const int label=std::max(adv(viewer_shop::stat_label[viewer_fitting_room::page_stats[top]]),
                                 adv(viewer_shop::stat_label[viewer_fitting_room::page_stats[bottom]]));
        auto num=[&](int i){const int v=s.stat[static_cast<size_t>(i)];return v>=0?adv(std::to_string(v)):0;};
        const int value=std::max(num(top),num(bottom));
        const int ch=s.change[static_cast<size_t>(top)]?2+adv(accept::signed_change(s.change[static_cast<size_t>(top)])):0;
        c.value[static_cast<size_t>(k)]=label+3+value;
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
// Where a slot's or an ability's icon, name and name end are in a box laid out in `cols` columns.
struct Slot {int icon_x=0,name_x=0,name_end=0,y=0;};
inline Slot slot_at(Rect box,int i,int count,int cols){
    const int rows=(count+cols-1)/cols,col=i/rows,row=i%rows,cw=(box.w-8)/cols;
    Slot s;
    s.icon_x=box.x+decor::row_icon+col*cw;s.name_x=box.x+decor::row_name+col*cw;
    s.name_end=box.x+4+(col+1)*cw-(col+1<cols?4:0);
    s.y=box.y+heading_h+row_h*row;
    return s;
}
inline int gear_h(int cols){return heading_h+row_h*((viewer_fitting_room::equipment_slots+cols-1)/cols)+3;}
inline int skills_h(int cols){return heading_h+row_h*((4+cols-1)/cols)+3;}

// Every name and number fits (checked before anything is drawn).
inline bool header_fits(const DrawData& d,const Sheet& s){
    std::string numbered,level,exp;
    const accept::Row1 r=accept::row1(d,s,numbered,level,exp);
    return s.ok && accept::meter_end-r.meter_x>=16;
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
inline bool names_fit(const DrawData& d,const Sheet& s,const uint32_t* upper,Rect gear,int gear_cols,Rect skills,int skill_cols,GearWrap* wrap=nullptr){
    if(wrap)*wrap={};
    for(int i=0;i<viewer_fitting_room::equipment_slots;++i){
        const Slot p=slot_at(gear,i,viewer_fitting_room::equipment_slots,gear_cols);
        const auto k=static_cast<size_t>(i);
        if(!s.item[k] || accept::fits(d,upper,{154,15+16*i,100,14},s.page,p.name_x,p.name_end,s.item_name[k]))continue;
        if(!wrap || gear_cols!=1)return false;
        wrap->split[k]=gear_break(d,s.item_name[k],p.name_end-p.name_x);
        if(!wrap->split[k])return false;
        wrap->extra+=GearWrap::step;
    }
    for(int i=0;i<4;++i){
        const Slot p=slot_at(skills,i,4,skill_cols);
        if(!accept::fits(d,upper,{154,105+16*i,100,12},s.page,p.name_x,p.name_end,s.ability[static_cast<size_t>(i)]))return false;
    }
    return true;
}
inline bool fits(const DrawData& d,const Sheet& s,const uint32_t* upper,Rect band,Rect gear,int gear_cols,Rect skills,int skill_cols){
    return header_fits(d,s) && columns_between(d,s,band.x+5,band.x+band.w-5).ok &&
           names_fit(d,s,upper,gear,gear_cols,skills,skill_cols);
}

// The header strip's words (number and name, job, Lv., EXP. and its meter, MVP), dx/dy from the accept card's band.
inline void header_text(Canvas& c,const DrawData& d,const Sheet& s,const uint32_t* upper,int dx,int dy){
    std::string numbered,level,exp;
    const accept::Row1 r=accept::row1(d,s,numbered,level,exp);
    text(c,d,10+dx,5+dy,numbered);text(c,d,r.job_x+dx,5+dy,s.job);
    text(c,d,r.lv_x+dx,5+dy,level,0xf3c773);text(c,d,r.exp_x+dx,5+dy,exp,0xf3c773);
    meter(c,r.meter_x+dx,10+dy,accept::meter_end-r.meter_x,s.exp,100,0xf3aa32);
    if(s.page)viewer_shop_cards::ink(upper,c,{98,176,26,8},accept::mvp_x+dx,10+dy,[&](uint32_t v){return v!=px(upper,94,175);});
}
// The header strip alone, in a box of header_h rows and the band's width (a card with no room for the whole band).
constexpr int header_h=20;
inline void header(Canvas& c,const DrawData& d,const Sheet& s,const uint32_t* upper,Rect bx){
    box(c,bx.x,bx.y,bx.w,bx.h,0x073455,0x55bfdb,0x004979);
    viewer_clan::rounded(c,bx.x+4,bx.y+3,bx.w-8,14,2,0x003051);
    header_text(c,d,s,upper,bx.x-accept::band_box.x,bx.y-accept::band_box.y);
}
// The roster's third and fourth rows pass under a wide stats panel. Keep
// the eight values in page order in the narrow space above the portrait.
constexpr int stats_h=89;
struct StatColumn {int label=0,value=0;};
inline StatColumn stat_column(const DrawData& d,const Sheet& s,Rect bx){
    int need=0;
    for(int i=0;i<8;++i){
        const int v=s.stat[static_cast<size_t>(i)];
        const int label=viewer_shop_cards::advance(d,viewer_shop::stat_label[viewer_fitting_room::page_stats[i]]);
        const int digits=v<0?0:viewer_shop_cards::advance(d,std::to_string(v));
        need=std::max(need,label+3+digits);
    }
    const int inset=std::min(5,(bx.w-need)/2);
    if(inset<3 || bx.h<stats_h)return {};
    return {bx.x+inset,bx.x+bx.w-inset};
}
inline void stats(Canvas& c,const DrawData& d,const Sheet& s,Rect bx,StatColumn col){
    box(c,bx.x,bx.y,bx.w,bx.h,0x073455,0x55bfdb,0x004979);
    // The font has blank rows above its ink. Two shorter gaps keep the
    // final descenders clear of the rim without shrinking any glyphs.
    constexpr int baseline_offset[]={-1,10,20,31,42,53,63,74};
    for(int i=0;i<8;++i){
        const int y=bx.y+baseline_offset[i],v=s.stat[static_cast<size_t>(i)];
        text(c,d,col.label,y,viewer_shop::stat_label[viewer_fitting_room::page_stats[i]]);
        if(v>=0)right(c,d,col.value,y,std::to_string(v),0x61fbfb);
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
    const accept::Columns col=columns_between(d,s,bx.x+5,edge);
    for(int i=0;i<8;++i){
        const int k=i%4,y=19+dy+12*(i/4);
        text(c,d,col.x[static_cast<size_t>(k)],y,viewer_shop::stat_label[viewer_fitting_room::page_stats[i]]);
        const int v=s.stat[static_cast<size_t>(i)],change=s.change[static_cast<size_t>(i)];
        if(v>=0)right(c,d,col.value[static_cast<size_t>(k)],y,std::to_string(v),0x61fbfb);
        if(change)text(c,d,col.value[static_cast<size_t>(k)]+2,y,accept::signed_change(change),change>0?0x28d3e3:0xeb8271,0x081828);
    }
}
// EQUIPMENT in `cols` columns: the game's item icons (an empty slot is the game's empty-slot sprite) and their names.
inline void gear(Canvas& c,const DrawData& d,const Sheet& s,const uint32_t* upper,const viewer_shop::IconMemory& icons,Rect bx,int cols,bool decorations,const GearWrap* wrap=nullptr){
    if(wrap)bx.h+=wrap->extra;
    const auto& a=*d.assets;
    auto sprite=[&](const viewer_shop::PageSprite& p,int x,int y){viewer_fitting_cards::page_sprite(c,a.page_art,p,x,y);};
    if(decorations && decor::on(d))box(c,bx.x,bx.y,bx.w,bx.h,decor::border_dark,decor::equipment_light,0x3071db);
    else box(c,bx.x,bx.y,bx.w,bx.h,0x0c3469,0x557de7,0x3071db);
    if(decorations)decor::diamond(c,d,bx.x,bx.y);
    const int heading=bx.x+decor::equipment_heading;
    sprite(viewer_shop::sprite_equipment_1,heading,bx.y+2);sprite(viewer_shop::sprite_equipment_2,heading+32,bx.y+2);
    int shift=0;
    for(int i=0;i<viewer_fitting_room::equipment_slots;++i){
        Slot p=slot_at(bx,i,viewer_fitting_room::equipment_slots,cols);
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
        }else accept::name(c,d,upper,{154,sy,100,14},p.name_x,p.y-1,p.name_end,name);
    }
}
// ABILITIES in `cols` columns: A, A, R, P with their names.
inline void skills(Canvas& c,const DrawData& d,const Sheet& s,const uint32_t* upper,Rect bx,int cols,bool decorations){
    const auto& a=*d.assets;
    auto sprite=[&](const viewer_shop::PageSprite& p,int x,int y){viewer_fitting_cards::page_sprite(c,a.page_art,p,x,y);};
    if(decorations && decor::on(d))box(c,bx.x,bx.y,bx.w,bx.h,decor::border_dark,decor::abilities_light,0x08b2b2);
    else box(c,bx.x,bx.y,bx.w,bx.h,0x00656d,0x53cecb,0x08b2b2);
    if(decorations)decor::dot(c,d,bx.x,bx.y);
    const int heading=bx.x+decor::abilities_heading;
    sprite(viewer_shop::sprite_abilities_1,heading,bx.y+2);sprite(viewer_shop::sprite_abilities_2,heading+32,bx.y+2);
    const viewer_shop::PageSprite* tags[]={&viewer_shop::sprite_tag_a,&viewer_shop::sprite_tag_a,
                                           &viewer_shop::sprite_tag_r,&viewer_shop::sprite_tag_p};
    for(int i=0;i<4;++i){
        const Slot p=slot_at(bx,i,4,cols);
        sprite(*tags[i],p.icon_x,p.y);
        accept::name(c,d,upper,{154,105+16*i,100,12},p.name_x,p.y-1,p.name_end,s.ability[static_cast<size_t>(i)]);
    }
}

} // namespace unit_page
