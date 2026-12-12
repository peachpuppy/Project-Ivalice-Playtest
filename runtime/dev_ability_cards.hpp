#pragma once
#include "dev_ability_list.hpp"
#include "dev_jobs_cards.hpp"

namespace viewer_ability_cards {
using viewer_shop_cards::Canvas;
using viewer_clan::DrawData;
using viewer_clan::Layout;
using viewer_layout::Rect;
using viewer_shop::px;
using viewer_jobs_cards::box;

// The caller identifies the active widget in game state. Its left edge and
// bottom edge must also have arrived before borrowing any moving glyphs.
inline bool landed(const uint32_t* lower,bool chooser){
    if(!lower)return false;
    int x=chooser?38:130,y=chooser?172:154;
    return px(lower,x,145)==0x0c1424 && px(lower,x+1,145)==0x1ce7e7 &&
           px(lower,245,y)==0x146d86 && px(lower,245,y+1)==0x0c1424;
}
inline bool row_ink(uint32_t v){return v!=0x1c969e && v!=0x2cefb6 && v!=0x0cc7b6;}
inline Rect trim_row(const uint32_t* src,Rect r){
    int left=r.x+r.w,right=r.x;
    for(int y=r.y;y<r.y+r.h;++y)for(int x=r.x;x<r.x+r.w;++x)if(row_ink(px(src,x,y))){
        left=std::min(left,x);right=std::max(right,x+1);
    }
    return {left,r.y,std::max(0,right-left),r.h};
}
constexpr Rect clear{188,190,100,16},slots_help{296,190,75,16};
constexpr Rect info{154,190,94,16},choices_help{252,190,61,16},back{317,190,54,16};
inline uint32_t key_at(int x,int y,bool chooser){
    if((chooser?choices_help:slots_help).contains(x,y))return DEV_BUTTON_Y;
    if(!chooser && clear.contains(x,y))return DEV_BUTTON_X;
    if(chooser && info.contains(x,y))return DEV_BUTTON_R;
    if(chooser && back.contains(x,y))return DEV_BUTTON_B;
    return 0;
}
inline void pill(Canvas& c,const uint32_t* lower,Rect dest,Rect glyph,int sample_x,int sample_y){
    // Sample the game's enabled/disabled gold on each line and transplant
    // its medallion and lettering without carrying over the cut screen edge.
    constexpr int inset[]={5,3,2,1,1,0,0,0,0,1,1,2,3,5};
    int text_x=dest.x+(dest.w-glyph.w)/2;
    for(int j=0;j<14;++j){
        uint32_t fill=px(lower,sample_x,sample_y+j);
        viewer_clan::band(c,dest.x+inset[j],dest.y+j,dest.w-2*inset[j],1,0x652c0c);
        viewer_clan::band(c,dest.x+inset[j]+1,dest.y+j,dest.w-2*inset[j]-2,1,fill);
        for(int i=0;i<glyph.w;++i){
            uint32_t v=px(lower,glyph.x+i,glyph.y+j);
            if(v!=fill)c[(dest.y+j)*viewer_clan::width+text_x+i]=v;
        }
    }
}
// Preserve every occupied column in the current learned list at native scale.
// Its large empty gutter can usually be narrowed to fit the Jobs-style card.
struct LearnedArea {int cut=0,skip=0;};
inline LearnedArea learned_area(const uint32_t* page){
    uint32_t bg=px(page,15,96);
    int start=15,longest=0,cut=15;
    for(int x=15;x<=255;++x){
        bool blank=x<255;
        for(int y=96;blank && y<192;++y)blank=px(page,x,y)==bg;
        if(blank)continue;
        int len=x-start;
        if(len>longest){longest=len;cut=start;}
        start=x+1;
    }
    // Keep at least four separating pixels when two text runs bound the gap.
    return {cut,std::min(30,std::max(0,longest-4))};
}
inline bool render(Canvas& c,Layout& hits,std::vector<uint32_t>& scratch,const uint32_t* upper,
                   const uint32_t* lower,const viewer_fitting_room::Tracker& t,
                   const viewer_law::Assets& assets,const viewer_jobs::UnitMenuState& page,bool input,
                   bool show_chooser_header=true){
    using Page=viewer_jobs::UnitMenuPage;
    bool chooser=page.page==Page::ability_choices;
    if((!chooser && page.page!=Page::ability_slots) || !upper || !landed(lower,chooser) ||
       c.size()!=viewer_clan::width*viewer_clan::height || !assets.font.ok())return false;
    // Ability Info puts equipment here. Opening and closing this subpage is
    // owned by the game; this card only borrows the complete Category screen.
    if(px(upper,13,96)!=0x08b2b2 || px(upper,15,96)!=0x1882cb)return false;
    const auto* list=viewer_ability_list::compose(upper,scratch);
    const auto gap=learned_area(list);
    const int available=240-gap.skip;
    const int card_x=std::min(151,371-available-10);
    const int left_end=card_x-4;
    const DrawData d{&assets};
    const int visible_rows=std::clamp(page.length-page.first,0,chooser?5:4);
    struct Row {Rect name,progress;int y=0;bool wraps=false;};
    std::array<Row,5> rows{};
    int bottom=chooser?45:29;
    for(int i=0;i<visible_rows;++i){
        int sy=(chooser?89:70)+16*i;
        auto& r=rows[i];
        r.name=trim_row(lower,chooser?Rect{42,sy,132,14}:Rect{133,sy,119,16});
        if(chooser)r.progress=trim_row(lower,{175,sy,67,14});
        r.wraps=r.progress.w && r.name.w+r.progress.w+5>left_end-17;
        // Some very long chooser labels need the complete native pane. Let the
        // caller retain native control in this case rather than cutting a name.
        if(r.name.w>left_end-17)return false;
        r.y=bottom;bottom+=16+(r.wraps?13:0);
    }
    box(c,4,8,left_end-4,std::max(99,bottom-5),0x123449,0x68c3ce,0x1c969e);
    viewer_fitting_cards::page_sprite(c,assets.page_art,viewer_shop::sprite_abilities_1,11,13);
    viewer_fitting_cards::page_sprite(c,assets.page_art,viewer_shop::sprite_abilities_2,43,13);
    if(chooser && show_chooser_header)viewer_shop_cards::ink(lower,c,{42,57,130,15},11,24,row_ink);
    for(int i=0;i<visible_rows;++i){
        const auto& r=rows[i];
        int rh=16+(r.wraps?13:0);
        if(page.row==page.first+i)viewer_clan::rounded(c,8,r.y,left_end-13,rh-1,4,0x2cefb6);
        viewer_shop_cards::ink(lower,c,r.name,11,r.y,row_ink);
        viewer_shop_cards::ink(lower,c,r.progress,left_end-6-r.progress.w,r.y+(r.wraps?13:0),row_ink);
        if(input){
            const int sx=chooser?50:137,sy=(chooser?88:70)+16*i,w=left_end-13;
            // Each screen pixel maps inside the native row, including its
            // enlarged right edge and an optional second line for a long name.
            for(int dy=0;dy<rh-1;dy+=15)for(int dx=0;dx<w;dx+=256-sx)
                hits.map({sx,sy,std::min(256-sx,w-dx),std::min(15,rh-1-dy)},8+dx,r.y+dy);
        }
    }
    if(chooser && page.length>5){
        // The native list exposes its scroll position even on the final page.
        int h=16*visible_rows,thumb=std::max(4,h*visible_rows/page.length);
        int offset=(h-thumb)*page.first/std::max(1,page.length-visible_rows);
        viewer_clan::band(c,left_end-5,45,2,h,0x003451);
        viewer_clan::band(c,left_end-5,45+offset,2,thumb,0x00d7df);
    }
    box(c,card_x,5,379-card_x,204,0x073455,0x55bfdb,0x004979);
    viewer_clan::rounded(c,card_x+4,9,371-card_x,24,2,0x003051);
    const std::string number=(t.unit.unit_number<10?"0":"")+std::to_string(t.unit.unit_number)+" "+t.name;
    const int nx=card_x+8;
    int job_x=std::max(nx+57,nx+4+viewer_shop_cards::advance(d,number));
    bool wrap=job_x+viewer_shop_cards::advance(d,t.job_name)>270;
    if(viewer_shop_cards::advance(d,number)<=111)viewer_jobs_cards::text(c,d,nx,wrap?6:9,number);
    else viewer_shop_cards::ink(upper,c,{0,0,118,13},nx,8,[](uint32_t v){return v==0x28b2e3 || v==0xcbe3db || v==0x182038;});
    viewer_jobs_cards::page_name(c,d,upper,{18,16,103,12},wrap?nx:job_x,wrap?18:9,272,t.job_name);
    viewer_jobs_cards::text(c,d,275,9,"Lv. "+std::to_string(t.unit.level),0xf3c773);
    viewer_jobs_cards::right(c,d,370,9,"EXP. "+std::to_string(t.unit.exp),0xf3c773);
    viewer_jobs_cards::meter(c,324,25,44,t.unit.exp,100,0xf3aa32);
    int x=card_x+4;
    box(c,x,37,375-x,33,0x00656d,0x53cecb,0x08b2b2);
    auto category_ink=[](uint32_t v){return v!=0x08b2b2;};
    viewer_shop_cards::ink(upper,c,{14,63,65,8},x+7,41,category_ink);
    viewer_shop_cards::ink(upper,c,{8,73,180,15},x+7,52,category_ink);
    viewer_shop_cards::ink(upper,c,{216,53,39,18},333,44,[](uint32_t v){
        return v!=0x00598a && v!=0x08b2b2 && v!=0x000830 && v!=0x38f3fb;
    });
    box(c,x,74,375-x,113,0x0c3469,0x549acf,0x1882cb);
    auto blue_ink=[](uint32_t v){return v!=0x1882cb;};
    viewer_shop_cards::ink(upper,c,{17,89,61,7},x+7,78,blue_ink);
    const int dx=x+6;
    viewer_shop_cards::ink(list,c,{15,96,gap.cut-15,96},dx,88,blue_ink);
    int next=gap.cut+gap.skip;
    viewer_shop_cards::ink(list,c,{next,96,255-next,96},dx+gap.cut-15,88,blue_ink);
    if(chooser){
        pill(c,lower,info,{2,177,71,14},84,177);
        pill(c,lower,choices_help,{166,177,37,14},250,177);
        // The original Back pill is taller than the two footer pills. Mask
        // just its medallion and arrow; copying the gold would leave a block
        // through the outline of the new pill.
        viewer_shop_cards::button_body(c,back.x,back.y,back.w);
        viewer_shop_cards::ink(lower,c,{229,3,23,14},back.x+(back.w-23)/2,back.y+1,[](uint32_t v){
            return v==0 || v==0xffffef || v==0x6d6d5d || v==0xaeae96 ||
                   v==0x7d2c14 || v==0xc75d24 || v==0xdf7d14 || v==0xbe6514;
        });
    }else{
        pill(c,lower,clear,{166,161,69,14},250,161);
        pill(c,lower,slots_help,{166,177,37,14},250,177);
    }
    return true;
}
}
