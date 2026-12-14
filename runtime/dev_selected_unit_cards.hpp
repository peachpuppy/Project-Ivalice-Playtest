#pragma once
#include "dev_jobs_cards.hpp"
#include "dev_selected_unit_state.hpp"

namespace viewer_selected_unit {
using viewer_shop_cards::Canvas;
using viewer_clan::DrawData;
using viewer_clan::Layout;
using viewer_layout::Rect;
using viewer_fitting_room::Tracker;
using viewer_jobs_cards::box;
using viewer_jobs_cards::text;
using viewer_shop::px;

// v0.4.3 B + rework (owner, Dec 12: "panels win"). Both cards stand on the game's own roster picture at the one
// placement every Unit Info card uses (viewer_jobs::roster_scene: the 16:9 frame 1:1 at (0,+24), black where the game
// draws nothing; the game's own portrait and HP card at the left edge are part of that picture). Panels have fixed places:
// - the Unit Menu card has the Change Jobs accept card's band, emblem with HP / MP, EQUIPMENT and ABILITIES at exactly the
//   accept card's places (going between them never moves a panel), with UNIT MENU, its description / Help and the pills
//   in the free left area. Its panels may cover units (the owner's rule): Back always leads to the roster card below.
// - the roster card (the Back target) leaves the whole formation, its plinths and the selection crystal visible: the
//   header strip and the stats above / left of the formation, EQUIPMENT and ABILITIES right of it, the pills below it.
// Both keep clear of the game's portrait (x < 76 from y 116) and HP card (x < 132 from y 164). Owner (Dec 12): "now if we
// can easily avoid it [covering units], we should": the Unit Menu's pills sit in its UNIT MENU box's heading row, the
// roster card's below the formation.
struct Pills {Rect select,items,back;};
constexpr Pills roster_pills{{135,180,48,16},{186,180,74,16},{210,198,49,16}},menu_pills{{85,51,48,16},{136,51,74,16},{213,51,49,16}};
inline uint32_t key_at(int x,int y,const Pills& p){
    if(p.select.contains(x,y))return DEV_BUTTON_A;
    if(p.items.contains(x,y))return DEV_BUTTON_X;
    if(p.back.contains(x,y))return DEV_BUTTON_B;
    return 0;
}
inline void items_legend(Canvas& c,const DrawData& d,const uint32_t* lower,Rect r){
    const char* label="Item List";
    viewer_shop_cards::button_body(c,r.x,r.y,r.w);
    const int x=r.x+(r.w-16-viewer_shop_cards::advance(d,label))/2;
    // The source tab can be anchored to the wide field's edge, moving its
    // glyph within the original viewport. Its level top rim locates the cap.
    int cap=140;
    while(cap<242 && !(px(lower,cap,177)==0x652c0c && px(lower,cap,178)==0xffcf55))++cap;
    if(cap<242 && viewer_fitting_room::x_tab_at_bottom(lower)){
        viewer_shop_cards::ink(lower,c,{cap+1,177,12,13},x,r.y+1,[](uint32_t v){
            return v==0 || v==0xffffef || v==0x6d6d5d || v==0xaeae96;
        });
    }else{
        viewer_clan::rounded(c,x,r.y+2,12,12,5,0x241914);
        viewer_clan::rounded(c,x+1,r.y+3,10,10,4,0xffffef);
        viewer_clan::label(c,d,x+2,r.y,"X",0xffffef,0x998d68,0x201810);
    }
    viewer_clan::label(c,d,x+16,r.y,label,0xe7a634,0xcf8e3c,0x382818);
}

// The same message box carries both the selected job's description and the
// game's command-specific Help. Keep the actual glyphs, punctuation and spaces.
inline bool message_ink(uint32_t v){return v==0xcfe7df || v==0x1c243c;}
struct Word {Rect source;int space;};
// The two native text windows have different anchors. Game state already
// owns the Unit Menu; these intact interior rows locate its rendered text.
inline Rect message_area(const uint32_t* lower){
    constexpr Rect interiors[]={{5,7,246,51},{3,19,249,51}};
    for(const Rect r:interiors){
        bool flat=true;
        for(int x=r.x;flat && x<r.x+r.w;x+=4)flat=px(lower,x,r.y)==0x247d86;
        if(flat && px(lower,r.x,r.y+r.h-1)==0x247d86)return r;
    }
    return {};
}
inline std::vector<Word> message_words(const uint32_t* lower){
    std::vector<Word> words;
    const auto area=message_area(lower);
    if(!area.w)return words;
    const int end=area.x+area.w-2;
    for(int y=area.y+4;y<=area.y+36;y+=16){
        int first=-1,last=-1,gap=0;
        for(int x=area.x+3;x<=end;++x){
            bool ink=false;
            if(x<end)for(int j=0;j<12;++j)ink|=message_ink(px(lower,x,y+j));
            if(!ink && first>=0 && (x-last>=2 || x==end)){
                words.push_back({{first,y,last-first+1,12},gap});
                first=-1;
            }
            if(ink){
                if(first<0){first=x;gap=last<0?3:x-last-1;}
                last=x;
            }
        }
    }
    return words;
}
struct WordPosition {Rect source;int x,y;};
// UNIT MENU (the heading, then the game's commands in columns of two rows: Change Equipment, Set Abilities | Change Jobs,
// Sort Units | Dismiss Unit) and below it the description / Help in up to five lines.
constexpr Rect menu_box{3,49,262,48},words_box{78,99,188,63};
constexpr int command_top=menu_box.y+20; // below the heading row with the pills
constexpr int command_rows=2,command_h=13,words_lines=5,words_width=180;

// The original tutorial accepts a stylus tap inside its full text box. Map the
// description box onto that same interior (the words keep their order).
inline void map_help(Layout& hits,const State& page){
    if(!page.passive_help || !page.description_ready)return;
    hits.map({7,23,std::min(242,words_box.w),std::min(51,words_box.h)},words_box.x,words_box.y);
}
// The game's words, its glyphs, punctuation and spaces, in lines of words_width; false when they need more lines.
inline bool place_words(const std::vector<Word>& words,std::vector<WordPosition>& result){
    result.clear();
    int row=0,used=0;
    for(const auto& word:words){
        int gap=used?word.space:0;
        if(used+gap+word.source.w>words_width){++row;used=gap=0;}
        if(row>=words_lines || word.source.w>words_width)return false;
        result.push_back({word.source,words_box.x+4+used+gap,words_box.y+2+12*row});
        used+=gap+word.source.w;
    }
    return true;
}

// The command columns: each as wide as its longest name, the spare room shared out; ok=false when they cannot fit.
struct Cells {bool ok=false;int columns=0;std::array<int,3> x{},w{};};
inline Cells cells(const DrawData& d,const std::array<std::string,5>& names,int count){
    Cells c;
    c.columns=(count+command_rows-1)/command_rows;
    if(count<1 || c.columns>3)return c;
    int used=0;
    for(int k=0;k<c.columns;++k){
        int w=0;
        for(int r=0;r<command_rows;++r){
            const int i=k*command_rows+r;
            if(i<count)w=std::max(w,viewer_shop_cards::advance(d,names[static_cast<size_t>(i)]));
        }
        c.w[static_cast<size_t>(k)]=14+w+5;used+=c.w[static_cast<size_t>(k)];
    }
    const int room=menu_box.w-10-used;
    if(room<0)return c;
    int x=menu_box.x+5;
    for(int k=0;k<c.columns;++k){
        c.w[static_cast<size_t>(k)]+=room/c.columns;
        c.x[static_cast<size_t>(k)]=x;x+=c.w[static_cast<size_t>(k)];
    }
    c.ok=true;
    return c;
}
// Work exclusively from the active game's menu entries, including disabled commands. Touch strips span the wider cell
// and all land inside the same original 100-pixel-wide controller row.
inline void commands(Canvas& c,const DrawData& d,Layout& hits,const State& page,
                     const std::array<std::string,5>& names,const Cells& cell,bool input){
    for(int i=0;i<page.commands;++i){
        const int k=i/command_rows,x=cell.x[static_cast<size_t>(k)],w=cell.w[static_cast<size_t>(k)];
        const int y=command_top+command_h*(i%command_rows);
        if(i==page.row){
            viewer_clan::rounded(c,x,y,w,13,3,0x34dfbc);
            viewer_clan::rounded(c,x+3,y+3,8,8,4,0xff940e);
            viewer_clan::band(c,x+6,y+4,2,1,0xffe8a3);
        }else viewer_clan::rounded(c,x+4,y+4,5,5,1,0x103e52);
        text(c,d,x+14,y-1,names[static_cast<size_t>(i)],!page.enabled[i]?0x88a4a5:i==page.row?0xffe882:0xf2e8d7,
             i==page.row?0x5d491b:0x133047);
        if(input && page.enabled[i])
            for(int off=0;off<w;off+=68)hits.map({page.x+7,page.y+16+16*i,std::min(68,w-off),13},x+off,y);
    }
}

// The roster card's panels, around the formation (measured on the roster screen: units and plinths at canvas x 81-289,
// y 46-178, the crystal above the selected unit).
constexpr Rect roster_header{3,2,261,viewer_jobs_cards::unit_page::header_h},
               roster_stats{3,25,76,viewer_jobs_cards::unit_page::stats_h},
               roster_gear{292,7,91,94},roster_skills{270,134,113,78};
static_assert(roster_gear.y+viewer_jobs_cards::decor::ornament_dy>=0);
static_assert(roster_gear.y+roster_gear.h+viewer_fitting_room::equipment_slots*
              viewer_jobs_cards::unit_page::GearWrap::step+2<roster_skills.y);
// Taps on the formation reach the same point of the game's screen; the panels and the HUD are not tap targets.
// Where the tall stats box covers the left edge of the original touch
// surface, start after its shadow. Preserve the full width below the box.
constexpr int roster_field_x=roster_stats.x+roster_stats.w+1;
constexpr int roster_field_y=roster_stats.y+roster_stats.h+2;
constexpr Rect roster_taps[]={{154,48,138,31},{roster_field_x,79,292-roster_field_x,roster_field_y-79},
                              {43,roster_field_y,249,134-roster_field_y},{43,134,225,30},{169,164,99,10}};
inline void map_roster(Layout& hits,int stride){
    const int dx=(stride-256)/2+viewer_jobs::roster_x,dy=viewer_jobs::roster_y;
    for(const Rect r:roster_taps)hits.map({r.x-dx,r.y-dy,r.w,r.h},r.x,r.y);
}
inline void pills(Canvas& c,const DrawData& d,const uint32_t* lower,const Pills& p){
    viewer_shop_cards::action(c,d,p.select.x,p.select.y,"Select");
    items_legend(c,d,lower,p.items);
    viewer_jobs_cards::back_pill(c,d,p.back);
}

// The game fades the roster in and out by scaling every colour alike. Undo it
// on copies of its screens, draw the card as if settled, then apply the same
// level to the whole card: the card fades with the game instead of waiting.
inline void unfade(const uint32_t* source,size_t count,int level,std::vector<uint32_t>& out){
    out.resize(count);
    for(size_t i=0;i<count;++i){
        uint32_t v=0;
        for(int s=0;s<24;s+=8)v|=uint32_t(std::min(255,int((source[i]>>s)&255u)*256/level))<<s;
        out[i]=v;
    }
}
inline void apply_fade(Canvas& c,int level){
    for(auto& p:c){
        uint32_t v=0;
        for(int s=0;s<24;s+=8)v|=uint32_t(int((p>>s)&255u)*level/256)<<s;
        p=v;
    }
}
inline bool draw_roster(Canvas& c,Layout& hits,const Tracker& t,const viewer_law::Assets& assets,
                        const viewer_shop::IconMemory& icons,const uint32_t* upper,const uint32_t* lower,
                        const uint32_t* wide,int stride,bool settled=true){
    namespace up=viewer_jobs_cards::unit_page;
    hits.pieces.clear();
    if(!upper || !lower || !wide || stride<256+64 || !assets.font.ok() || !assets.page_art.ok() || !t.unit.ok ||
       (settled && !viewer_fitting_room::x_tab_at_bottom(lower)))return false;
    const DrawData d{&assets};
    const auto s=viewer_jobs_cards::accept::from_tracker(t,upper);
    up::GearWrap wrap;
    const auto column=up::stat_column(d,s,roster_stats);
    if(!up::header_fits(d,s) || !column.value ||
       !up::names_fit(d,s,upper,roster_gear,1,roster_skills,1,&wrap))return false;
    viewer_jobs::roster_scene(c,wide,stride);
    map_roster(hits,stride);
    up::header(c,d,s,upper,roster_header);
    up::stats(c,d,s,roster_stats,column);
    up::gear(c,d,s,upper,icons,roster_gear,1,true,&wrap);
    up::skills(c,d,s,upper,roster_skills,1,true);
    pills(c,d,lower,roster_pills);
    return true;
}
inline bool draw(Canvas& c,Layout& hits,const Tracker& t,const viewer_law::Assets& assets,
                 const viewer_shop::IconMemory& icons,const uint32_t* upper,const uint32_t* lower,
                 const uint32_t* wide,int stride,const State& page,const uint8_t* ram,bool input){
    hits.pieces.clear();
    if(!page.visible || !upper || !lower || !ram || !wide || stride<256 ||
       !assets.font.ok() || !assets.page_art.ok() || !t.unit.ok || !t.text.charset)return false;
    viewer_shop::Ram mem{ram};
    std::array<std::string,5> names;
    if(page.commands<1 || page.commands>5)return false;
    for(int i=0;i<page.commands;++i){
        const auto ptr=page.label[i];
        if(!mem.ok(ptr,1))return false;
        const size_t cap=std::min<size_t>(64,viewer_shop::ram_base+viewer_shop::ram_size-ptr);
        const auto* bytes=mem.at(ptr);
        const auto* end=std::find(bytes,bytes+cap,uint8_t{0});
        if(end==bytes || end==bytes+cap)return false;
        char label[64]{};
        viewer_law::decode(mem,t.text.charset,bytes,static_cast<size_t>(end-bytes),label,sizeof(label));
        if(!label[0])return false;
        names[static_cast<size_t>(i)]=label;
    }
    const auto words=page.description_ready?message_words(lower):std::vector<Word>{};
    if(page.description_ready && words.empty())return false;
    std::vector<WordPosition> positions;
    if(!place_words(words,positions))return false;
    const DrawData d{&assets};
    const Cells cell=cells(d,names,page.commands);
    const auto s=viewer_jobs_cards::accept::from_tracker(t,upper);
    if(!cell.ok || !viewer_jobs_cards::accept::fits_all(d,s,upper))return false;

    viewer_jobs::roster_scene(c,wide,stride);
    viewer_jobs_cards::accept::panels(c,d,s,upper,icons);
    box(c,menu_box.x,menu_box.y,menu_box.w,menu_box.h,0x172535,0x7bb4b2,0x217281);
    viewer_clan::band(c,menu_box.x+5,menu_box.y+5,menu_box.w-10,13,0x145568);
    text(c,d,menu_box.x+9,menu_box.y+4,"UNIT MENU",0x92f1dd,0x123b52);
    commands(c,d,hits,page,names,cell,input);
    box(c,words_box.x,words_box.y,words_box.w,words_box.h,0x172535,0x7bb4b2,0x124d61);
    map_help(hits,page);
    for(const auto& word:positions)viewer_shop_cards::ink(lower,c,word.source,word.x,word.y,message_ink);
    pills(c,d,lower,menu_pills);
    return true;
}
}
