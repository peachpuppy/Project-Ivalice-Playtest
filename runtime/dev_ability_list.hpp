#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace viewer_ability_list {
constexpr int pitch=256, height=192, top=96, line=12;
struct Run {
    int x=0,y=0,w=0;
};
// Each cell is 24 rows high: a name and, below it, its bar or mark. The accent of a French or Spanish capital ("Étourdir")
// begins in the last row of the cell above it, where nothing of that cell's own bar or mark touches it. For the first two
// names that is the row above the list, where the page's heading ends; the heading has another colour than the letters.
inline bool is_accent_of_next_name(const uint32_t* screen,int x,int y,uint32_t background){
    const bool is_last_row_of_cell = y>=top-1 && (y-top+2*line)%(2*line)==2*line-1;
    if(!is_last_row_of_cell || y+1>=height)return false;
    const auto has_ink=[&](int column,int row){return (screen[row*pitch+column]&0xffffffu)!=background;};
    const auto has_ink_near=[&](int row){return has_ink(x-1,row) || has_ink(x,row) || has_ink(x+1,row);};
    const auto is_same_colour=[&](int column){return ((screen[(y+1)*pitch+column]^screen[y*pitch+x])&0xffffffu)==0;};
    const bool goes_on_below = is_same_colour(x-1) || is_same_colour(x) || is_same_colour(x+1);
    const bool stands_free_above = y<top || !has_ink_near(y-1); // over the first two names stand the heading's letters
    return has_ink(x,y) && stands_free_above && goes_on_below;
}
inline Run extent(const uint32_t* screen,int left,int right,int y,uint32_t background){
    int first=right,last=left-1;
    for(int dy=0;dy<line;++dy){
        for(int x=left;x<right;++x){
            if((screen[(y+dy)*pitch+x]&0xffffffu)==background)continue;
            if(is_accent_of_next_name(screen,x,y+dy,background))continue;
            first=std::min(first,x);last=std::max(last,x);
        }
    }
    return {first,y,std::max(0,last-first+1)};
}
// The caller has already identified the slot list or its chooser from game state.
// Only rearrange complete grid rows on the current upper screen. Paging, learned
// names, AP bars and mastery symbols all remain the original game's responsibility.
inline const uint32_t* compose(const uint32_t* screen,std::vector<uint32_t>& out){
    if(!screen)return screen;
    struct Entry {Run name,progress;};
    std::array<Entry,8> entries{};
    int count=0;
    bool touching=false;
    const uint32_t background=screen[top*pitch+15]&0xffffffu;
    const uint32_t edge=screen[top*pitch+14]&0xffffffu;
    const uint32_t surround=screen[top*pitch+13]&0xffffffu;
    const auto r=background>>16,g=(background>>8)&255u,b=background&255u;
    if(!(r<g && g<b) || edge==background || surround==edge || surround==background)return screen;
    for(int y=top;y<height;++y){
        const auto* row=screen+y*pitch;
        if((row[13]&0xffffffu)!=surround || (row[14]&0xffffffu)!=edge ||
           (row[255]&0xffffffu)!=edge || (row[142]&0xffffffu)!=background ||
           (row[143]&0xffffffu)!=background)return screen;
    }
    for(int y=top;y<height;y+=2*line){
        for(int col=0;col<2;++col){
            const int left=col?144:15,right=col?255:142;
            Entry e{extent(screen,left,right,y,background),extent(screen,left,right,y+line,background)};
            if(!e.name.w && !e.progress.w)continue;
            // Preserve the unmodified grid if its contents will not fit one line.
            if(!e.name.w || 18+e.name.w+4>250-e.progress.w)return screen;
            // A low letter such as the y in "Eye Drops" can touch the mastery
            // artwork below it. Moving either half alone would tear the letter.
            const uint32_t* boundary=screen+(y+line)*pitch;
            // The native mastery star has a three-pixel tip at the boundary.
            // It belongs to the mark even when the name above touches its tip.
            const int tip=col?169:41;
            const auto ink=[&](int x){return (boundary[x]&0xffffffu)!=background;};
            const bool star_tip=!ink(tip-1) && ink(tip) && ink(tip+1) && ink(tip+2) &&
                                !ink(tip+3) && e.progress.w>=50;
            for(int x=left;x<right;++x){
                if(star_tip && x>=tip && x<tip+3)continue;
                if(ink(x) && (boundary[x-pitch]&0xffffffu)!=background)
                    touching=true;
            }
            entries[count++]=e;
        }
    }
    if(!count || (touching && count>4))return screen;
    out.assign(screen,screen+pitch*height);
    for(int y=top-1;y<height;++y)std::fill_n(out.data()+y*pitch+15,240,screen[y*pitch+142]); // with the row for accents
    const auto copy_row=[&](int from_x,int from_y,int columns,uint32_t* to){
        for(int column=0;column<columns;++column){
            const int x=from_x+column;
            if(!is_accent_of_next_name(screen,x,from_y,background))to[column]=screen[from_y*pitch+x];
        }
    };
    const auto copy_accents=[&](int from_x,int name_y,int columns,uint32_t* row_above){
        for(int column=0;column<columns;++column){
            const int x=from_x+column;
            if(is_accent_of_next_name(screen,x,name_y-1,background))row_above[column]=screen[(name_y-1)*pitch+x];
        }
    };
    if(touching){
        // Short pages have room for complete name-and-progress pairs stacked
        // as the game drew them. Preserve their relative pixel positions.
        for(int i=0;i<count;++i){
            const auto& name=entries[i].name;
            const int left=name.x<143?15:143,right=left==15?143:255;
            for(int dy=0;dy<2*line;++dy)
                copy_row(left,name.y+dy,right-left,out.data()+(top+i*2*line+dy)*pitch+15);
            copy_accents(left,name.y,right-left,out.data()+(top+i*2*line-1)*pitch+15);
        }
        return out.data();
    }
    const int step=count<=6?16:line;
    for(int i=0;i<count;++i){
        const auto& e=entries[i];
        for(int dy=0;dy<line;++dy){
            auto* dst=out.data()+(top+i*step+dy)*pitch;
            const auto copy=[&](Run run,int x){copy_row(run.x,run.y+dy,run.w,dst+x);};
            copy(e.name,18);copy(e.progress,250-e.progress.w);
        }
        copy_accents(e.name.x,e.name.y,e.name.w,out.data()+(top+i*step-1)*pitch+18);
    }
    return out.data();
}
}
