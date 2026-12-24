#pragma once
#include "dev_shop_cards.hpp"
#include "dev_window_fitting.hpp"
#include <algorithm>
#include <cstdio>

// The battle's wide Unit Info panel (viewer_fitting_room::render_wide) in French and Spanish. The panel, its places, bars,
// icons and tags are the English ones; the words come from the game (dev_game_words.hpp) and all text is in the
// game's own letters, because the panel's small letters have no accents. English keeps its panel as it is.
namespace viewer_fitting_room {
namespace wide_words {
constexpr int letter_top=3; // the first row of a capital letter in its cell of 16
struct Pen {
    uint32_t* out;int w,h;const viewer_law::Assets& assets;
    int width(const char* s)const{
        int n=0;for(;*s;++s)n+=assets.font.advance(assets.font.index(viewer_law::codepoint(static_cast<unsigned char>(*s))));
        return n;
    }
    // top: the row where the panel's small letters begin. All outlines first: they never cover a letter's ink.
    void text(int x,int top,const char* s,uint32_t ink)const{
        const uint32_t edge=viewer_shop::unit_info_colour(viewer_shop::c_shadow);
        ink=viewer_shop::unit_info_colour(ink); // the page's blue tones, as its other parts have
        for(int pass=0;pass<2;++pass){
            int pen=x;
            for(const char* p=s;*p;++p){
                const int glyph=assets.font.index(viewer_law::codepoint(static_cast<unsigned char>(*p)));
                for(int j=0;j<16;++j)for(int i=0;i<16;++i){
                    const int level=assets.font.level(glyph,i,j),X=pen+i,Y=top-letter_top+j;
                    if(!level || (level==3)!=(pass==1) || X<0 || Y<0 || X>=w || Y>=h)continue;
                    uint32_t& v=out[static_cast<size_t>(Y)*static_cast<size_t>(w)+static_cast<size_t>(X)];
                    if(v!=wide_clear)v=level==3?ink:edge;
                }
                pen+=assets.font.advance(glyph);
            }
        }
    }
    void right(int end,int top,const char* s,uint32_t ink)const{text(end-width(s),top,s,ink);}
};
}
inline void render_wide(const Tracker& t,uint32_t* out,int pw,int ph,const viewer_shop::ItemIcons* icons,
                        const viewer_shop::IconMemory* memory,const viewer_shop::PageArt* art,const viewer_law::Assets* assets){
    using namespace viewer_shop;
    if(!assets || !assets->font.ok() || assets->words.language==dev_game_language::Language::english){
        render_wide(t,out,pw,ph,icons,memory,art);
        return;
    }
    if(!out || pw<=0 || ph<page_min_h)return;
    render_wide(t,out,pw,ph,icons,memory,art,false);
    const wide_words::Pen pen{out,wide_page_w(pw),wide_page_h,*assets};
    const auto& words=assets->words;
    char v[24];
    // Number, name and job beside the portrait.
    int x=40;
    if(t.unit.unit_number>0 || !t.unit.roster){
        std::snprintf(v,sizeof v,"%02d",t.unit.unit_number);
        pen.text(x,8,v,c_unit_number);x+=pen.width(v)+4;
    }
    pen.text(x,8,name_or(t.name,"?"),c_bright);
    pen.text(42,22,name_or(t.job_name,"?"),c_dim);
    // Level and experience up to their bar, HP and MP up to theirs.
    const int l0=5,exp_bar=l0+text_w("Lv. 99")+6+text_w("EXP.")+2+text_w("99")+3,bar=l0+text_w("EXP.")+3+text_w("999/999")+4;
    int y=4+page_top_h;
    const char* level=words[viewer_words::level];const char* exp=words[viewer_words::exp];
    std::snprintf(v,sizeof v,"%d",t.unit.exp);
    pen.right(exp_bar-3,y,v,c_bright);
    const int exp_x=exp_bar-3-pen.width("99")-2-pen.width(exp);
    pen.text(exp_x,y,exp,c_exp_label);
    pen.text(l0,y,level,c_exp_label);
    std::snprintf(v,sizeof v,"%d",t.unit.level);
    pen.right(std::min(exp_x-4,l0+pen.width(level)+3+pen.width("99")),y,v,c_bright);
    const auto meter=[&](viewer_words::Word word,int value,int most,uint32_t ink){
        y+=page_row;
        pen.text(l0,y,words[word],ink);
        std::snprintf(v,sizeof v,"%d/%d",value,most);
        pen.right(bar-3,y,v,c_bright);
    };
    meter(viewer_words::hp,t.unit.hp,t.unit.max_hp,c_hp_label);
    meter(viewer_words::mp,t.unit.mp,t.unit.max_mp,c_mp_label);
    // The eight values. The English column of numbers stays unless the longest word needs more: the panel is empty beside it.
    constexpr viewer_words::Word names[stat_count]={viewer_words::move,viewer_words::jump,viewer_words::evasion,viewer_words::speed,
        viewer_words::attack,viewer_words::defense,viewer_words::magick,viewer_words::resistance};
    int end=pw/2-4-text_w("+99");
    for(Stat stat:page_stats)end=std::max(end,l0+2+pen.width(words[names[stat]])+4+pen.width("999"));
    y=page_columns_y;
    for(Stat stat:page_stats){
        pen.text(l0+2,y,words[names[stat]],c_text);
        if(const int n=t.value(stat);n>=0){number(v,n);pen.right(end,y,v,c_page_value);}
        y+=page_row;
    }
    // Equipment and abilities, each to the panel's end.
    const int column=pw+wide_gap;
    for(int slot=0;slot<equipment_slots;++slot)
        if(const Item& it=t.equipment[static_cast<size_t>(slot)];it.ok)
            pen.text(column+20,wide_equipment_y+page_header_h+5+slot*page_item_row,name_or(it.name,"?"),c_text);
    for(int k=0;k<4;++k)
        pen.text(column+22,wide_abilities_y+page_header_h+4+k*page_tag_row,t.ability_line[static_cast<size_t>(k)].data(),c_bright);
}
} // namespace viewer_fitting_room
