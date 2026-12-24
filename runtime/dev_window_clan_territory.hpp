// Included by the Clan compositor inside viewer_clan (after the ledger).
// v0.4.3 (top-screen audit #28): Clan Territory laid out for 16:9 the way Laws and Clan
// Privileges were: the standard Clan shell, the page's own map on the left at one DS pixel
// per card pixel, and the CHAMP entry as the right-hand column with its description rewrapped
// at the game's letter and word spacing (ledger_description). Nothing is stretched; only the
// map frame's missing top edge is completed from its own bottom edge, and the frame corner the
// game covers with its Back button is completed from the frame's mirror image (the frame is
// symmetric: DS column x mirrors column 255-x).
#pragma once

// The Territory page: the dark surround of the map, the CHAMP panel's ground and its edge.
inline bool territory_page(const uint32_t* lower){
    auto at=[&](int x,int y){return lower[256*y+x]&0xffffffu;};
    return at(3,31)==0x753c2c && at(4,110)==0x753c2c &&
           at(4,129)==0xa6553c && at(3,160)==0xa6553c && at(253,190)==0xa6553c;
}

// The game fades Territory in from black and back out to black (the Clan Menu's parchment
// fades out first). The page's brightness during those fades, fitted to the same five
// probes like the parchment's (dev_clan_transition.hpp parchment_light): 10..256, or -1 when
// this is not the Territory page at any brightness. Besides the five page probes it needs the
// CHAMP lettering (orange and its dark outline; in every language its first two letters are lit there): at low light the Clan Menu's own parchment fits
// the five browns alone (spare, s3 frames 5013..5018).
inline int territory_light(const uint32_t* lower){
    struct Probe {int x,y;uint32_t color;};
    constexpr Probe probe[]={{3,31,0x753c2c},{4,110,0x753c2c},{4,129,0xa6553c},{3,160,0xa6553c},{253,190,0xa6553c},
                             {10,124,0xf78e14},{18,124,0xf78e14},{9,124,0x4d241c},{2,125,0x4d241c}};
    int sum=0,reference=0;
    for(const auto& p:probe){sum+=(lower[256*p.y+p.x]>>16)&255;reference+=(p.color>>16)&255;}
    const int light=std::min(256,(sum*256+reference/2)/reference);
    if(light<10)return -1;
    for(const auto& p:probe)for(int shift=0;shift<=16;shift+=8){
        const int expected=(((p.color>>shift)&255)*light+128)/256;
        if(std::abs(int((lower[256*p.y+p.x]>>shift)&255)-expected)>8)return -1;
    }
    return light;
}
// The page at full brightness, rebuilt from a faded frame so the fade shows the 16:9 layout
// (then dimmed by the same amount): every pixel brightened, and the colours the layout
// recognises restored exactly where a faded pixel is closest to one of them.
inline void territory_restore(const uint32_t* lower,int light,std::vector<uint32_t>& out){
    constexpr uint32_t known[]={0x753c2c,0xa6553c,0x9e3c34,0x3c1c1c,0xdfd7cf,0x4d241c,0xf78e14,0x652c0c};
    const int tolerance=2+6*light/256;
    out.resize(256*192);
    for(size_t i=0;i<out.size();++i){
        const uint32_t p=lower[i];
        int best=tolerance+1;uint32_t match=0;
        for(const uint32_t k:known){
            int d=0;
            for(int shift=0;shift<=16;shift+=8)
                d=std::max(d,std::abs(int((p>>shift)&255)-int((((k>>shift)&255)*light+128)/256)));
            if(d<best){best=d;match=k;}
        }
        if(best<=tolerance){out[i]=match;continue;}
        uint32_t rgb=0;
        for(int shift=0;shift<=16;shift+=8)
            rgb|=uint32_t(std::min(255,(int((p>>shift)&255)*256+light/2)/light))<<shift;
        out[i]=rgb;
    }
}

namespace territory {
// DS crops. The map frame: the dark surround from x 2 (the left-most place names start
// there) to its mirror x 253, rows 0..119 (the frame's last light row; below it the CHAMP tab
// overlaps the frame's fringe). The frame's top is above the DS screen.
constexpr Rect map_src{2,0,252,120};
constexpr int border_rows=4;                      // DS rows 116..119, mirrored as the missing top edge
constexpr int pill_x=223,pill_y=112;              // the Back button covers the frame from here
constexpr Rect tab_src{9,120,41,9};               // the orange CHAMP lettering
constexpr Rect tab_words{9,118,99,12};            // French and Spanish: one row lower, longer, and with an accent above
constexpr int tab_rule=125;                       // the panel's edge runs through the lettering's row
constexpr Rect name_src{15,134,227,12};           // the champion's name over its dark red bar
constexpr Rect text_src{5,147,246,44};            // the description
constexpr uint32_t surround=0x753c2c,name_bar=0x9e3c34;
// Card places (the shell's content runs from row 47 to the footer rule at 181).
constexpr int map_x=10,map_y=49;                  // top-left of the frame copy (incl. the mirrored edge)
constexpr int column_x=map_x+map_src.w+8,column_end=369;
inline bool tab_ink(uint32_t p){return p==0x4d241c || p==0xf78e14;}
}

inline void draw_territory(const uint32_t*,const uint32_t* lower,std::vector<uint32_t>& canvas,Layout& hits,const DrawData& data){
    using namespace territory;
    shell(canvas);
    label(canvas,data,21,23,data.word(viewer_words::territory),0x532b23,0x8b4630,0xffdda2);
    // The map: a dark rounded panel like the page's own surround, holding the frame.
    const int panel_h=border_rows+map_src.h;
    rounded(canvas,map_x-1,map_y-1,map_src.w+2,panel_h+2,4,surround);
    auto source=[&](int x,int y){
        // Under the Back button, the frame's mirror image.
        if(x>=pill_x && y>=pill_y)x=255-x;
        return lower[y*256+x];
    };
    for(int row=0;row<panel_h;++row){
        const int sy=row<border_rows?map_src.y+map_src.h-1-row:row-border_rows;
        const int inset=rounded_inset(row,panel_h,3);
        for(int i=inset;i<map_src.w-inset;++i)canvas[(map_y+row)*width+map_x+i]=source(map_src.x+i,sy);
    }
    hits.map(map_src,map_x,map_y+border_rows);
    // The CHAMP column.
    if(data.language()==dev_game_language::Language::english)ledger_ink(lower,tab_src,column_x,map_y+2,canvas,tab_ink);
    else for(int x=0;x<tab_words.w;++x){
        // Beside and between the letters only the panel's edge has their dark colour.
        bool letter=false;
        for(int y=tab_words.y;y<tab_words.y+tab_words.h;++y)
            letter=letter || (y!=tab_rule && tab_ink(lower[y*256+tab_words.x+x]&0xffffffu));
        if(letter)ledger_ink(lower,{tab_words.x+x,tab_words.y,1,tab_words.h},column_x+x,map_y-1,canvas,tab_ink);
    }
    int top=map_y+15;
    const bool named=(lower[140*256+16]&0xffffffu)==name_bar;
    if(named){
        // Recoloured like the selected entry's name on Laws: the same ink, wrapped at a gap.
        int extent=0;
        for(int y=0;y<name_src.h;++y)for(int x=0;x<name_src.w;++x)
            if(ledger_type_ink(lower[(name_src.y+y)*256+name_src.x+x]&0xffffffu))extent=std::max(extent,x+1);
        const int room=column_end-column_x;
        for(int left=0;left<extent;){
            int stop=std::min(extent,left+centre_room(name_src.x+left,room));
            if(stop<extent){
                int cut=stop;
                while(cut>left){
                    bool gap=true;
                    for(int y=0;y<name_src.h && gap;++y)
                        gap=!ledger_type_ink(lower[(name_src.y+y)*256+name_src.x+cut-1]&0xffffffu);
                    if(gap)break;
                    --cut;
                }
                if(cut>left)stop=cut;
            }
            for(int y=0;y<name_src.h;++y)for(int x=left;x<stop;++x){
                const uint32_t p=lower[(name_src.y+y)*256+name_src.x+x]&0xffffffu;
                if(ledger_type_ink(p))canvas[(top+y)*width+column_x+x-left]=p==0xdfd7cf?0x315a50:0xf0dca4;
            }
            left=stop;top+=15;
        }
        top+=2;
    }
    band(canvas,column_x,top,column_end-column_x,1,0xc49d62);
    const Rect text=named?text_src:Rect{text_src.x,name_src.y,text_src.w,text_src.y+text_src.h-name_src.y};
    ledger_description(lower,text,territory_line_pitch,column_x,top+7,column_end-column_x,canvas);
    clan_back_pill(lower,canvas,hits,pill_y);
}
