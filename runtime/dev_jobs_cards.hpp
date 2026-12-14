#pragma once
#include "dev_fitting_cards.hpp"
#include "dev_jobs_backdrop.hpp"
#include <cstdio>

namespace viewer_jobs_cards {
using viewer_shop_cards::Canvas;
using viewer_clan::DrawData;
using viewer_clan::Layout;
using viewer_layout::Rect;
using viewer_fitting_room::Tracker;
using viewer_jobs::UnitMenuPage;
using viewer_shop::px;
constexpr int width=viewer_clan::width,height=viewer_clan::height;
// v0.4.3 B + rework: Help and Back left of the JOBS list, above the game's portrait, clear of the units (owner, Dec 12: avoid
// covering units where it is easy).
constexpr Rect back_button{69,96,49,16},help_button{42,77,76,16};
// The JOBS list below the band, right of the game's portrait (it may cover units: Back leads to the Unit Menu and from
// there to the roster card, which shows them all). The Help box opens over it, from help_top.
constexpr Rect jobs_list{122,50,143,103};
constexpr int help_top=50;

inline void box(Canvas& c,int x,int y,int w,int h,uint32_t rim,uint32_t light,uint32_t fill){
    viewer_clan::rounded(c,x+1,y+2,w,h,3,0x0c1826);
    viewer_clan::rounded(c,x,y,w,h,3,rim);
    viewer_clan::rounded(c,x+1,y+1,w-2,h-2,2,light);
    viewer_clan::rounded(c,x+2,y+2,w-4,h-4,2,fill);
}
inline void text(Canvas& c,const DrawData& d,int x,int y,const std::string& s,uint32_t ink=0xcfe7df,uint32_t edge=0x182038){
    viewer_clan::label(c,d,x,y,s,edge,edge,ink);
}
inline void right(Canvas& c,const DrawData& d,int x,int y,const std::string& s,uint32_t color){
    text(c,d,x-viewer_shop_cards::advance(d,s),y,s,color);
}
inline void meter(Canvas& c,int x,int y,int w,int value,int capacity,uint32_t color){
    viewer_clan::rounded(c,x,y,w,5,2,0x142434);
    viewer_clan::band(c,x+1,y+1,w-2,3,0x1c455d);
    if(capacity>0 && value>0)
        viewer_clan::band(c,x+1,y+1,std::clamp((value*(w-2)+capacity-1)/capacity,1,w-2),3,color);
}
// Wider native equipment and ability names already have a compact version on the upper page.
// Keep the game's entire original lettering when its larger UI font would overflow the card.
inline void page_name(Canvas& c,const DrawData& d,const uint32_t* upper,Rect original,
                      int x,int y,int end,const char* name){
    if(!name[0])return;
    if(viewer_shop_cards::advance(d,name)<=end-x){text(c,d,x,y,name);return;}
    original.w=std::min(original.w,end-x);
    viewer_shop_cards::ink(upper,c,original,x,y+3,[](uint32_t v){return v==0xcbe3db || v==0x182038;});
}
// ---- v0.4.3 decorations (owner, Dec 12: "Yes, add them"): the DS Unit Info page's own art, drawn new ---------------
// From the player's cartridge (viewer_shop::PageBackground, the page's background layer; the ornaments are page
// sprites). Older asset files have no background layer: then none of the three is drawn.
namespace decor {
// The faint figure behind the stats: the background's statue on its tower, in a 32x104 block at DS (96, 72) drawn
// with palette bank 12. The block also repaints the page's rings behind it: the inner ring 0x3D20 (bank 12 colour 12)
// inside the ring edge, the outer ring 0x4560 (colour 15) outside it; the edge is a circle centred at DS (58, -2),
// radius 141 (fitted to the rings beside the block: 42 edge points, 0.33 px spread). So the figure is colour 10
// (0x34E1, the statue) anywhere, and colour 12 outside the ring edge (the tower); the edge's shading (13, 14) and the
// rings are not drawn. The page starts it 8 rows above the Move row's lettering, right of the value column. The cards'
// panels are the inner ring's blue, so the whole figure takes the page's figure colour (colour 10, 0x34E1): one shade
// darker than its ground, as the statue on the page.
constexpr Rect figure_src{96,72,32,104};
constexpr int figure_above_move=8;
constexpr int ring_x=58,ring_y=-2,ring_r=141;
inline bool figure_ink(int x,int y,int k){
    const int dx=x-ring_x,dy=y-ring_y;
    return k==12*16+10 || (k==12*16+12 && dx*dx+dy*dy>=ring_r*ring_r);
}
// The emblem disc behind the race head: DS (0..26, 8..39), cut by the DS screen's left edge as on the page; the
// head is drawn 3 rows below the disc's top (DS 11). Inside its circle (centre 10.5, 23.5, radius 16.5), without
// the name strip (bank 10, colour 0) and the page ground around it (colour 15).
constexpr Rect disc_src{0,8,27,32};
constexpr int head_dy=3;
inline bool disc_ink(int x,int y,int k){
    const int dx=2*x-21,dy=2*y-47;
    return k && k!=10*16 && k!=10*16+15 && dx*dx+dy*dy<=33*33;
}
// The heading ornaments over a panel's top-left corner, as the DS page draws them (upper screen, frame 21425): the
// panel's left border (dark 0x000830, light beside it) IS the ornament's stem, so the diamond sits 8 px left of the
// EQUIPMENT panel's left border and the dot 7 px left of the ABILITIES one, both 7 rows above the panel's top border.
// From the border the page starts the headings at +9 (EQUIPMENT) / +7 (ABILITIES) and 2 rows down, the slot icons and
// ability tags at +4, the names at +20 (DS: borders x 134, diamond 126, dot 127, headings 143/141, icons 138, names 154).
// With the ornaments the panels take the page's border colours, so stem and border meet pixel for pixel.
constexpr int diamond_dx=-8,dot_dx=-7,ornament_dy=-7;
constexpr int equipment_heading=9,abilities_heading=7,row_icon=4,row_name=20;
constexpr uint32_t border_dark=0x000830,equipment_light=0x69bafb,abilities_light=0x38f3fb;
template<class Keep>
inline void background(Canvas& c,const viewer_shop::PageBackground& bg,Rect src,int x,int y,Rect clip,Keep keep){
    for(int j=0;j<src.h;++j)for(int i=0;i<src.w;++i){
        const int tx=x+i,ty=y+j;
        if(tx<clip.x || ty<clip.y || tx>=clip.x+clip.w || ty>=clip.y+clip.h || tx<0 || ty<0 || tx>=width || ty>=height)continue;
        const int k=bg.at(src.x+i,src.y+j);
        if(keep(src.x+i,src.y+j,k))c[static_cast<size_t>(ty)*width+tx]=bg.rgb[static_cast<size_t>(k)];
    }
}
inline bool on(const DrawData& d){return d.assets && d.assets->page_bg.ok() && d.assets->page_art.ok();}
inline void figure(Canvas& c,const DrawData& d,int x,int y,Rect clip){
    if(!on(d))return;
    const auto& bg=d.assets->page_bg;
    const uint32_t ink=bg.rgb[12*16+10];
    for(int j=0;j<figure_src.h;++j)for(int i=0;i<figure_src.w;++i){
        const int tx=x+i,ty=y+j,sx=figure_src.x+i,sy=figure_src.y+j;
        if(tx<clip.x || ty<clip.y || tx>=clip.x+clip.w || ty>=clip.y+clip.h || tx<0 || ty<0 || tx>=width || ty>=height)continue;
        if(figure_ink(sx,sy,bg.at(sx,sy)))c[static_cast<size_t>(ty)*width+tx]=ink;
    }
}
inline void emblem(Canvas& c,const DrawData& d,int race,int x,int y){
    if(!on(d))return;
    background(c,d.assets->page_bg,disc_src,x,y,{0,0,width,height},[](int sx,int sy,int k){return disc_ink(sx,sy,k);});
    viewer_fitting_cards::page_sprite(c,d.assets->page_art,viewer_shop::race_silhouette(race),x,y+head_dy);
}
inline void diamond(Canvas& c,const DrawData& d,int panel_x,int panel_y){
    if(on(d))viewer_fitting_cards::page_sprite(c,d.assets->page_art,viewer_shop::sprite_ornament_equipment,panel_x+diamond_dx,panel_y+ornament_dy);
}
inline void dot(Canvas& c,const DrawData& d,int panel_x,int panel_y){
    if(on(d))viewer_fitting_cards::page_sprite(c,d.assets->page_art,viewer_shop::sprite_ornament_abilities,panel_x+dot_dx,panel_y+ornament_dy);
}
} // namespace decor
// Jobs card emblem place (owner: decorations in the Jobs card and the accept card alike): in the HP/MP box, left of
// HP/MP, as the DS page draws HP/MP beside its emblem.
constexpr int jobs_emblem_x=48,jobs_emblem_y=160;
inline void details(Canvas& c,const DrawData& d,const Tracker& t,const uint32_t* upper,
                    const viewer_shop::IconMemory& icons,bool job_preview=true,bool decorations=false){
    const auto& unit=t.unit;
    box(c,151,5,228,204,0x073455,0x55bfdb,0x004979);
    viewer_clan::rounded(c,155,9,220,24,2,0x003051);
    // The faint figure right of the value column, under the header strip and above the ABILITIES box (DS: from 8
    // rows above the Move lettering; here from the first row below the strip, so it is whole).
    if(decorations)decor::figure(c,d,222,33,{151,33,103,104});
    std::string numbered=(unit.unit_number<10?"0":"")+std::to_string(unit.unit_number)+" "+t.name;
    std::string level="Lv. "+std::to_string(unit.level),exp="EXP. "+std::to_string(unit.exp);
    // The second line is available for unusually long names or jobs.
    int job_x=std::max(216,163+viewer_shop_cards::advance(d,numbered));
    bool wrap=job_x+viewer_shop_cards::advance(d,t.job_name)>270;
    if(viewer_shop_cards::advance(d,numbered)<=111)text(c,d,159,wrap?6:9,numbered);
    else viewer_shop_cards::ink(upper,c,{0,0,118,13},159,8,[](uint32_t p){
        return p==0x28b2e3 || p==0xcbe3db || p==0x182038;
    });
    page_name(c,d,upper,{18,16,103,12},wrap?159:job_x,wrap?18:9,272,t.job_name);
    text(c,d,275,9,level,0xf3c773);right(c,d,370,9,exp,0xf3c773);
    meter(c,324,25,44,unit.exp,100,0xf3aa32);
    for(int i=0;i<8;++i){
        auto stat=viewer_fitting_room::page_stats[i];int y=35+12*i;
        text(c,d,159,y,viewer_shop::stat_label[stat]);
        int native=t.digits.read(upper,i),value=native>=0?native:t.value(stat);
        if(value>=0)right(c,d,227,y,std::to_string(value),0x61fbfb);
        int change=job_preview?t.job_change.of(stat):0;
        if(change)text(c,d,231,y,(change>0?"+":"")+std::to_string(change),change>0?0x28d3e3:0xeb8271,0x081828);
    }
    const auto& a=*d.assets;
    // With the decorations the panel takes the DS page's border and spacing beside the ornament (decor::...).
    const bool ornaments=decorations && decor::on(d);
    if(ornaments)box(c,254,35,121,99,decor::border_dark,decor::equipment_light,0x3071db);
    else box(c,254,35,121,99,0x0c3469,0x557de7,0x3071db);
    if(ornaments)decor::diamond(c,d,254,35);
    auto sprite=[&](const viewer_shop::PageSprite& s,int x,int y){viewer_fitting_cards::page_sprite(c,a.page_art,s,x,y);};
    const int heading_x=ornaments?254+decor::equipment_heading:257,icon_x=ornaments?254+decor::row_icon:256,name_x=ornaments?254+decor::row_name:274;
    sprite(viewer_shop::sprite_equipment_1,heading_x,37);sprite(viewer_shop::sprite_equipment_2,heading_x+32,37);
    for(int i=0;i<viewer_fitting_room::equipment_slots;++i){
        const auto& it=t.equipment[i];int sy=15+i*16,y=48+i*16;
        if(!it.ok){sprite(viewer_shop::sprite_empty_slot,icon_x,y);continue;}
        int pal=icons.known(it.id)?icons.get(it.id):viewer_shop::nearest_palette(upper,a.icons,it.id,138,sy);
        if(pal>=0 && a.icons.ok())viewer_shop::Canvas{c.data(),width,height}.item_icon(icon_x,y,a.icons,it.id,pal);
        else viewer_shop_cards::ink(upper,c,{138,sy+(i==0?3:0),16,i==0?13:16},icon_x,y+(i==0?3:0),
                                   [](uint32_t v){return v!=0x3071db && v!=0x1859ba;});
        page_name(c,d,upper,{154,sy,100,14},name_x,y-1,374,it.name);
    }
    if(!job_preview)return; // The parent has its own ability, effect and footer layout.
    const viewer_shop::PageSprite* tags[]={&viewer_shop::sprite_tag_a,&viewer_shop::sprite_tag_a,
                                           &viewer_shop::sprite_tag_r,&viewer_shop::sprite_tag_p};
    std::array<int,4> compact_width{};
    for(int i=0;i<4;++i)if(t.ability_line[i][0]){
        for(int x=0;x<100;++x)for(int j=0;j<12;++j){
            auto p=px(upper,154+x,105+16*i+j);
            if(p==0xcbe3db || p==0x182038)compact_width[i]=std::max(compact_width[i],x+1);
        }
    }
    bool stacked=compact_width[0]+compact_width[2]>181 || compact_width[1]+compact_width[3]>181;
    if(ornaments)box(c,155,137,220,(t.effect_lines || stacked)?70:56,decor::border_dark,decor::abilities_light,0x08b2b2);
    else box(c,155,137,220,(t.effect_lines || stacked)?70:56,0x00656d,0x53cecb,0x08b2b2);
    if(ornaments)decor::dot(c,d,155,137);
    const int abilities_x=ornaments?155+decor::abilities_heading:159,tag_x=ornaments?155+decor::row_icon:159;
    sprite(viewer_shop::sprite_abilities_1,abilities_x,139);sprite(viewer_shop::sprite_abilities_2,abilities_x+32,139);
    for(int i=0;i<4;++i){
        int line=i%2;
        int split=std::clamp(271,tag_x+17+compact_width[line],std::max(tag_x+17+compact_width[line],357-compact_width[line+2]));
        // When two native names together exceed a single row, use the original
        // page's four rows; each gets the full native text width and its own tag.
        int x=stacked?189:i<2?tag_x:split,y=stacked?148+14*i:152+17*line;
        sprite(*tags[i],x,y);
        page_name(c,d,upper,{154,105+16*i,100,12},x+17,y-1,stacked?320:i>=2?374:split,t.ability_line[i].data());
    }
    // Equipped effects occupy the last lines below P on the native page.
    // Keep their full native wording and inline symbols. MVP moves beside the roster when needed.
    if(t.effect_lines)
        viewer_shop_cards::ink(upper,c,{137,169,117,22},stacked?8:162,stacked?109:184,[](uint32_t v){return v!=0x08b2b2;});
    viewer_shop_cards::ink(upper,c,{98,176,26,8},t.effect_lines?8:159,t.effect_lines?114:197,
                           [&](uint32_t v){return v!=px(upper,94,175);});
}
inline void vitals(Canvas& c,const DrawData& d,const viewer_fitting_room::Unit& u,int end=146){
    box(c,46,153,end-46,51,0x112738,0x32698a,0x144d7d);
    text(c,d,77,156,"HP",0x96cdf3);
    right(c,d,end-3,156,viewer_fitting_cards::health(u.hp,u.max_hp),0xffffef);
    meter(c,81,171,end-87,u.hp,u.max_hp,0x3ccad9);
    text(c,d,77,177,"MP",0xf39c8d);
    right(c,d,end-3,177,viewer_fitting_cards::health(u.mp,u.max_mp),0xffffef);
    meter(c,81,192,end-87,u.mp,u.max_mp,0xef8445);
}

inline bool list_ink(uint32_t v){
    return v==0xcfe7df || v==0x1c243c || v==0x65716d || v==0x0c101c || v==0xcfe700 || v==0x1c2400;
}
inline bool cursor_ink(uint32_t v){
    return v==0xdf4500 || v==0xff8600 || v==0xffcf55 || v==0xffffa6 ||
           v==0x002445 || v==0x00456d || v==0x00345d;
}
inline void list(Canvas& c,const DrawData& d,Layout& hits,const uint32_t* lower,
                 const viewer_jobs::UnitMenuState& page,bool input){
    const int ox=jobs_list.x-4,oy=jobs_list.y-8; // the layout below was drawn for a list at 4,8
    box(c,jobs_list.x,jobs_list.y,jobs_list.w,jobs_list.h,0x123449,0x68c3ce,0x2486a6);
    viewer_clan::rounded(c,8+ox,12+oy,10,10,5,0x0c3445);
    viewer_clan::rounded(c,9+ox,13+oy,8,8,4,0x5edbd3);viewer_clan::rounded(c,10+ox,14+oy,6,6,3,0x2cefb6);
    text(c,d,22+ox,9+oy,"JOBS",0x9affdf,0x123449);
    int rows=std::clamp(page.length-page.first,0,5);
    for(int i=0;i<rows;++i){
        int y=28+15*i+oy,sy=54+16*i;
        if(page.row==page.first+i){
            viewer_clan::rounded(c,9+ox,y+1,127,14,4,0x0cc7b6);
            viewer_clan::rounded(c,10+ox,y+2,125,12,3,0x2cefb6);
        }
        viewer_shop_cards::ink(lower,c,{71,sy+4,10,9},12+ox,y+3,cursor_ink);
        int end=82;
        for(int x=82;x<174;++x)for(int j=0;j<15;++j)
            if(list_ink(px(lower,x,sy+j)))end=std::max(end,x+1);
        viewer_shop_cards::ink(lower,c,{82,sy,end-82,15},24+ox,y,list_ink);
        int filled=0;
        for(int x=175;x<237;++x){
            auto p=px(lower,x,sy+6);filled+=p==0x2cb696 || p==0xfff7b6;
        }
        int bar_x=std::max(91,27+end-82)+ox;meter(c,bar_x,y+5,132+ox-bar_x,filled,62,0x2cb696);
        if(input)hits.map({83,sy,127,15},9+ox,y);
    }
    viewer_clan::band(c,139+ox,32+oy,3,63,0x003451);
    int thumb=std::max(4,63*rows/std::max(1,page.length));
    int travel=(63-thumb)*page.first/std::max(1,page.length-rows);
    viewer_clan::band(c,139+ox,32+oy+travel,3,thumb,0x00d7df);
    for(int i=0;i<3;++i){
        viewer_clan::band(c,140-i+ox,28+i+oy,2*i+1,1,0xffa62c);
        viewer_clan::band(c,138+i+ox,97+i+oy,5-2*i,1,0xffa62c);
    }
    if(input){hits.map({246,51,10,10},135+ox,24+oy);hits.map({246,122,10,10},135+ox,94+oy);}
}
// The owner is established from the unit and Jobs step. This checks only that the
// visible rows have landed before sampling their names, mastery bars and cursor.
inline bool list_landed(const uint32_t* lower){
    // The right rim is already present one frame before landing, when the job
    // labels and cursor are still ten pixels to the right. Check both edges;
    // this part of the left rim remains exposed under the native Help window.
    return px(lower,66,128)==0x0c1424 && px(lower,67,128)==0x55c7d7 &&
           px(lower,245,135)==0x2486a6 && px(lower,245,136)==0x14559e;
}
inline bool list_sliding(const uint32_t* lower){
    for(int x=65;x<256;x+=2)
        if(px(lower,x,38)==0x0c1424 && px(lower,x,39)==0x55c7d7 && px(lower,x,40)==0x2486a6)return true;
    return false;
}

enum class Overlay {none,help,confirm};
// closing_last: the Change Jobs question's last two closing frames (its +0x1A8 scale counts 4096 down by 768 a frame
// while it closes, phase 4; jobsaccept 21301-21306: 3328 ... 256, gone at 21307). A screen-piece move the window asks
// for after showing frame N reaches picture N+2 (polygon dump, main PC build 62: asked at 21306, moved from 21308),
// so asking from 21305 (scale 1024) moves the pieces in 21307, the first picture without the box.
struct Dialog {Overlay kind=Overlay::none;bool ready=false;bool closing_last=false;};
inline Dialog dialog(const viewer_shop::Ram& r){
    const auto manager=r.u32(0x021299ec),active=r.u32(0x021299f0);
    if(manager%4 || !r.ok(manager,4))return {};
    Dialog found;
    uint32_t previous=0,node=r.u32(manager);
    for(int count=0;node;++count){
        if(count>=128 || node%4 || !r.ok(node,8) || r.u32(node)!=previous)return {};
        if(r.ok(node,0x324) && r.u32(node+0x274)==node){
            auto mode=r.u32(node+0x270),phase=r.u32(node+0x288);
            int choices=r.u8(node+0x318),a=r.u16(node+0x320),b=r.u16(node+0x322);
            if(!choices && a==0xffff && b==0xffff && (mode==0x1066 || mode==0x1067) && node!=active)
                found={Overlay::help,mode==0x1066 && phase==2};
            if(choices==2 && a==16 && b==17 && (mode==0x66 || mode==0x70 || mode==0x76)){
                found={Overlay::confirm,mode==0x76 && phase==7 && node==active && r.u16(node+0x31c)<2};
                found.closing_last=mode==0x76 && phase==4 && node==active && static_cast<int16_t>(r.u16(node+0x1a8))<=2*768;
            }
        }
        previous=node;node=r.u32(node+4);
    }
    return found;
}
inline bool dialog_ink(uint32_t p){
    return p==0xcfe7df || p==0x1c243c || p==0xff4d0c || p==0xffcf6d || p==0xfff7b6 || p==0xff8600 || p==0xdf4500 ||
           p==0xffcf55 || p==0xffffa6 || p==0x002445 || p==0x00456d || p==0x00345d;
}
// The native confirmation draws two lines of warning above its two answers.
// Reflow the visible words at their original size, including the game's text reveal.
inline void confirm_warning(Canvas& c,const uint32_t* lower,Rect src,int dx,int dy,int w,int answers){
    constexpr int line_h=16,word_gap=3;
    const auto letter=[](uint32_t p){return p==0xcfe7df || p==0x1c243c;};
    const int first=std::max(0,answers-2*line_h);
    int used=0,out_row=0,margin=-1;
    for(int y=first;y<answers;y+=line_h){
        const int h=std::min(line_h,answers-y);
        const auto occupied=[&](int x){
            for(int j=0;j<h;++j)if(letter(px(lower,src.x+x,src.y+y+j)))return true;
            return false;
        };
        int previous_end=-1;
        for(int x=0;x<src.w;){
            while(x<src.w && !occupied(x))++x;
            if(x==src.w)break;
            int begin=x,end=++x;
            while(x<src.w && x-end<word_gap){
                if(occupied(x))end=x+1;
                ++x;
            }
            if(margin<0)margin=begin;
            const int word=end-begin;
            int gap=used?(previous_end<0?word_gap:begin-previous_end):0;
            if(out_row==0 && used && used+gap+word>w*4/5){out_row=1;used=gap=0;}
            viewer_shop_cards::ink(lower,c,{src.x+begin,src.y+y,word,h},dx+margin+used+gap,dy+first+out_row*line_h,letter);
            used+=gap+word;previous_end=end;
        }
    }
}
inline void draw_dialog(Canvas& c,Layout& hits,const uint32_t* lower,Rect src,Dialog message){
    // Preserve the game's actual formatted description, selection, text reveal and
    // open/close motion. The same translation maps a pointer back into the real dialog.
    // Help sits over the job list. The "Proceed?" question sits bottom-right (owner choice B, Dec 8):
    // every stat and its +1/+5 change and HP/MP stay visible; it covers the ability list and Back.
    const bool confirm=message.kind==Overlay::confirm;
    // The settled question shares the inset of the details panel; the vitals card ends at x 146.
    constexpr int confirm_width=219;
    const int w=confirm?std::min(src.w,confirm_width):src.w;
    int dx=confirm?std::max(3,375-w):std::max(3,7+(250-src.w)/2);
    int dy=confirm?std::max(3,209-src.h):std::max(help_top+2,help_top+6+(54-src.h)/2);
    box(c,dx-2,dy-2,w+4,src.h+4,0x123449,0x75dfd7,0x247d86);
    constexpr int row_h=16;
    const int answers=std::max(0,src.h-2*row_h-2);
    if(src.w>w){
        confirm_warning(c,lower,src,dx,dy,w,answers);
        viewer_shop_cards::ink(lower,c,{src.x,src.y+answers,w,src.h-answers},dx,dy+answers,dialog_ink);
    }else viewer_shop_cards::ink(lower,c,src,dx,dy,dialog_ink);
    if(message.kind==Overlay::confirm && message.ready && src.h>=60){
        for(int i=0;i<2;++i)hits.map({src.x+4,src.y+answers+row_h*i,w-8,row_h},dx+4,dy+answers+row_h*i);
    }
}
inline void help_pill(Canvas& c,const DrawData& d,const uint32_t* lower,bool open){
    viewer_shop_cards::button_body(c,help_button.x,help_button.y,help_button.w);
    const char* label=open?"Close Help":"Help";
    const int group=16+viewer_shop_cards::advance(d,label);
    int x=help_button.x+(help_button.w-group)/2;
    viewer_shop_cards::ink(lower,c,{166,177,12,13},x,help_button.y+1,[](uint32_t v){
        return v==0 || v==0x6d6d5d || v==0xaeae96 || v==0xffffef;
    });
    viewer_clan::label(c,d,x+16,help_button.y,label,0xe7a634,0xcf8e3c,0x382818);
}
inline void back_pill(Canvas& c,const DrawData& d,Rect b=back_button){
    viewer_shop_cards::button_body(c,b.x,b.y,b.w);
    viewer_clan::rounded(c,b.x+5,b.y+2,12,12,5,0x241914);
    viewer_clan::rounded(c,b.x+6,b.y+3,10,10,4,0xffffef);
    viewer_clan::label(c,d,b.x+7,b.y,"B",0xffffef,0x998d68,0x201810);
    viewer_clan::label(c,d,b.x+20,b.y,"Back",0xe7a634,0xcf8e3c,0x382818);
}
#include "dev_jobs_accept_card.hpp"
// v0.4.3 (owner, Dec 12: "Yes, B + rework"): the Unit Info roster while no card is up (a card not ready yet, a fade, a
// screen between two cards) is shown at the same place as every Unit Info card (viewer_jobs::roster_scene), not stretched
// over the whole window, so a hand-off between a card and the game's own screen never moves or rescales the grid. Only
// while the frame shows the roster's own floor (viewer_jobs::roster_floor). Taps reach the game 1:1 (DS = canvas -12,-24).
struct PlainRoster {
    Canvas canvas;
    Layout hits;
    bool visible=false;
    void update(bool unit_menu,bool card,const uint32_t* wide,int stride){
        hits.pieces.clear();visible=false;
        if(!unit_menu || card || !wide || stride<=256 || !viewer_jobs::roster_floor(wide,stride))return;
        viewer_jobs::roster_scene(canvas,wide,stride);
        hits.map({0,0,256,192},viewer_jobs::roster_x+(stride-256)/2,viewer_jobs::roster_y);
        visible=true;
    }
};
struct State {
    Canvas canvas,list_pixels;
    Layout hits;
    viewer_jobs::RosterBackdrop backdrop;
    uint32_t record=0;
    int list_job=-1; // The equipped job owns the gold label in a cached list.
    viewer_jobs_portrait::Portrait face{};
    const viewer_jobs_portrait::Portrait* face_source=nullptr;
    int prior_choice=-1;
    bool visible=false,can_help=false,can_back=false,changing_job=false;
    // The accept moment (dev_jobs_accept_card.hpp): whether the card stood down for this change, and the
    // logged phase (0 off, 1 page, 2 none).
    bool accept_declined=false;
    int accept_phase=0;
    // The game's left-edge pieces (portrait, HP card) at the 16:9 edge (dev_window_left_edge_hud): from two frames before
    // the question (answered Yes) finishes closing, so the first accept picture already has them there, until the JOBS
    // list returns. The Jobs card shown meanwhile draws its own portrait at that edge and never the game's 16:9 picture.
    bool closing_yes=false;
    // B (cancel) while the Change Jobs question is up or closing: no class change, wherever the cursor is (spare
    // build 67 jobsnoyes: B pressed on Yes at 21300 started the accept card for 21307-21313). The game's held buttons
    // (0x02125fe4; developer save states of jobsaccept and jobsnoyes: A = 1, B = 2 from 21301 to 21304 while the box
    // closes; the box itself closes the same way for both answers).
    bool cancelled=false;
    static constexpr uint32_t held_buttons=0x02125fe4;
    bool edge_left() const{return changing_job || closing_yes;}
    std::array<int,8> accept_change{}; // the change column shown on the previous frame
    // Hand-off dissolve (owner, Dec 12: "i think we shouldn't have much snapping ... or at least smoother
    // movement"): when the Jobs card hands over to the accept card, or back, the panels of the one fade into the other
    // over fade_frames pictures instead of switching in one. The roster layer (floor, units, plinths, portrait) is never
    // faded where both pictures show it: it lies on the same pixels in both cards, and the game starts sliding the roster
    // during the entry fade (jobsaccept 21311-21317), so a fading still copy would trail it (build 64: a ghost of the
    // units and the portrait on 21311-21314; build 66, units only marked: a faint crystal and portrait where they had
    // been). shown: the card drawn last (0 none, 1 Jobs card, 2 accept card).
    // mark: per pixel of the current picture, 0xff000000|pixel where it shows the roster layer (set while drawing).
    static constexpr int fade_frames=8;
    int shown=0,fade_left=0;
    Canvas fade_from;
    std::vector<uint32_t> mark,fade_mark;
    void begin(int card){
        if(card!=shown){
            fade_left=0;
            if(shown && card && canvas.size()==static_cast<size_t>(width)*height){
                fade_from=canvas;fade_mark=mark;fade_left=fade_frames;
            }
        }
        shown=card;
        mark.assign(static_cast<size_t>(width)*height,0u);
    }
    // Marks the pixels the last drawing step changed (against `before`) as the game's picture.
    void mark_changes(const Canvas& before){
        for(size_t i=0;i<canvas.size() && i<before.size() && i<mark.size();++i)
            if(canvas[i]!=before[i])mark[i]=0xff000000u|(canvas[i]&0xffffffu);
    }
    void dissolve(){
        // A mark stays only where nothing was drawn over it afterwards.
        for(size_t i=0;i<mark.size() && i<canvas.size();++i)
            if(mark[i] && (mark[i]&0xffffffu)!=(canvas[i]&0xffffffu))mark[i]=0;
        if(fade_left<=0 || fade_from.size()!=canvas.size())return;
        const uint32_t a=static_cast<uint32_t>(fade_left*256/(fade_frames+1)),b=256u-a;
        const bool marks=fade_mark.size()==canvas.size() && mark.size()==canvas.size();
        for(size_t i=0;i<canvas.size();++i){
            if(marks && fade_mark[i] && mark[i])continue; // the game's picture in both: the live one
            const uint32_t p=fade_from[i],q=canvas[i];
            canvas[i]=((((p>>16)&255u)*a+((q>>16)&255u)*b)>>8<<16)|((((p>>8)&255u)*a+((q>>8)&255u)*b)>>8<<8)|
                      (((p&255u)*a+(q&255u)*b)>>8);
        }
        --fade_left;
    }
    void log_accept(int phase){
        if(phase==accept_phase)return;
        accept_phase=phase;
        static const char* const names[]={"off","page","none"};
        std::fprintf(stderr,"DEV_JOBS_ACCEPT phase=%s\n",names[phase]);
    }
    // The class-change animation after Yes: the game's roster with the unit's page around it, as the game's
    // upper page shows it on that frame.
    void accept_frame(const uint32_t* upper,const uint32_t* wide,int stride,const Tracker& t,
                      const viewer_law::Assets& assets,const viewer_shop::IconMemory& icons){
        hits.pieces.clear();
        if(accept_declined){log_accept(2);shown=0;fade_left=0;return;}
        const auto sheet=accept::from_tracker(t,upper,&accept_change);
        accept_change=sheet.change;
        begin(2);
        if(!accept::draw(canvas,DrawData{&assets},sheet,upper,wide,stride,icons,&mark)){
            accept_declined=true;log_accept(2);shown=0;fade_left=0;return;
        }
        dissolve();
        visible=true;
        log_accept(1);
    }
    void update_list_job(int job){
        if(job!=list_job){list_pixels.clear();list_job=job;}
    }
    void reset(){shown=0;fade_left=0;log_accept(0);accept_declined=false;accept_change={};closing_yes=false;cancelled=false;visible=can_help=can_back=changing_job=false;prior_choice=-1;record=0;hits.pieces.clear();list_pixels.clear();face={};face_source=nullptr;backdrop.reset();}
    uint32_t key_at(int x,int y)const{
        if(!visible)return 0;
        if(can_help && help_button.contains(x,y))return DEV_BUTTON_Y;
        if(can_back && back_button.contains(x,y))return DEV_BUTTON_B;
        return 0;
    }
    void update(const uint32_t* upper,const uint32_t* lower,const uint32_t* wide,int stride,const Tracker& t,
                const viewer_law::Assets& assets,const viewer_shop::IconMemory& icons,const uint8_t* ram){
        const bool was_visible=visible;
        hits.pieces.clear();visible=can_help=can_back=false;closing_yes=false;
        if(!ram || !lower || !upper || !t.active || !t.unit_menu || !t.unit.ok || !t.unit.roster ||
           !assets.font.ok() || !assets.page_art.ok()){reset();return;}
        if(record!=t.unit.record){reset();record=t.unit.record;}
        if(!wide || stride<256){wide=lower;stride=256;}
        const auto& page=t.menu_state;
        if(t.step!=viewer_fitting_room::Step::change_job){
            if(was_visible && t.step==viewer_fitting_room::Step::choose_unit && !t.set_abilities && list_sliding(lower)){
                visible=true;return; // The retiring Jobs widget is still travelling off the parent; no old targets.
            }
            list_pixels.clear();changing_job=false;prior_choice=-1;face={};face_source=nullptr;log_accept(0);shown=0;fade_left=0;
            // Unit Menu's own task tab, before Change Jobs starts drawing over the roster.
            // The footer is a live controller resource, also checked in read_unit_menu.
            const viewer_shop::Ram r{ram};
            if(t.step==viewer_fitting_room::Step::choose_unit && !t.set_abilities && r.u32(0x021310a8)>=6){
                const auto footer=r.u32(0x02130fc8+5*4);
                if(footer%4==0 && r.ok(footer,0x80) && r.u32(footer)==0x020deb14 && r.u32(footer+0x7c)==0x23)
                    backdrop.capture(wide,stride);
            }
            return;
        }
        const auto modal=dialog(viewer_shop::Ram{ram});
        const bool focused=page.page==UnitMenuPage::jobs;
        const bool landed=list_landed(lower);
        update_list_job(t.unit.job);
        if(page.page==UnitMenuPage::job_confirmation)prior_choice=page.choice;
        if(modal.kind==Overlay::confirm){
            const viewer_shop::Ram r{ram};
            const uint32_t held=r.ok(held_buttons,2)?r.u16(held_buttons):0u;
            if(modal.ready && !held)cancelled=false;   // the question is up again, nothing answered yet
            if((held&2u) && !(held&1u))cancelled=true; // B: the question closes without a change
        }
        closing_yes=prior_choice==0 && !cancelled && modal.kind==Overlay::confirm && modal.closing_last;
        if((focused && landed) || (changing_job && list_sliding(lower))){changing_job=false;prior_choice=-1;cancelled=false;}
        if(prior_choice==0 && !cancelled && modal.kind==Overlay::none && !focused && !landed){
            if(!changing_job){accept_declined=false;accept_change={};}
            changing_job=true;
        }
        // After Yes: the game's whole class-change animation, with the unit's page around it (v0.4.3).
        if(changing_job){accept_frame(upper,wide,stride,t,assets,icons);return;}
        log_accept(0);
        // v0.4.3 B + rework: the accept card's scene and panels (band with the highlighted job's change column, emblem
        // with HP / MP, EQUIPMENT, ABILITIES, with the decorations) at the accept card's places, so the hand-off to it
        // and back only dissolves the JOBS list, the pills and the question. The game's portrait and HP card are part
        // of the scene. A page whose names cannot fit shows the game's own screen.
        const DrawData d{&assets};
        const auto sheet=accept::from_tracker(t,upper);
        if(!wide || stride<=256 || !accept::fits_all(d,sheet,upper)){shown=0;fade_left=0;return;}
        begin(1);
        visible=true;
        accept::scene(canvas,wide,stride,&mark);
        accept::panels(canvas,d,sheet,upper,icons);
        if(modal.kind!=Overlay::confirm){
            if(focused && landed){
                list(canvas,d,hits,lower,page,modal.kind==Overlay::none);
                if(modal.kind==Overlay::none){
                    list_pixels.resize(147*106);
                    for(int y=0;y<106;++y)std::copy_n(canvas.data()+(jobs_list.y-1+y)*width+jobs_list.x-1,147,list_pixels.data()+147*y);
                }
            }
            if(!list_pixels.empty() && (!landed || !focused)){
                for(int y=0;y<106;++y)std::copy_n(list_pixels.data()+147*y,147,canvas.data()+(jobs_list.y-1+y)*width+jobs_list.x-1);
            }
            if(focused && landed){
                help_pill(canvas,d,lower,modal.kind==Overlay::help);
                can_help=modal.kind==Overlay::none || modal.ready;
            }
        }
        // The "Proceed?" box covers the Back pill, so it is neither drawn nor tappable then (B on the pad still works).
        if(focused && landed && modal.kind!=Overlay::confirm){
            back_pill(canvas,d);
            can_back=modal.kind==Overlay::none || modal.ready;
        }
        if(modal.kind!=Overlay::none){
            auto area=viewer_item_cards::message_box(lower);
            if(area.w)draw_dialog(canvas,hits,lower,area,modal);
        }
        dissolve();
    }
};
}
