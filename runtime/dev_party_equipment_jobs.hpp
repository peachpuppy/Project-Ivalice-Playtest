#pragma once
// Included inside viewer_party_equipment, after the inventory and control helpers.
namespace eligibility {
inline bool item_ink(uint32_t p){
    switch(p){
    case 0x3c65ba:case 0x3861ba:case 0x3865ba:case 0x3c69be:
    case 0x3caee7:case 0x347def:case 0x0c1c86:case 0x0c1c7d:case 0x006dae:return false;
    }
    // The panel is see-through and shaded a little from row to row; its exact blue depends on what lies behind it.
    const int r=p>>16,g=(p>>8)&255,b=p&255;
    return !(r>=0x30 && r<=0x41 && g>=0x59 && g<=0x6a && b>=0xb4 && b<=0xc7);
}
// The name is told by its own letters: white, grey when this unit cannot equip the item, orange.
inline bool name_ink(uint32_t p){
    return lettering(p) || p==0x65716d || p==0x0c101c || p==0xcf7900 || p==0x1c1400;
}
inline bool count_ink(uint32_t p){
    // The darker pair belongs to an item the current job cannot equip.
    return p==0x001c2c || p==0xcff7f7 || p==0x000c14 || p==0x657979;
}
inline bool caption_ink(uint32_t p){return p==0x45c7df;}
inline bool note_ink(uint32_t p){return lettering(p) || p==0xffffef || p==0x61fbfb;}
template<class Predicate>
inline Rect bounds(const uint32_t* screen,Rect src,Predicate keep){
    int left=src.x+src.w,right=src.x-1,top=src.y+src.h,bottom=src.y-1;
    for(int y=src.y;y<src.y+src.h;++y)for(int x=src.x;x<src.x+src.w;++x){
        if(!keep(px(screen,x,y)))continue;
        left=std::min(left,x);right=std::max(right,x);top=std::min(top,y);bottom=std::max(bottom,y);
    }
    return right>=left?Rect{left,top,right-left+1,bottom-top+1}:Rect{};
}
// 1 when a piece holds DS column 128, which the old 16:9 picture left out (dev_wide_clip.hpp): it is one
// column wider than when these widths were set, and may use that column.
inline int over_centre(Rect r){return r.x<=128 && r.x+r.w>128;}
struct Line {Rect src{};int x=0,y=0,over=0;};
inline bool notes(const uint32_t* lower,std::array<Line,5>& lines,int& n){
    bool previous=false;
    for(int y=114;y<174;++y){
        bool used=false;
        for(int x=4;x<=251;++x){
            const auto p=px(lower,x,y);
            if(note_ink(p)){used=true;continue;}
            if(y==173 && x>=231 && p==0x652c0c)continue; // Back pill's upper rim.
            const unsigned r=p>>16,g=(p>>8)&255,b=p&255;
            // Stock description ink is drawn on a translucent slate panel.
            // A different graphic or tinted effect needs the intact native pair.
            if(r>90 || g<45 || g>125 || b<60 || b>145)return false;
        }
        if(used){
            if(!previous){
                if(n==static_cast<int>(lines.size()))return false;
                lines[n++].src={4,y,248,0};
            }
            ++lines[n-1].src.h;
        }
        previous=used;
    }
    if(!n)return false;
    int end=154;
    for(int i=0;i<n;++i){
        auto& line=lines[i];line.src=bounds(lower,line.src,note_ink);line.over=over_centre(line.src);
        line.x=8+std::max(0,line.src.x-4);line.y=end;
        if(i){
            const auto& last=lines[i-1];
            const int gap=line.src.y-(last.src.y+last.src.h);
            const int after=last.x+last.src.w+3;
            // Only rejoin native soft wraps, preserving the separate weapon
            // type, effect and flavor paragraphs. All glyphs stay at 1x.
            if(gap<=3 && after+line.src.w<=377+last.over+line.over){line.x=after;line.y=last.y;line.over+=last.over;}
        }
        end=std::max(end,line.y+line.src.h+1);
        if(line.x+line.src.w>378+line.over || end>197)return false;
    }
    return true;
}
// DS columns 18-45 hold the row's mark and the item's icon, its name follows from column 46.
constexpr int name_x=46;
struct Row {Rect icon{},name{},equipped{},held{};};

// The narrow card seams stay opaque. Only the button strip shows the
// roster floor, with its original phase and shading but no sprite fragments.
inline void footer(Canvas& c,const uint32_t* wide,int stride){
    if(stride<=256 || !viewer_jobs::roster_floor(wide,stride))return;
    const auto floor=viewer_jobs::floor_of(wide,stride);
    for(int y=199;y<viewer_clan::height;++y){
        const int row=y-viewer_jobs::roster_y;
        const auto light=floor.row_light[row],dark=floor.row_dark[row];
        if(light==0xff000000u || dark==0xff000000u)continue;
        for(int x=0;x<viewer_clan::width;++x)
            c[y*viewer_clan::width+x]=floor.at(x,row)?light:dark;
    }
}
}

inline bool draw_jobs(Canvas& c,Layout& hits,const State& s,const uint32_t* upper,const uint32_t* lower,
                      const uint32_t* wide,int stride){
    using namespace eligibility;
    if(!upper || !lower || !s.interactive || s.page!=Page::inventory || s.first<0 ||
       s.length<=s.first || s.row<s.first || s.row>=s.length ||
       viewer_item_cards::job_palette(upper).light<246)return false;
    const int count=std::min(4,s.length-s.first);
    if(s.row-s.first>=count)return false;
    const bool scroll=s.length>4,compact=count>2;
    const int right=scroll?104:116;
    const auto item=bounds(lower,{24,23,61,13},caption_ink);
    const auto eq=bounds(lower,{144,23,52,13},caption_ink);
    const auto held=bounds(lower,{196,23,35,13},caption_ink);
    if(!item.w || !eq.w || !held.w)return false;
    std::array<Row,4> rows{};
    for(int i=0;i<count;++i){
        const int sy=38+18*i;
        auto& r=rows[i];
        r.icon=bounds(lower,{18,sy,name_x-18,16},item_ink);
        r.name=bounds(lower,{name_x,sy,145-name_x,16},name_ink);
        r.equipped=bounds(lower,{146,sy,50,16},count_ink);
        r.held=bounds(lower,{196,sy,32,16},count_ink);
        if(!r.icon.w || !r.name.w || !r.equipped.w || !r.held.w ||
           r.name.x+r.name.w-r.icon.x>right-6+over_centre(r.name))return false;
        if(compact && (eq.w+r.equipped.w+held.w+r.held.w+8>right-6 ||
           std::max({eq.h,held.h,r.equipped.h,r.held.h})>12))return false;
    }
    std::array<Line,5> lines{};int n=0;
    if(!notes(lower,lines,n))return false;

    c.assign(viewer_clan::width*viewer_clan::height,0x1e3546);hits.pieces.clear();
    footer(c,wide,stride);
    inventory_header(c,hits,lower,true);
    box(c,2,26,117,125,0x0b2437,0x6fa2ab,0x3660aa);
    box(c,121,26,261,125,0x0b2437,0x6fa2ab,0x17435b);
    ink(lower,c,item,12,30,caption_ink);
    for(int i=0;i<count;++i){
        const auto& r=rows[i];const int y=compact?40+27*i:43+44*i;
        if(s.first+i==s.row)viewer_clan::rounded(c,5,y-1,right-5,compact?26:42,3,0x2ba4c3);
        const int sy=38+18*i;
        ink(lower,c,r.icon,6,y+r.icon.y-sy,item_ink);
        ink(lower,c,r.name,6+r.name.x-r.icon.x,y+r.name.y-sy,name_ink);
        if(compact){
            const int mid=y+20,eq_end=6+eq.w+2+r.equipped.w;
            ink(lower,c,eq,6,mid-eq.h/2,caption_ink);
            ink(lower,c,r.equipped,6+eq.w+2,mid-r.equipped.h/2,count_ink);
            const int hcol=std::max(eq_end+3,right-held.w-r.held.w-2);
            ink(lower,c,held,hcol,mid-held.h/2,caption_ink);
            ink(lower,c,r.held,hcol+held.w+2,mid-r.held.h/2,count_ink);
        }else{
            ink(lower,c,eq,13,y+17,caption_ink);ink(lower,c,held,74,y+17,caption_ink);
            ink(lower,c,r.equipped,13+(eq.w-r.equipped.w)/2,y+28,count_ink);
            ink(lower,c,r.held,74+(held.w-r.held.w)/2,y+28,count_ink);
        }
        target(hits,{19,sy,206,16},{6,y,right-6,compact?26:42});
    }
    if(scroll){
        pixels(lower,c,{229,37,11,72},105,46);
        hits.map({229,37,11,72},105,46);
    }
    for(int row=0;row<14;++row)pixels(upper,c,{0,6+12*row,256,8},123,28+8*row);
    // The legend gets its own band below the grid's last row (canvas 132-139).
    // Its lettering occupies original rows 179-184; rows 177-186 keep the
    // original dark band around it inside the panel border.
    pixels(upper,c,{0,177,256,10},123,140);
    box(c,2,152,380,45,0x0b2437,0x6fa2ab,0x385c6b);
    for(int i=0;i<n;++i)ink(lower,c,lines[i].src,lines[i].x,lines[i].y,note_ink);
    item_info_control(c,hits,lower);
    viewer_shop_cards::back(lower,c,hits,341,198);
    return true;
}
