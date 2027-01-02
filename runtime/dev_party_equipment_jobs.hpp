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
struct Line {Rect src{};int x=0,y=0,over=0,rise=0;};
// The first row inside the text box. French and Spanish open the box lower than English: over its border there is still
// the floor of the room.
inline int first_text_row(const uint32_t* lower) {
    constexpr int english_row = 114, lowest_border = 118;
    constexpr uint32_t border = 0x140c0c;
    for (int y = english_row; y <= lowest_border; ++y) {
        if (px(lower, 60, y) == border && px(lower, 200, y) == border) {
            return y + 1;
        }
    }
    return english_row;
}
// How far the foot of the letters lies under the top of a line. An accent makes a line begin higher and a tail makes it
// end lower. The foot is the last row with many strokes.
inline int rise_of(const uint32_t* lower, Rect line) {
    const auto is_stroke = [](uint32_t pixel) { return note_ink(pixel) && pixel != 0x1c243c; };
    std::vector<int> strokes(static_cast<size_t>(line.h));
    for (int row = 0; row < line.h; ++row) {
        for (int x = line.x; x < line.x + line.w; ++x) {
            strokes[static_cast<size_t>(row)] += is_stroke(px(lower, x, line.y + row));
        }
    }
    const int most = line.h ? *std::max_element(strokes.begin(), strokes.end()) : 0;
    int foot = line.h - 1;
    while (foot > 0 && 2 * strokes[static_cast<size_t>(foot)] < most) {
        --foot;
    }
    return foot;
}
// Puts the lines into the box under the table, `gap` rows apart. Only the DS's soft wraps are joined again; the kind of
// item, its effect and its description stay paragraphs. Every letter keeps its size. False if there is no room.
inline bool place_lines(std::array<Line, 5>& lines, int count, int gap) {
    constexpr int first_row = 154, end_row = 196, left = 8, ds_left = 4, last_column = 378;
    constexpr int widest_wrap_gap = 3, between_words = 3;
    int row_top = first_row, row_end = first_row, first_in_row = 0;
    for (int i = 0; i < count; ++i) {
        Line& line = lines[static_cast<size_t>(i)];
        line.x = left + std::max(0, line.src.x - ds_left);
        line.over = over_centre(line.src);
        if (i > 0) {
            const Line& last = lines[static_cast<size_t>(i - 1)];
            const int after = last.x + last.src.w + between_words, over = last.over + line.over;
            // The first line is the kind of item. In French a tail in it and an accent under it come as close as a wrap.
            const bool is_joined = i > 1 && line.src.y - (last.src.y + last.src.h) <= widest_wrap_gap &&
                                   after + line.src.w <= last_column - 1 + over;
            if (is_joined) {
                line.x = after;
                line.over = over;
            } else {
                first_in_row = i;
                row_top = row_end + gap;
            }
        }
        // The feet of all letters in a row stand on one line.
        int rise = 0;
        for (int k = first_in_row; k <= i; ++k) {
            rise = std::max(rise, lines[static_cast<size_t>(k)].rise);
        }
        for (int k = first_in_row; k <= i; ++k) {
            Line& part = lines[static_cast<size_t>(k)];
            part.y = row_top + rise - part.rise;
            row_end = std::max(row_end, part.y + part.src.h);
        }
        if (line.x + line.src.w > last_column + line.over || row_end > end_row) {
            return false;
        }
    }
    return true;
}
inline bool notes(const uint32_t* lower,std::array<Line,5>& lines,int& n){
    bool previous=false;
    for(int y=first_text_row(lower);y<174;++y){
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
    for (int i = 0; i < n; ++i) {
        Line& line = lines[static_cast<size_t>(i)];
        line.src = bounds(lower, line.src, note_ink);
        line.rise = rise_of(lower, line.src);
    }
    // Lines with accents on capital letters (French) are higher. Closer together, only their outlines touch.
    for (const int gap : {1, 0, -1}) {
        if (place_lines(lines, n, gap)) {
            return true;
        }
    }
    return false;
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
    namespace table = viewer_jobs_table;
    for (int row = 0; row < table::rows; ++row) {
        const int from_y = table::ds::first_row_y + row * table::ds::row_step;
        const int to_y = 28 + row * table::row_height;
        pixels(upper, c, {0, from_y, 256, table::row_height}, 123, to_y);
        // An accent stands on the last lines of the row above: only its strokes come along.
        table::copy_ink(c, upper, {0, from_y - table::accent_rows, 256, table::accent_rows}, 123,
                        to_y - table::accent_rows, [](uint32_t pixel) {
                            const bool is_letter = pixel == table::ds::job || pixel == table::ds::marked_job;
                            return is_letter ? static_cast<int>(pixel) : -1;
                        });
    }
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
