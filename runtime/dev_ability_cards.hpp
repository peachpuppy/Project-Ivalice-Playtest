#pragma once
#include "dev_ability_list.hpp"
#include "dev_game_language.hpp"
#include "dev_jobs_cards.hpp"
#include "dev_picture_limits.hpp"
#include "dev_scroll_bar.hpp"

namespace viewer_ability_cards {
// Lower-screen columns here are the game's own DS columns in the corrected 16:9 picture (runtime/
// dev_wide_clip.hpp, tools/prepare_dev_soft3d_source.py). The 3D-drawn lists, pills and glyphs right of
// the screen centre arrive one column further right than in the old picture these cards were first
// measured on (slot list left edge 130 -> 131, Help pill lettering 166 -> 167); left of the centre
// nothing moved. A copy that spans the centre (chooser names, set header) now shows the DS columns
// the old picture had squeezed out.
using viewer_shop_cards::Canvas;
using viewer_clan::DrawData;
using viewer_clan::Layout;
using viewer_layout::Rect;
using viewer_shop::px;
using viewer_jobs_cards::box;

// The caller identifies the active widget in game state. Its left edge and
// bottom edge must also have arrived before borrowing any moving glyphs.
// The list of abilities to choose from stands further left in French and Spanish, and its AP bars have places of their
// own (recorded Dec 22: the panel's edge at 38, 36 and 31, the bars at 178, 173 and 175). The slot list is the same.
// The Spanish mark of a mastered set is a star alone, left of the bars (156-170): `star`, where such a row's mark begins.
// `bar`: the whole place of the scroll bar.
//
// All three are written out as constants, without default values: Microsoft's compiler 19.52 crashed on the two tests
// that call list_columns() while the function built its answer from default values and braces.
struct ListColumns {
    int left;
    int name;
    int name_w;
    int progress;
    int progress_w;
    int star;
    Rect bar;
};
constexpr int list_bar_height = 80;
constexpr Rect english_list_bar{244, 89, viewer_scroll_bar::arrow_columns, list_bar_height};
constexpr Rect french_list_bar{242, 88, viewer_scroll_bar::arrow_columns, list_bar_height};
constexpr Rect spanish_list_bar{243, 88, viewer_scroll_bar::arrow_columns, list_bar_height};
constexpr ListColumns english_list{38, 42, 132, 176, 67, 0, english_list_bar};
constexpr ListColumns french_list{36, 40, 131, 172, 69, 0, french_list_bar};
constexpr ListColumns spanish_list{31, 35, 137, 173, 68, 155, spanish_list_bar};

inline const ListColumns& list_columns(dev_game_language::Language language) {
    using dev_game_language::Language;
    if (language == Language::french) {
        return french_list;
    }
    if (language == Language::spanish) {
        return spanish_list;
    }
    return english_list;
}
inline bool landed(const uint32_t* lower,bool chooser,const ListColumns& at=english_list){
    if(!lower)return false;
    int x=chooser?at.left:131,y=chooser?172:154;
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
// One row of the ability list: its name, and its AP bar or mastered mark.
struct ListRow {Rect name,progress;};
inline ListRow list_row(const uint32_t* lower,int y,const ListColumns& at){
    int mark=at.progress,name_w=at.name_w;
    if(at.star)for(int j=y;j<y+14;++j)for(int x=at.star;x<at.progress;++x)
        if(px(lower,x,j)==0xef9e14){mark=at.star;name_w=at.star-at.name;} // the gold only the mark has
    return {trim_row(lower,{at.name,y,name_w,14}),trim_row(lower,{mark,y,at.progress+at.progress_w-mark,14})};
}
constexpr Rect clear{188,190,100,16},slots_help{296,190,75,16};
constexpr Rect info{154,190,94,16},choices_help{252,190,61,16},back{317,190,54,16};
// Where the buttons' keys and words stand on the DS screen in English.
constexpr Rect clear_word{167,161,69,14},help_word{167,177,37,14},info_word{2,177,71,14};
// The buttons in the player's language: each is as wide as its word needs. `*_from` is the key and word on the DS screen.
struct Buttons {
    Rect clear=viewer_ability_cards::clear,help=slots_help,info=viewer_ability_cards::info,back=viewer_ability_cards::back;
    Rect clear_from=clear_word,help_from=help_word,info_from=info_word;
};
// The game's button is one gold on each row, enabled or not: everything else right of the key is the word.
// `english_last` is the English word's last column; the button is as much wider or narrower as the word is.
inline Rect word_place(const uint32_t* lower,Rect english,int english_last,int sample_x,int key){
    int last=key;
    for(int x=key+1;x<256 && x-last<=6;++x)for(int j=2;j<12 && last!=x;++j)
        if(px(lower,x,english.y+j)!=px(lower,sample_x,english.y+j))last=x;
    if(last==key || last>=254)return english;
    return {english.x,english.y,english.w+last-english_last,english.h};
}
// Whether the DS button at `word` still slides in or out: its round key is found, but not at its place yet. Its word is
// then partly off the screen.
inline bool sliding(const uint32_t* lower,Rect word){
    const int y=word.y;
    for(int x=word.x;x<=word.x+40 && x+11<256;++x){
        const uint32_t face=px(lower,x+2,y+5);
        if(px(lower,x,y+5)==0 && px(lower,x+11,y+5)==0 && px(lower,x+5,y)==0 && face!=0 &&
           px(lower,x+9,y+5)==face && px(lower,x+6,y+1)==face)return x!=word.x;
    }
    return false;
}
// Whether the DS button "R Ability Info" still slides in or out at the left edge: its gold (or its dark gold while it is
// not enabled) is there, its key not yet at its place. The Back button at the right moves with it, picture by picture.
inline bool info_sliding(const uint32_t* lower){
    const int y=info_word.y+5;
    if(px(lower,2,y)==0 && px(lower,16,y)==0 && px(lower,4,y)!=0)return false;
    for(int x=0;x<80;++x)if(px(lower,x,y)==0xe7a634 || px(lower,x,y)==0x715118)return true;
    return false;
}
// The DS Back button in full: its round key and its arrow (the DS help box covers both).
inline bool back_whole(const uint32_t* lower){
    return px(lower,235,4)==0 && px(lower,235,7)==0xffffef && px(lower,235,15)==0 && px(lower,248,13)==0x7d2c14;
}
inline Buttons buttons(const uint32_t* lower,bool chooser){
    Buttons b;
    b.help_from=word_place(lower,help_word,200,251,178);
    if(!chooser){
        b.clear_from=word_place(lower,clear_word,233,251,178);
        b.help.w+=b.help_from.w-help_word.w;b.help.x=slots_help.x+slots_help.w-b.help.w;
        b.clear.w+=b.clear_from.w-clear_word.w;b.clear.x=b.help.x-8-b.clear.w;
        return b;
    }
    b.info_from=word_place(lower,info_word,67,84,14);
    b.help=choices_help;
    b.help.w+=b.help_from.w-help_word.w;b.info.w+=b.info_from.w-info_word.w;
    // Three buttons share the card's width: longer words first take the room beside the Back arrow, then the margins.
    int over=b.info.w+b.help.w+b.back.w+8-(back.x+back.w-info.x);
    if(over>0){const int part=std::min(over,16);b.back.w-=part;over-=part;}
    if(over>0){b.info.w-=over/2;b.help.w-=over-over/2;}
    b.back.x=back.x+back.w-b.back.w;b.help.x=b.back.x-4-b.help.w;b.info.x=b.help.x-4-b.info.w;
    return b;
}
inline uint32_t key_at(int x,int y,bool chooser,const Buttons& b){
    if(b.help.contains(x,y))return DEV_BUTTON_Y;
    if(!chooser && b.clear.contains(x,y))return DEV_BUTTON_X;
    if(chooser && b.info.contains(x,y))return DEV_BUTTON_R;
    if(chooser && b.back.contains(x,y))return DEV_BUTTON_B;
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
            if(v!=fill)picture_limits::set_page_pixel(c,text_x+i,dest.y+j,v);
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
inline bool is_not_list_ground(uint32_t pixel) { return pixel != 0x1882cb; }

// The abilities of the marked set, from DS row 96 down, without the empty columns of `gap`.
inline void draw_learned_list(Canvas& canvas, const uint32_t* list, const LearnedArea& gap, int wide_x, bool is_in_one_column) {
    constexpr int wide_y = 88, first_column = 15, end_column = 255;
    // A list in one column has the accents of its first name in the row above; the game's own list has the heading there.
    const int rows_above = is_in_one_column ? 1 : 0;
    const int first_row = viewer_ability_list::top - rows_above;
    const int row_count = viewer_ability_list::height - first_row;
    const Rect left_part{first_column, first_row, gap.cut - first_column, row_count};
    const int next = gap.cut + gap.skip;
    const Rect right_part{next, first_row, end_column - next, row_count};
    viewer_shop_cards::ink(list, canvas, left_part, wide_x, wide_y - rows_above, is_not_list_ground);
    viewer_shop_cards::ink(list, canvas, right_part, wide_x + left_part.w, wide_y - rows_above, is_not_list_ground);
}

inline void back_ink(const uint32_t* lower,Canvas& c,Rect pill){
    viewer_shop_cards::ink(lower,c,{230,3,23,14},pill.x+(pill.w-23)/2,pill.y+1,[](uint32_t v){
        return v==0 || v==0xffffef || v==0x6d6d5d || v==0xaeae96 ||
               v==0x7d2c14 || v==0xc75d24 || v==0xdf7d14 || v==0xbe6514;
    });
}
// What the DS box over the top of the choices covers, whenever it was already open before them: the name of the slot they
// are for, and the Back button's face. The marked slot's name also stands under CATEGORY on the upper screen, in the same
// letters with the same icon (one column further left); Back has the same place on every page of the Unit Menu.
struct Kept {
    static constexpr int screen=256;
    std::vector<uint32_t> name,back; // whole DS screens for the drawing code, only their own part filled in
    void see_name(const uint32_t* upper){
        name.assign(screen*192,0x08b2b2);
        for(int y=73;y<88;++y)std::copy_n(upper+y*screen+8,130,name.begin()+y*screen+8);
    }
    void see_back(const uint32_t* lower){
        if(!back_whole(lower))return;
        back.resize(screen*192);
        for(int y=3;y<17;++y)std::copy_n(lower+y*screen+230,23,back.begin()+y*screen+230);
    }
    void draw_name(Canvas& c) const{
        if(!name.empty())viewer_shop_cards::ink(name.data(),c,{8,73,129,15},12,24,[](uint32_t v){return v!=0x08b2b2;});
    }
    void draw_back(Canvas& c,Rect pill) const{back_ink(back.data(),c,pill);}
};
// The bar beside a list of more than five entries. The names keep their place, and the AP and MASTER marks move to the
// left for it. The game's bar becomes `rows` long: as long as our list, which has rows of two lines.
constexpr int columns_for_bar = 11;
inline void draw_scroll_bar(Canvas& canvas, const uint32_t* lower, const ListColumns& at, int x, int y, int rows,
                            Layout* hits) {
    const auto pixel_at = [&](int column, int row) { return px(lower, column, row); };
    viewer_scroll_bar::draw(pixel_at, at.bar, canvas, x, y, rows, viewer_scroll_bar::blue);
    if (hits) {
        constexpr int touch_rows = 10; // an arrow and a little more, as beside Ability Info
        hits->map({at.bar.x, at.bar.y, at.bar.w, touch_rows}, x, y);
        hits->map({at.bar.x, at.bar.y + at.bar.h - touch_rows, at.bar.w, touch_rows}, x, y + rows - touch_rows);
    }
}
inline bool render(Canvas& c,Layout& hits,std::vector<uint32_t>& scratch,const uint32_t* upper,
                   const uint32_t* lower,const viewer_fitting_room::Tracker& t,
                   const viewer_law::Assets& assets,const viewer_jobs::UnitMenuState& page,bool input,
                   bool show_chooser_header=true,Buttons* places=nullptr,const ListColumns& at=english_list,const Kept* kept=nullptr){
    using Page=viewer_jobs::UnitMenuPage;
    bool chooser=page.page==Page::ability_choices;
    if((!chooser && page.page!=Page::ability_slots) || !upper || !landed(lower,chooser,at) ||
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
    const bool has_bar=chooser && page.length>5;
    const int rows_end=has_bar?left_end-columns_for_bar:left_end;
    constexpr int names_x=11;
    struct Row {Rect name,progress;int x=names_x,y=0;bool wraps=false;};
    std::array<Row,5> rows{};
    int bottom=chooser?45:29;
    // A first-visit hint throws two black rows (70 and 71) over the top of the first slot: it is read from below them, and
    // the one row of its icon that lies under them comes from the second slot, which has the same icon.
    const bool shaded=!chooser && px(lower,140,70)==0 && px(lower,200,70)==0;
    for(int i=0;i<visible_rows;++i){
        int sy=(chooser?89:70)+16*i;
        auto& r=rows[i];
        if(chooser){
            const auto row=list_row(lower,sy,at);
            r.name=row.name;r.progress=row.progress;
            // The round mark of the chosen row begins a column further left than the others. The letters stay in place.
            if(r.name.x==at.name+1)r.x=names_x-1;
        }
        else r.name=shaded && i==0?trim_row(lower,{134,sy+2,119,14}):trim_row(lower,{134,sy,119,16});
        const int name_columns=r.x+r.name.w-names_x,room=rows_end-17;
        r.wraps=r.progress.w && name_columns+r.progress.w+5>room;
        // Some very long chooser labels need the complete native pane. Let the
        // caller retain native control in this case rather than cutting a name.
        if(name_columns>room)return false;
        r.y=bottom;bottom+=16+(r.wraps?13:0);
    }
    box(c,4,8,left_end-4,std::max(99,bottom-5),0x123449,0x68c3ce,0x1c969e);
    viewer_fitting_cards::page_sprite(c,assets.page_art,viewer_shop::sprite_abilities_1,11,13);
    viewer_fitting_cards::page_sprite(c,assets.page_art,viewer_shop::sprite_abilities_2,43,13);
    if(chooser && show_chooser_header)viewer_shop_cards::ink(lower,c,{at.name,57,130,15},11,24,row_ink);
    else if(chooser && kept)kept->draw_name(c);
    for(int i=0;i<visible_rows;++i){
        const auto& r=rows[i];
        int rh=16+(r.wraps?13:0);
        if(page.row==page.first+i)viewer_clan::rounded(c,8,r.y,rows_end-13,rh-1,4,0x2cefb6);
        const bool under=shaded && i==0;
        viewer_shop_cards::ink(lower,c,r.name,r.x,r.y+(under?2:0),row_ink);
        if(under)viewer_shop_cards::ink(lower,c,{r.name.x,87,std::min(28,r.name.w),1},11,r.y+1,row_ink);
        viewer_shop_cards::ink(lower,c,r.progress,rows_end-6-r.progress.w,r.y+(r.wraps?13:0),row_ink);
        if(input){
            const int sx=chooser?50:137,sy=(chooser?88:70)+16*i,w=rows_end-13;
            // Each screen pixel maps inside the native row, including its
            // enlarged right edge and an optional second line for a long name.
            for(int dy=0;dy<rh-1;dy+=15)for(int dx=0;dx<w;dx+=256-sx)
                hits.map({sx,sy,std::min(256-sx,w-dx),std::min(15,rh-1-dy)},8+dx,r.y+dy);
        }
    }
    if(has_bar){
        const int bar_y=rows[0].y;
        draw_scroll_bar(c,lower,at,left_end-15,bar_y,bottom-1-bar_y,input?&hits:nullptr);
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
    viewer_jobs_cards::text(c,d,275,9,std::string(d.word(viewer_words::level))+" "+std::to_string(t.unit.level),0xf3c773);
    viewer_jobs_cards::right(c,d,370,9,std::string(d.word(viewer_words::exp))+" "+std::to_string(t.unit.exp),0xf3c773);
    viewer_jobs_cards::meter(c,324,25,44,t.unit.exp,100,0xf3aa32);
    int x=card_x+4;
    box(c,x,37,375-x,33,0x00656d,0x53cecb,0x08b2b2);
    auto category_ink=[](uint32_t v){return v!=0x08b2b2;};
    viewer_shop_cards::ink(upper,c,{14,63,65,8},x+7,41,category_ink);
    // French has a wider word, which begins on the round mark, and accents one row above both headings.
    auto category_word=[](uint32_t v){return v==0xfbf39a || v==0x004982 || v==0x008aaa;};
    viewer_shop_cards::ink(upper,c,{10,62,4,9},x+3,40,category_word);
    viewer_shop_cards::ink(upper,c,{14,62,65,1},x+7,40,category_word);
    viewer_shop_cards::ink(upper,c,{8,73,180,15},x+7,52,category_ink);
    viewer_shop_cards::ink(upper,c,{216,53,39,18},333,44,[](uint32_t v){
        return v!=0x00598a && v!=0x08b2b2 && v!=0x000830 && v!=0x38f3fb;
    });
    box(c,x,74,375-x,113,0x0c3469,0x549acf,0x1882cb);
    viewer_shop_cards::ink(upper,c,{17,89,61,7},x+7,78,is_not_list_ground);
    viewer_shop_cards::ink(upper,c,{17,88,61,1},x+7,77,[](uint32_t v){return v==0x083079;});
    const int dx=x+6;
    draw_learned_list(c,list,gap,dx,list==scratch.data());
    const auto b=buttons(lower,chooser);
    if(places)*places=b;
    if(chooser){
        pill(c,lower,b.info,b.info_from,84,177);
        pill(c,lower,b.help,b.help_from,251,177);
        // The original Back pill is taller than the two footer pills. Mask
        // just its medallion and arrow; copying the gold would leave a block
        // through the outline of the new pill.
        viewer_shop_cards::button_body(c,b.back.x,b.back.y,b.back.w);
        if(kept && !kept->back.empty())kept->draw_back(c,b.back);
        else if(back_whole(lower))back_ink(lower,c,b.back);
        else viewer_clan::draw_badge(c,d,b.back.x+(b.back.w-12)/2,b.back.y+2,"B"); // not seen yet: its key alone
    }else{
        pill(c,lower,b.clear,b.clear_from,251,161);
        pill(c,lower,b.help,b.help_from,251,177);
    }
    return true;
}
}
