#pragma once
#include "dev_party_equipment_state.hpp"
#include "dev_jobs_cards.hpp"
#include "dev_item_cards.hpp"

namespace viewer_party_equipment {
using viewer_clan::DrawData;
using viewer_clan::Layout;
using viewer_fitting_room::Tracker;
using viewer_jobs_cards::box;
using viewer_layout::Rect;
using viewer_shop::px;
using viewer_shop_cards::Canvas;
using viewer_shop_cards::ink;

inline bool lettering(uint32_t p){return p==0xcfe7df || p==0x1c243c;}
inline void pixels(const uint32_t* source,Canvas& c,Rect r,int x,int y){
    ink(source,c,r,x,y,[](uint32_t){return true;});
}
// Expand touch targets using pieces of the original widget. Every touch still
// goes through the game's normal input path, including the shoulder pair.
inline void target(Layout& hits,Rect source,Rect dest){
    for(int y=0;y<dest.h;y+=source.h)for(int x=0;x<dest.w;x+=source.w)
        hits.map({source.x,source.y,std::min(source.w,dest.w-x),std::min(source.h,dest.h-y)},dest.x+x,dest.y+y);
}
inline void control(Canvas& c,Layout& hits,const uint32_t* lower,Rect glyphs,Rect dest,int key_width){
    viewer_shop_cards::button_body(c,dest.x,dest.y,dest.w);
    const int x=dest.x+(dest.w-glyphs.w)/2,y=dest.y+(16-glyphs.h)/2;
    ink(lower,c,glyphs,x,y,lettering);
    ink(lower,c,{glyphs.x,glyphs.y,key_width,glyphs.h},x,y,[](uint32_t p){
        return p==0 || p==0xffffef || p==0x6d6d5d || p==0xaeae96;
    });
    target(hits,glyphs,dest);
}

inline void status(Canvas& c,const DrawData& d,const Tracker& t,const uint32_t* upper){
    box(c,250,3,131,148,0x123851,0x74bfd2,0x064a75);
    viewer_clan::rounded(c,253,6,125,15,2,0x063451);
    std::string name=(t.unit.unit_number<10?"0":"")+std::to_string(t.unit.unit_number)+" "+t.name;
    // Some race/job names are wider than the single line in the proposal.
    // The upper screen already has complete compact identity lettering.
    const bool one_line=viewer_shop_cards::advance(d,name)+viewer_shop_cards::advance(d,t.job_name)<=113;
    if(one_line){
        viewer_jobs_cards::text(c,d,256,5,name);
        viewer_jobs_cards::right(c,d,376,5,t.job_name,0xcfe7df);
    }else{
        pixels(upper,c,{0,0,123,13},255,5);
        pixels(upper,c,{23,16,99,13},255,18);
    }
    const int offset=one_line?0:8;
    pixels(upper,c,{0,44,121,29},255,23+offset);
    viewer_fitting_cards::page_sprite(c,d.assets->page_art,viewer_shop::race_silhouette(t.unit.race),254,58+offset);
    constexpr int source_y[]={78,91,104,117,134,147,160,173};
    for(int i=0;i<8;++i){
        const int y=54+11*i+offset;
        ink(upper,c,{3,source_y[i],91,12},255,y,[](uint32_t p){
            return p==0x20b2cb || p==0x1079a2 || p==0x61fbfb || p==0x003059 ||
                   ((p>>16)>180 && ((p>>8)&255)>150 && (p&255)<90);
        });
        ink(upper,c,{97,source_y[i],26,12},351,y,[](uint32_t p){
            return p==0x081828 || p==0x28d3e3 || p==0xeb8271;
        });
    }
    // Native comparison arrows can be drawn across MVP. Its two remaining
    // edge colours distinguish the badge even under a signed change.
    int badge=0,covered=0;
    for(int y=176;y<184;++y)for(int x=98;x<124;++x){
        const auto p=px(upper,x,y);
        badge+=p==0x00a2aa || p==0x006992 || p==0x008aa2;
        covered+=p==0x081828 || p==0x28d3e3 || p==0xeb8271;
    }
    if(badge>=24){
        const int by=92+offset;
        if(!covered)pixels(upper,c,{98,176,26,8},254,by);
        else{
            viewer_clan::rounded(c,254,by-1,25,10,1,0x008aa2);
            viewer_jobs_cards::text(c,d,256,by-3,"MVP",0x00b5bd,0x005c78);
        }
    }
}
inline void gear_heading(Canvas& c,const DrawData& d,int x,int y){
    viewer_fitting_cards::page_sprite(c,d.assets->page_art,viewer_shop::sprite_equipment_1,x,y);
    viewer_fitting_cards::page_sprite(c,d.assets->page_art,viewer_shop::sprite_equipment_2,x+32,y);
}
// The game's own lower-left block - field, units, cursor, portrait, name/HP
// card - keeps the framing the DS gives it: everything left of the native
// Equipment panel (DS x 130) at its DS column, so the name card's "Lv." starts
// two pixels in as on the DS, and the screen's bottom row ends under the
// ABILITIES strip. Nothing is cut by a rectangle of our own; the portrait's
// left edge is the DS edge. The panel's title diamond reaches left to DS x 123
// (rows 38-54, main-PC build 22 frame 2500): stop there on those rows so no
// half diamond is left beside the card.
constexpr int block_dx=0,block_dy=-31,block_right=126,diamond_x=122,diamond_top=34,diamond_bottom=58;
inline void lower_block(Canvas& c,const uint32_t* frame,int stride){
    const int left=(stride-256)/2;
    for(int y=0;y<192;++y){
        const int cy=y+block_dy;
        if(cy<0 || cy>=viewer_clan::height)continue;
        const int right=left+(y>=diamond_top && y<=diamond_bottom?diamond_x:block_right);
        for(int x=0;x<right;++x){
            const auto p=frame[y*stride+x]&0xffffffu;
            // The same floor scanline repeats every 32 pixels. Compare at
            // its actual phase so the outlines between diamonds disappear
            // together with the two flat colours.
            if(p==(frame[y*stride+x%32]&0xffffffu))continue;
            const int cx=x-left+block_dx;
            if(cx>=0)c[cy*viewer_clan::width+cx]=p;
        }
    }
}
inline void slots(Canvas& c,Layout& hits,const DrawData& d,const State& s,const uint32_t* lower,
                  const viewer_jobs_portrait::Portrait&,const uint32_t* wide,int stride){
    if(wide && stride>=256)lower_block(c,wide,stride);
    else lower_block(c,lower,256);
    box(c,129,4,118,117,0x103850,0x76a5f4,0x3973c9);
    gear_heading(c,d,135,10);
    for(int i=0;i<6;++i){
        const int sy=i<5?53+i*16:135,dy=i<5?21+i*16:101,h=i<5?16:14;
        if(i==s.row)viewer_clan::rounded(c,133,dy,109,h,3,0x31ace0);
        for(int j=0;j<h;++j){
            const auto bg=px(lower,240,sy+j);
            ink(lower,c,{133,sy+j,107,1},135,dy+j,[bg](uint32_t p){return p!=bg && p!=0x28a2db && p!=0x30aae3;});
        }
        target(hits,{135,sy,105,h},{133,dy,109,h});
    }
    // X is absent on empty slots and Optimize. Read the current control
    // instead of drawing an available-looking Remove command on every row.
    bool remove=false;
    for(int y=162;y<174;++y)for(int x=171;x<247;++x)remove|=px(lower,x,y)==0xcfe7df;
    if(remove)control(c,hits,lower,{155,161,96,14},{137,123,110,16},13);
    control(c,hits,lower,{165,177,36,13},{184,142,63,16},13);
}
inline void inventory_header(Canvas& c,Layout& hits,const uint32_t* lower,bool wide_header){
    const int left=wide_header?64:5,top=wide_header?4:2;
    box(c,wide_header?2:3,wide_header?1:0,wide_header?380:244,wide_header?25:24,0x112f42,0x739092,0x395c6c);
    const int split=wide_header?256:119;
    pixels(lower,c,{0,4,split,16},left,top+4);
    if(!wide_header)pixels(lower,c,{135,4,121,16},124,top+4);
    // The selected category rises above the DS title bar. Its first rows
    // share the scanline with the room and the old top rule. Subtract that
    // backing using the empty part of the very same row.
    for(const int y:{0,1,2,3,20}){
        std::array<uint32_t,32> backing{};
        for(int i=0;i<32;++i)backing[i]=px(lower,64+i,y);
        for(int x=0;x<256;++x){
            if(!wide_header && x>=split && x<135)continue;
            const auto colour=px(lower,x,y);
            if(std::find(backing.begin(),backing.end(),colour)==backing.end())
                c[(top+y)*viewer_clan::width+left+x-(!wide_header && x>=135?16:0)]=colour;
        }
    }
    hits.map({0,0,split,21},left,top);
    if(!wide_header)hits.map({135,0,121,21},124,top);
}
inline bool inventory(Canvas& c,Layout& hits,const State& s,const uint32_t* lower){
    const int count=std::min(4,s.length-s.first);
    if(count<=0 || s.row<s.first || s.row>=s.first+count)return false;
    inventory_header(c,hits,lower,false);
    const int details_y=std::max(80,42+16*count);
    box(c,3,24,244,details_y-27,0x15384e,0x759cea,0x3861ba);
    for(int i=-1;i<count;++i){
        const int sy=i<0?24:38+18*i,dy=i<0?27:39+16*i,h=i<0?11:16;
        pixels(lower,c,{17,sy,128,h},6,dy);
        for(int y=0;y<h;++y)viewer_clan::band(c,134,dy+y,20,1,px(lower,140,sy+y));
        pixels(lower,c,{145,sy,90,h},154,dy);
        if(i>=0)target(hits,{19,sy,206,h},{6,dy,225,h});
    }
    if(s.length>4){
        // The native scrollbar advances with the first visible row; retain
        // its thumb, arrows and native touch points.
        for(int y=0;y<count*16;++y){
            const int sy=37+y*72/(count*16);
            pixels(lower,c,{228,sy,11,1},234,39+y);
            hits.map({228,sy,11,1},234,39+y);
        }
    }
    box(c,3,details_y,244,151-details_y,0x173543,0x77a2a2,0x385c6b);
    // Repack complete native lines, including effects and item flavor text.
    // The longest stock description with four rows still fits; the owning
    // view can fall back if a future page exceeds this card.
    std::array<bool,62> used{};
    for(int j=0;j<61;++j)for(int x=4;x<=250;++x)used[j]|=lettering(px(lower,x,113+j));
    int dest=details_y+2;
    for(int j=0;j<61;){
        if(!used[j]){++j;continue;}
        int end=j+1;while(end<61 && used[end])++end;
        if(dest+end-j>150)return false;
        ink(lower,c,{4,113+j,242,end-j},5,dest,lettering);
        // A line touching the right edge must retain its last punctuation.
        for(int yy=j;yy<end;++yy)for(int x=246;x<=250;++x)if(lettering(px(lower,x,113+yy)))return false;
        dest+=end-j+1;j=end;
    }
    control(c,hits,lower,{0,177,78,13},{3,199,94,16},34);
    viewer_shop_cards::back(lower,c,hits,341,198);
    return true;
}

inline void item_details(Canvas& c,const DrawData& d,const Tracker& t,const uint32_t* upper,
                         bool slot,int count,const State& s){
    const int y=slot?161:154;
    if(!count && slot){
        // The DS top screen always shows the ABILITIES panel here, empty or
        // not; it also covers the bottom edge of the game's lower block.
        box(c,3,y,377,50,0x07576b,0x62cfcc,0x08b2b2);
        viewer_fitting_cards::page_sprite(c,d.assets->page_art,viewer_shop::sprite_abilities_1,10,y+3);
        viewer_fitting_cards::page_sprite(c,d.assets->page_art,viewer_shop::sprite_abilities_2,42,y+3);
    }
    if(count){
        box(c,3,y,count==1 && !slot?184:377,slot?50:43,0x07576b,0x62cfcc,0x08b2b2);
        viewer_fitting_cards::page_sprite(c,d.assets->page_art,viewer_shop::sprite_abilities_1,10,y+3);
        viewer_fitting_cards::page_sprite(c,d.assets->page_art,viewer_shop::sprite_abilities_2,42,y+3);
        for(int i=0;i<count;++i){
            const int x=10+i*(count==2?187:124);
            if(i)viewer_clan::band(c,x-5,y+12,1,28,0x148b9c);
            // Copy the same complete row for mastered and unmastered skills.
            // This keeps the game's exact AP meter, digits or MASTER stamp,
            // A/R/P art, any job badge, and its full spelling together.
            ink(upper,c,{137,88+i*32,114,31},x,y+10,[](uint32_t p){
                return p!=0x08b2b2 && p!=0x2092aa && p!=0x18eba2;
            });
        }
    }
    if(!slot && count>=2 && s.slot>=0 && s.slot<5){
        // A full-width strip leaves no room for the equipment box; keep its
        // "was" reminder in the strip's empty header row instead.
        const auto& was=t.equipment[s.slot];
        if(was.ok && t.shown.id!=was.id && was.name[0]){
            const auto label=std::string("was ")+was.name;
            viewer_jobs_cards::text(c,d,374-viewer_shop_cards::advance(d,label),y+1,label,0x87b9bf,0x1a4055);
        }
    }
    if(!slot && count<=1){
        const int x=count?191:3;
        box(c,x,y,381-x,43,0x15384e,0x759cea,0x3672d3);
        gear_heading(c,d,x+8,y+3);
        ink(upper,c,{139,56,115,17},x+8,y+14,[](uint32_t p){return p!=0x3071db && p!=0x1859ba;});
        if(s.slot>=0 && s.slot<5){
            const auto& was=t.equipment[s.slot];
            if(was.ok && t.shown.id!=was.id && was.name[0]){
                const auto label=std::string("was ")+was.name;
                viewer_jobs_cards::text(c,d,x+8,y+28,label,0x87b9bf,0x1a4055);
            }
        }
    }
}

// Help (Y) on the slots page, in the Jobs card's Help style: the game's own box colours and its lettering at
// the original size (complete lines, as the inventory page repacks its description), in a box at the bottom
// left over the ABILITIES strip, so the slot list, every stat and the Remove/Help controls stay visible. A long
// Help grows the box upward over the units (owner, Dec 11: "temporary covering of units can work").
// The game's box covers DS rows 4-76 (252x72 at 2,4 plus its shadow), hiding slot rows 0-1 and the top of the
// units block; the view rebuilds those rows from the last clean frame of the same unit (help_patch).
constexpr int help_cover=78;
inline Rect slot_marker(int row){return {133,(row<5?53+16*row:135)+2,10,10};}
// Only the slot cursor can move while Help is up (main-PC RAM: the slot list keeps input). Rows 0-1 take
// their marker from the clean frame: its cursor (orange dot) on the current row, a square elsewhere.
inline void help_patch(std::vector<uint32_t>& out,const uint32_t* lower,const std::vector<uint32_t>& clean,
                       int clean_row,int row){
    out.assign(lower,lower+256*192);
    std::copy_n(clean.data(),256*help_cover,out.data());
    if(clean_row<0 || clean_row>5)return;
    const int square=clean_row==0?1:0;
    for(int i=0;i<2;++i){
        const auto to=slot_marker(i),from=slot_marker(i==row?clean_row:square);
        for(int y=0;y<to.h;++y)std::copy_n(clean.data()+(from.y+y)*256+from.x,to.w,out.data()+(to.y+y)*256+to.x);
    }
}
constexpr Rect help_key{165,177,36,13};
inline bool help_box(Canvas& c,Layout& hits,const DrawData& d,const uint32_t* lower){
    const auto area=viewer_item_cards::message_box(lower);
    if(!area.w || area.x>4 || area.y>8 || area.w<240 || !viewer_item_cards::message_text(lower,area))return false;
    const int top=area.y+1,rows=std::min(area.h-2,72);
    std::array<bool,72> used{};
    for(int j=0;j<rows;++j)for(int x=area.x+2;x<area.x+area.w-2;++x)
        used[j]=used[j] || viewer_jobs_cards::dialog_ink(px(lower,x,top+j));
    std::vector<std::pair<int,int>> lines;
    int text=0;
    for(int j=0;j<rows;){
        if(!used[j]){++j;continue;}
        int end=j+1;while(end<rows && used[end])++end;
        // The copy keeps DS x 8-247; a line reaching beyond would lose letters.
        for(int y=j;y<end;++y)for(int x=area.x+2;x<area.x+area.w-2;++x)
            if((x<8 || x>247) && viewer_jobs_cards::dialog_ink(px(lower,x,top+y)))return false;
        lines.push_back({j,end});text+=end-j+1;j=end;
    }
    if(lines.empty())return false;
    const int h=std::max(50,text+7),y=211-h;
    box(c,3,y,244,h,0x123449,0x75dfd7,0x247d86);
    int dest=y+5;  // top-aligned like the game's own box (text from row 11 in a box from row 4)
    for(const auto& [a,b]:lines){
        ink(lower,c,{8,top+a,240,b-a},5,dest,viewer_jobs_cards::dialog_ink);
        dest+=b-a+1;
    }
    // Rows 0-1 lie under the game's box on the DS: a tap there would land on the Help box, not the slot.
    std::erase_if(hits.pieces,[](const viewer_clan::Piece& p){return p.source.y<help_cover && p.source.x>=129;});
    // A tap on the box closes Help, like Y (the game's own Y Help control).
    target(hits,help_key,{3,y,244,h});
    if(y>=158){
        constexpr Rect pill{171,142,76,16};
        viewer_shop_cards::button_body(c,pill.x,pill.y,pill.w);
        const char* label="Close Help";
        const int x=pill.x+(pill.w-16-viewer_shop_cards::advance(d,label))/2;
        ink(lower,c,{166,177,12,13},x,pill.y+1,[](uint32_t v){
            return v==0 || v==0x6d6d5d || v==0xaeae96 || v==0xffffef;
        });
        viewer_clan::label(c,d,x+16,pill.y,label,0xe7a634,0xcf8e3c,0x382818);
        target(hits,help_key,pill);
    }
    return true;
}
inline bool draw(Canvas& c,Layout& hits,const State& s,const Tracker& t,const viewer_law::Assets& assets,
                 const viewer_shop::IconMemory&,const viewer_jobs::RosterBackdrop&,
                 const uint32_t* upper,const uint32_t* lower,const uint32_t* wide,int stride,const uint8_t*,
                 const viewer_jobs_portrait::Portrait* face=nullptr,const uint32_t* help_screen=nullptr){
    hits.pieces.clear();
    if(!s.interactive || !upper || !lower || !assets.font.ok() || !assets.page_art.ok() ||
       !t.unit.ok || !t.name[0] || !t.job_name[0])return false;
    const bool slot=s.page==Page::slots;
    const int count=t.shown.ok?t.shown.ability_count:0;
    if(count<0 || count>3)return false;
    if(slot && !face)face=assets.jobs_portraits.match(lower);
    if(slot && !face && wide && stride>=256)face=assets.jobs_portraits.match(wide,stride);
    if(slot && !face)return false;
    viewer_jobs::draw_backdrop(c,wide,stride);
    const DrawData d{&assets};
    status(c,d,t,upper);
    if(slot)slots(c,hits,d,s,lower,*face,wide,stride);
    else if(s.page!=Page::inventory || !inventory(c,hits,s,lower)){hits.pieces.clear();return false;}
    item_details(c,d,t,upper,slot,count,s);
    if(slot && s.help==Help::open && (!help_screen || !help_box(c,hits,d,help_screen))){hits.pieces.clear();return false;}
    return true;
}
// The Optimize question over the held slots card. The game halves everything
// behind its box; do the same to the card, then copy the box itself at its DS
// place (spare build 23 frame 3020: outline x 16-238 + shadow 239, y 17-86 +
// shadow 87 inside the window's 15,16 226x72). Pixels matching the window's
// outer ring on the same row are the background showing at the rounded
// corners. The box is copied only once its outline is complete (it is drawn
// a few frames after the window opens).
inline void dim(Canvas& c){for(auto& p:c)p=(p>>1)&0x7f7f7fu;}
inline bool question_box(Canvas& c,Layout& hits,const uint32_t* lower,const State& s){
    hits.pieces.clear();
    const int x=s.box_x,y=s.box_y,w=s.box_w,h=s.box_h;
    if(!lower || w<64 || h<32 || x<0 || y<0 || x+w>256 || y+h>192)return false;
    auto at=[&](int px,int py){return lower[py*256+px]&0xffffffu;};
    for(int py=y+3;py<y+h-4;++py)if(at(x+1,py) || at(x+w-3,py))return false;
    for(int px=x+3;px<x+w-5;++px)if(at(px,y+1) || at(px,y+h-2))return false;
    for(int py=y+1;py<y+h;++py){
        const auto left=at(x,py),right=at(x+w-1,py);
        for(int px=x+1;px<x+w-1;++px){
            const auto p=at(px,py);
            if(p!=left && p!=right)c[py*viewer_clan::width+px]=p;
        }
    }
    hits.map({x+1,y+1,w-2,h-2},x+1,y+1);
    return true;
}
#include "dev_party_equipment_jobs.hpp"
} // namespace viewer_party_equipment
