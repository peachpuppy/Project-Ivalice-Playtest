#pragma once

// Included by dev_window_clan.hpp inside viewer_clan. The board is a scrolling
// game viewport. Its live pixels include the cursor, links and conditional Help.
inline bool report_page(const uint32_t* lower){
    // The top and bottom rules of the quest-name bar are opaque. Assess the
    // length of both rules instead of sampling its translucent rewards frame
    // or the board behind it. Tall glyph descenders can cover a few samples.
    int rules=0;
    for(int x=16;x<=240;x+=16){
        if(viewer_hud::close_to(lower[139*256+x],0x862c1c,6) &&
           viewer_hud::close_to(lower[152*256+x],0x9e3c2c,6))++rules;
    }
    return rules>=12;
}

inline int report_button_shift(const uint32_t* lower){
    // The B key has a black circular outline against opaque gold. Its left
    // edge registers the entire right-hand group even on an empty map cell.
    const auto light=[](uint32_t p){return int((p>>16)&255)+int((p>>8)&255)+int(p&255);};
    int native=0,wide=0;
    for(const int y:{180,184,186}){
        const uint32_t* row=lower+y*256;
        native+=light(row[229])-light(row[230]);
        wide+=light(row[228])-light(row[229]);
    }
    return wide>native?-1:0;
}
inline bool report_letter(uint32_t color){
    color&=0xffffffu;
    return color==0x3c1c1c || color==0xdfd7cf;
}

// Preserve the glyphs the game drew, including their spelling, case and any
// quantity. Wrap at blank columns between words without stretching the ink.
inline int report_line(const uint32_t* src,Rect r,std::vector<uint32_t>& canvas,
                       int left,int top,int available,int bottom=height){
    std::array<bool,256> ink{};
    for(int x=0;x<r.w;++x)
        for(int y=0;y<r.h;++y)
            ink[x]=ink[x] || report_letter(src[(r.y+y)*256+r.x+x]);
    int first=0;
    while(first<r.w && !ink[first])++first;
    if(first==r.w)return 0;
    std::array<std::pair<int,int>,16> lines{};
    int count=0;
    while(first<r.w){
        int end=std::min(r.w,first+available);
        if(end<r.w && ink[end]){
            // The title font sometimes joins adjacent glyph outlines. A
            // multi-column space is still a reliable break between words.
            int blank=end-1;
            while(blank>first && (ink[blank] || ink[blank-1]))--blank;
            if(blank>first)end=blank;
        }
        lines[count++]={first,end};
        first=end;
        while(first<r.w && !ink[first])++first;
    }
    const int after=top+count*r.h;
    if(after>bottom)return after;
    for(int i=0;i<count;++i){
        const auto span=lines[i];
        for(int y=0;y<r.h;++y){
            for(int x=span.first;x<span.second;++x){
                const uint32_t pix=src[(r.y+y)*256+r.x+x];
                if(report_letter(pix))canvas[(top+y)*width+left+x-span.first]=pix;
            }
        }
        top+=r.h;
    }
    return after;
}

inline void report_board(const uint32_t* lower,std::vector<uint32_t>& canvas,Layout& hits){
    constexpr Rect board{0,0,256,137};
    constexpr int left=11,top=46;
    copy(lower,{board,left,top},canvas);
    hits.map(board,left,top);

    // At the north and west limits the game exposes six pixels outside the
    // map plus a one-pixel rim. Let the card paper show through those pixels.
    // A cursor or status badge can overhang the map into the same margin.
    const auto clear_margin=[&](int x,int y){
        const auto rgb=lower[y*256+x]&0xffffffu;
        if(rgb==0x1c342c || rgb==0x3c4d24)
            canvas[(top+y)*width+left+x]=0xe8cc90;
    };
    const auto margin_size=[&](int offset,int step){
        int n=0;
        while(n<6 && (lower[offset+n*step]&0xffffffu)==0x1c342c)++n;
        return (lower[offset+n*step]&0xffffffu)==0x3c4d24?n+1:0;
    };
    // Sample two separated points per edge so a moving cursor cannot hide it.
    const int north=std::max(margin_size(64,256),margin_size(192,256));
    const int west=std::max(margin_size(40*256,1),margin_size(80*256,1));
    for(int y=0;y<north;++y)for(int x=0;x<256;++x)clear_margin(x,y);
    for(int y=north;y<board.h;++y)for(int x=0;x<west;++x)clear_margin(x,y);

    // The original rewards panel starts covering the board at row 136.
    // If it bisects a coordinate number, continue the wood grain from just
    // above the number. A complete digit has eight consecutive ink rows.
    if(!west)return;
    const auto digit_row=[&](int y){
        for(int x=west+1;x<west+10;++x){
            const auto rgb=lower[y*256+x]&0xffffffu;
            if(rgb==0x9e3c2c || rgb==0xa6553c)return true;
        }
        return false;
    };
    int first=136;
    while(first>128 && digit_row(first-1))--first;
    if(first==136 || first==128)return;
    // The first faint outline sits one row above the body of the digit.
    --first;
    for(int y=first;y<board.h;++y)
        copy(lower,{{west,first-1,11,1},left+west,top+y},canvas);
    band(canvas,left,top+136,west,1,0xe8cc90);
}

inline void draw_report(const uint32_t*,const uint32_t* lower,std::vector<uint32_t>& canvas,
                        Layout& hits,const DrawData& data){
    label(canvas,data,23,23,"Quest Report",0x532b23,0x8b4630,0xffdda2);
    card(canvas,9,44,260,141);
    report_board(lower,canvas,hits);
    card(canvas,271,45,101,138);

    // The wide renderer can shift right-hand sprites one source pixel left.
    // The opaque B outline registers the rank, second item and return pill.
    const int shift=report_button_shift(lower);
    constexpr int left=276,available=91;
    const int title_end=report_line(lower,{7,141,195,12},canvas,left,51,available);
    if(!title_end){
        clan_back_pill(lower,canvas,hits);
        return;
    }
    // The smaller RANK type is drawn with a separate three-ink palette.
    for(int y=139;y<153;++y)for(int x=201;x<249;++x){
        const uint32_t pix=lower[y*256+x+shift],rgb=pix&0xffffffu;
        if(rgb==0x4d1c1c || rgb==0xc78665 || rgb==0x963c2c || rgb==0xffffe7)
            canvas[(title_end+y-139)*width+left+x-201]=pix;
    }
    const int rule=title_end+16;
    band(canvas,left,rule,available,1,0xbd9b65);
    label(canvas,data,left,rule+1,"Rewards",0xe1c985,0xc3ad76,0x315a50);
    int top=rule+17,spill=0;
    for(int row=0;row<2;++row)for(int col=0;col<2;++col){
        const int sx=col?146+shift:28,sy=157+16*row;
        const int right=col?250+shift:128;
        const Rect name{sx,sy-1,right-sx,14};
        int item_x=left,item_y=top;
        const int next=report_line(lower,name,canvas,left+17,top,available-17,179);
        if(!next)continue;
        if(next>179 || top+13>181){
            // A full four-reward cell can have four long names. Place the
            // overflow at native width below the board, in reading order.
            item_x=16+124*(spill%2);
            item_y=184+14*(spill/2);
            ++spill;
            report_line(lower,name,canvas,item_x+17,item_y,106);
            top=181;
        }else{
            top=std::max(top+14,next);
        }
        // The full item picture is inside these sixteen pixels. A clipped
        // oval of the game's own orange item backing keeps its fine outline.
        constexpr int inset[]={4,2,1,0,0,0,0,0,0,0,1,2,4};
        for(int y=0;y<13;++y){
            const int start=inset[y],n=16-2*start;
            copy(lower,{{sx-16+start,sy-1+y,n,1},item_x+start,item_y+y},canvas);
        }
    }
    clan_back_pill(lower,canvas,hits);
}
