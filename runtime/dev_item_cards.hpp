#pragma once
#include "dev_window_clan.hpp"
#include "dev_item_ability_panel.hpp"
#include "dev_item_kind_bar.hpp"
#include "dev_item_pages.hpp"
#include "dev_jobs_table.hpp"
#include "dev_list_with_jobs.hpp"
#include "dev_page_dissolve.hpp"
#include "dev_scroll_bar.hpp"
#include "dev_element_sign.hpp"
#include "dev_text_baseline.hpp"
#include "dev_shop_cards.hpp"
#include "dev_message_layer.hpp"
#include "dev_picture_limits.hpp"
#include "dev_prompt_motion.hpp"
#include "dev_unit_pages.hpp"

namespace viewer_item_cards {
// Lower-screen columns here are the game's own DS columns in the corrected 16:9 picture (runtime/
// dev_wide_clip.hpp, tools/prepare_dev_soft3d_source.py). The Item List's 3D-drawn panels, text, icons and
// room floor right of the screen centre arrive one column further right than in the old picture these
// cards were first measured on (EQUIPPED numbers 162 -> 163, scroll bar 228 -> 229, tab strip 129 -> 130);
// everything left of the centre stays. A copy that spans the centre now shows the DS columns the old
// picture squeezed out.
using viewer_clan::Rect;
using viewer_clan::width;
using Canvas=std::vector<uint32_t>;
using Screen=const uint32_t*;
enum class Page { none,list,jobs,abilities,help,hint,sort };

enum class Owner { unknown,item_list,roster,equipment };
constexpr int pixels=256*192;
// Whose picture it is, from the parts of the menu's pages that are open (dev_unit_pages.hpp). Opened once, the list stays
// allocated behind the roster and behind every other page, with only 3 in +0x78; it has bit 4 from its first picture
// (2465, 3115) to its last, but not while Item Info (R) is over it. Change Equipment uses the same list for its inventory.
inline Owner menu_owner(const uint8_t* ram){
    const viewer_shop::Ram r{ram};
    if(!ram)return Owner::unknown;
    namespace pages=viewer_unit_pages;
    const auto parts=pages::read(r);
    if(parts.ok){
        // The button line changes from the equipment's (0x20) to the menu's (0x23) on the way back. The list stays drawn
        // and active during its first-use hint and sort question even though its selection loses focus.
        const bool menu=r.u32(0x021326d4)==0 && parts.line[pages::page_line]==0x23;
        if(pages::items(r,parts).open)return Owner::item_list;
        if(!menu && parts.open(pages::gear_slots))return Owner::equipment;
        return parts.strange?Owner::unknown:Owner::roster;
    }
    // Another menu with the same list: only while it is up.
    const auto list=viewer_parts::find(r,pages::places[pages::item_list].type);
    return list.up?Owner::item_list:Owner::unknown;
}
struct ItemDialog {
    Page page=Page::none;
    bool settled=false;
    int cursor=-1;
    bool inspected=false;
    bool closing=false;
};
// The Item List's own widget, on the standalone page and on Equipment's.
inline bool item_list_open(const viewer_shop::Ram& r){
    return viewer_parts::has_part(r,viewer_unit_pages::places[viewer_unit_pages::item_list].type);
}
// The Item List owns a first-visit instruction and a two-choice sort prompt.
// Its Ability Help uses the same message box with a different mode. A live
// node identifies the dialog before its text appears and throughout Back.
inline ItemDialog item_dialog(const uint8_t* ram){
    const viewer_shop::Ram r{ram};
    const uint32_t manager=r.u32(0x021299ec);
    if(manager%4 || !r.ok(manager,4))return {};
    const uint32_t modal=r.u32(0x021299f0);
    uint32_t node=r.u32(manager),previous=0;
    ItemDialog found;
    // The game sizes a message box to its words, so another language's has another width and height: both boxes stand
    // at row 16 in the middle of the screen, over the Item List.
    const bool list=item_list_open(r);
    const auto in_place=[&](uint32_t box){
        const int x=r.u16(box+0x10),w=r.u16(box+0x14);
        return list && r.u16(box+0x12)==16 && std::abs(2*x+w-256)<=2;
    };
    for(unsigned count=0;node;++count){
        // Verify the entire doubly-linked list before trusting any match.
        if(count>=128 || node%4 || !r.ok(node,8) || r.u32(node)!=previous)return {};
        if(r.ok(node,0x358) && r.u32(node+0x274)==node){
            const auto mode=r.u32(node+0x270),phase=r.u32(node+0x288);
            const auto choices=r.u8(node+0x318);
            const auto first=r.u16(node+0x320),second=r.u16(node+0x322);
            ItemDialog match;
            // Answer slots are allocated by the message manager. The same
            // sort question used 3/4 directly and 12/13 after Equipment.
            // Its English box is 233x72 at (11,16) in both entry routes.
            if((mode==0x166 || mode==0x176 || mode==0x170) && choices==2 &&
               first!=0xffff && second!=0xffff && first!=second &&
               in_place(node)){
                match.page=Page::sort;
                const int row=r.u16(node+0x31c);
                if(phase==7 && mode==0x176 && modal==node && row<2){
                    match.settled=true;match.cursor=row;
                }
            }else if((mode==0x106 || mode==0x100) && !choices && first==0xffff && second==0xffff &&
                     modal!=node && r.u32(node+0x350)==1 &&
                     in_place(node)){
                // The first-use sort hint: in English a 158x24 message at (49,16).
                // Its texts have runtime slots (+354 on: one in English, two in the two
                // lines of Spanish), which change after another menu uses the message
                // manager and are freed on Back.
                match={Page::hint,phase==2 && mode==0x106 && r.u16(node+0x354)!=0xffff};
            }
            if(match.page!=Page::none){
                match.closing=phase>=3 && phase!=7;
                if(found.page!=Page::none)return {};
                found=match;
            }
        }
        previous=node;node=r.u32(node+4);
    }
    found.inspected=true;return found;
}
inline uint32_t at(Screen s,int x,int y){return picture_limits::ds_pixel(s,x,y);}
inline bool glyph(uint32_t p){return p==0x1c243c || p==0xcfe7df;}
// The name of an item that is being moved: A picks it up, Up and Down carry it along, A puts it down. Its icon and
// numbers keep their colours.
inline bool picked(uint32_t p){return p==0x1c1400 || p==0xcf7900;}
inline bool glyph_or_sign(uint32_t p){return glyph(p) || viewer_element_sign::is_sign(p);}
inline bool name_ink(uint32_t p){return glyph(p) || picked(p);}
inline bool pointer(uint32_t p){return p==0xff8600 || p==0xdf4500 || p==0xffcf55 || p==0xffffa6;}
inline bool any(Screen s,Rect area,bool (*predicate)(uint32_t)){
    for(int y=area.y;y<area.y+area.h;++y)for(int x=area.x;x<area.x+area.w;++x)
        if(predicate(at(s,x,y)))return true;
    return false;
}
using viewer_jobs_table::JobPalette;
using viewer_jobs_table::job_palette;
inline bool roster_floor(Screen lower){
    return at(lower,117,164)==0x517155 && at(lower,152,169)==0x597d61 && at(lower,217,160)==0x517155;
}
inline bool roster(Screen upper,Screen lower){
    // A roster has equipment and learned abilities on the upper plane, and
    // the floor where the item list footer would otherwise appear below.
    return viewer_shop::close_to(at(upper,226,46),0x2c65be) &&
           viewer_shop::close_to(at(upper,241,132),0x089e9e) &&
           roster_floor(lower);
}
inline int list_slide(Screen lower){
    // The translucent face changes color over each roster tile during the
    // slide. Its opaque outline and deep blue heading retain their geometry.
    // The heading is a band of ten rows, from y+3 on in English, y+2 in Spanish; of six from y+4 in French.
    for(int y=23;y<187;++y){
        if(at(lower,30,y-1)!=0x0c0c24 || at(lower,90,y-1)!=0x0c0c24 || at(lower,230,y-1)!=0x0c0c24)continue;
        if(at(lower,30,y+5)!=0x0c1c86 || at(lower,90,y+5)!=0x0c1c86)continue;
        if(viewer_shop::close_to(at(lower,30,y),0x71baeb,26) &&
           viewer_shop::close_to(at(lower,230,y),0x71baeb,26))return y-23;
    }
    return -1;
}
// Item Info comes in from the right and goes back there. Its colours are right ten columns before it is in place; read
// then, the numbers are cut (4540). At rest its rim is on column 103.
inline bool info_in_place(Screen lower){
    return viewer_shop::item_info(lower) && at(lower,103,80)==0x0c0c24 && viewer_shop::close_to(at(lower,104,80),0x34beff);
}
inline bool description_in_place(Screen s,int drop=0,uint32_t rim=0x140c0c){
    return at(s,5,113+drop)==rim && at(s,127,113+drop)==rim && at(s,249,113+drop)==rim;
}
// The page with its description where English has it: where the list panel is `drop` rows taller, everything from the
// panel's end down to the (B) button moves up by as much. The button stands on row 173 in every language. The readers
// below then need one set of places.
inline void level(Canvas& page,int drop){
    if(drop<=0)return;
    constexpr int button=173;
    std::copy(page.begin()+(110+drop)*256,page.begin()+button*256,page.begin()+110*256);
    std::fill(page.begin()+(button-drop)*256,page.begin()+button*256,0);
}
// The bar with the categories comes in from above and rests with its lower rim on row 20 (dimmed for the hint: 0x080404).
// The hint's box is open before it rests: the rim is found left and right of the box, and `clear` says that the box does
// not cover its middle, so that the bar can be copied.
inline bool is_rim_free_of_box(Screen lower,int rim_row,uint32_t rim_colour){
    constexpr uint32_t icon_shadow = 0x000000; // the chosen icon stands higher than the others and throws it on the rim
    for (const int x : {64, 110, 127}) {
        const uint32_t pixel = at(lower, x, rim_row);
        if (pixel != rim_colour && pixel != icon_shadow) {
            return false;
        }
    }
    return true;
}
inline int bar_rim(Screen lower,bool* clear=nullptr){
    for(int y=20;y>=4;--y)for(uint32_t rim:{0x080404u,0x140c0cu}){
        bool all=true;
        for(int x:{24,30,225,232})all&=at(lower,x,y)==rim;
        if(!all)continue;
        if(clear)*clear=is_rim_free_of_box(lower,y,rim);
        return y;
    }
    return -1;
}
// Where the bar and the description's panel are while the page comes in: the row of the bar's lower rim (20 at rest)
// and how many rows the panel is under its place (it rests up to two rows lower in some languages); -1: not there.
struct WayIn {
    int rim=-1,under=-1;bool dim=false;
    int low()const{return std::max(0,under-2);}
    bool moving()const{return rim>=0 && (rim<20 || low()>0);}
};
inline WayIn way_in(Screen lower){
    WayIn way;way.rim=bar_rim(lower);
    way.dim=way.rim>=0 && at(lower,24,way.rim)==0x080404;
    for(int y=113;y<176 && way.under<0;++y)if(description_in_place(lower,y-113,way.dim?0x080404:0x140c0c))way.under=y-113;
    return way;
}
// How many rows lower the list's panel ends than in English, or -1. The panel is see-through: behind some units the
// roster shines through its last row in another shade (0x344582 where 0x203886 is expected, the ninth of nine units,
// Dec 22). The outline under that row is opaque and stands still while the description still comes up from below.
inline int panel_drop(Screen lower,bool dim=false){
    if(const int d=viewer_shop::item_list_drop(lower,dim?0x0c183c:0x203886);d>=0)return d;
    for(int d=0;d<=4;++d){
        bool all=true;
        for(int x:{20,64,127,230})all&=at(lower,x,111+d)==(dim?0x040410u:0x0c0c24u);
        if(all)return d;
    }
    return -1;
}
// The Item List at rest, for a page that memory says is its own: from the opaque outlines only, never from the face.
// No message box covers its heading.
inline bool at_rest(Screen lower){
    const auto box=[&](int x,int y){return at(lower,x,y)==0x247d86;};
    const int drop=panel_drop(lower);
    return list_slide(lower)==0 && bar_rim(lower)==20 && drop>=0 && description_in_place(lower,drop) && !box(70,39) && !box(128,30) &&
           viewer_shop::close_to(at(lower,251,12),0xe7a634) && viewer_shop::close_to(at(lower,8,12),0) && viewer_shop::close_to(at(lower,247,12),0);
}
inline bool opening_row(Screen lower,int y){
    // The footer slides horizontally over the incoming list at native y=176.
    // Wait for the entire row (including its icon) to clear that foreground.
    return y>=0 && y+16<=176 && any(lower,{46,y,109,16},name_ink) &&
           any(lower,{163,y,65,16},[](uint32_t p){return p==0xcff7f7;});
}
inline int selected_row(Screen s){
    for(int row=0;row<4;++row)if(any(s,{19,39+row*18,11,16},pointer))return row;
    return -1;
}
inline Rect message_box(Screen lower){
    // Hint, sort and ability help share the same message backing. Find its
    // extent instead of assuming that all localized messages have one width.
    bool seed=false;
    for(int y=8;y<42 && !seed;y+=4)for(int x=8;x<252 && !seed;x+=12)
        seed=at(lower,x,y)==0x247d86;
    if(!seed)return {};
    int l=256,r=-1,t=112,b=-1,count=0;
    for(int y=3;y<112;++y)for(int x=2;x<254;++x)if(at(lower,x,y)==0x247d86){
        l=std::min(l,x);r=std::max(r,x);t=std::min(t,y);b=std::max(b,y);++count;
    }
    return count>500 && r-l>50 && b-t>12?Rect{l,t,r-l+1,b-t+1}:Rect{};
}
inline bool message_text(Screen lower,Rect box){
    int ink=0,first=256,last=-1;
    for(int y=box.y+1;y<box.y+box.h-1;++y)for(int x=box.x+2;x<box.x+box.w-2;++x)
        if(at(lower,x,y)==0xcfe7df){++ink;first=std::min(first,x);last=std::max(last,x);}
    return ink>=12 && last-first>=12;
}
struct Painter {
    Canvas& c;
    viewer_clan::Layout& hits;
    const viewer_law::Assets* assets;
    static constexpr uint32_t brown=0x563323,gold=0xffe5a6;
    void text(int x,int y,const std::string& s,bool light=false){
        viewer_clan::label(c,{assets},x,y,s,light?0x452620:0xf1d798,light?0x793b29:0xd5b576,light?gold:brown);
    }
    const char* word(viewer_words::Word w)const{return viewer_clan::DrawData{assets}.word(w);}
    std::string stat(int i,const char* sign,int value)const{
        return std::string(viewer_shop_cards::stat_word({assets},i))+sign+std::to_string(value);
    }
    // A heading over a column of numbers: English at its fixed place, other words with the same right end.
    void column(int x,viewer_words::Word w){
        const viewer_clan::DrawData d{assets};
        text(x+viewer_shop_cards::advance(d,viewer_words::places[w].english)-viewer_shop_cards::advance(d,d.word(w)),51,d.word(w),true);
    }
    void line(int x,int y,int w){viewer_clan::band(c,x,y,w,1,0xc39f66);viewer_clan::band(c,x,y+1,w,1,0xf2dca1);}
    // Preserve original stylus semantics throughout a wider or taller hit.
    void map(Rect src,int x,int y,int w,int h){
        if(src.w<=0 || src.h<=0)return;
        for(int j=0;j<h;j+=src.h)for(int i=0;i<w;i+=src.w)
            hits.map({src.x,src.y,std::min(src.w,w-i),std::min(src.h,h-j)},x+i,y+j);
    }
    template<class F>void mask(Screen s,Rect r,int dx,int dy,F color){
        for(int j=0;j<r.h;++j)for(int i=0;i<r.w;++i){
            const int ink=color(at(s,r.x+i,r.y+j));
            if(ink>=0)picture_limits::set_page_pixel(c,dx+i,dy+j,static_cast<uint32_t>(ink));
        }
    }
    void letters(Screen s,Rect r,int x,int y,bool light){
        mask(s,r,x,y,[=](uint32_t p)->int{
            if(p==0x1c243c || p==0x001c2c)return light?0x623a2e:0xdcc08a;
            if(p==0xcfe7df || p==0xcff7f7)return light?gold:brown;
            if(p==0x1c1400)return light?0x4a1c08:0xdcc08a;
            if(p==0xcf7900)return light?0xffa61c:brown;
            return -1;
        });
    }
    // An item's name in the list: the accent on a capital letter stands two rows above the line.
    void name(Screen s,int sy,int w,int x,int y,bool light){letters(s,{46,sy-2,w,18},x,y-2,light);}
    // The list has blue ground behind an item's picture. Only blue that is connected with the picture's border is ground:
    // blue inside an outline, as in a bottle, belongs to the picture.
    static bool is_list_ground(uint32_t pixel) {
        const int red = static_cast<int>(pixel >> 16 & 255);
        const int green = static_cast<int>(pixel >> 8 & 255);
        const int blue = static_cast<int>(pixel & 255);
        return blue > red + 40 && blue > green + 9 && red >= 32 && green >= 43 && blue >= 110;
    }

    // Copies the picture of an item from the row of the list that begins on `row_y`. The picture is 16 pixels high and
    // begins there in English, but one row higher in French and Spanish, so 17 rows are looked at.
    void icon(Screen lower_screen, int source_x, int row_y, int to_x, int to_y) {
        constexpr int columns = 16, rows = 17;
        const int source_y = row_y - 1;
        std::array<bool, columns * rows> is_ground{};
        std::vector<int> to_visit;
        const auto visit = [&](int column, int row) {
            if (column < 0 || column >= columns || row < 0 || row >= rows) {
                return;
            }
            const int place = row * columns + column;
            if (!is_ground[place] && is_list_ground(at(lower_screen, source_x + column, source_y + row))) {
                is_ground[place] = true;
                to_visit.push_back(place);
            }
        };
        for (int column = 0; column < columns; ++column) {
            visit(column, 0);
            visit(column, rows - 1);
        }
        for (int row = 0; row < rows; ++row) {
            visit(0, row);
            visit(columns - 1, row);
        }
        while (!to_visit.empty()) {
            const int column = to_visit.back() % columns, row = to_visit.back() / columns;
            to_visit.pop_back();
            visit(column - 1, row);
            visit(column + 1, row);
            visit(column, row - 1);
            visit(column, row + 1);
        }
        for (int place = 0; place < columns * rows; ++place) {
            const int column = place % columns, row = place / columns;
            if (!is_ground[place]) {
                picture_limits::set_page_pixel(c, to_x + column, to_y - 1 + row,
                                               at(lower_screen, source_x + column, source_y + row));
            }
        }
    }
    // On the DS, left and right change the kind of item only in the list. While Item Info is open they do nothing, so the
    // two arrows are left out of our heading there.
    void header(Screen s,bool with_arrows=true){
        namespace bar=viewer_kind_bar;
        const bar::KindBar kinds(s);
        constexpr int left_shift=18,name_shift=22,right_shift=105; // from the DS columns to the card's
        letters(s,{bar::name_begin,5,bar::name_end-bar::name_begin,14},bar::name_begin+name_shift,24,true);
        copy_kind_bar_parts(s,kinds,kinds.first_icon(),bar::icons_end,right_shift);
        if(with_arrows){
            copy_kind_bar_parts(s,kinds,0,bar::left_arrow_end,left_shift);
            copy_kind_bar_parts(s,kinds,bar::right_arrow_begin,bar::ds_width,right_shift);
            map({0,2,18,16},17,20,24,22);
            map({236,2,20,16},341,20,24,22);
        }
        if(kinds.has_icons()){
            const int icons_width=bar::icons_end-kinds.first_icon();
            map({kinds.first_icon(),2,icons_width,16},kinds.first_icon()+right_shift,20,icons_width,22);
        }
    }
    // Arrows and icons go onto the card without the game's bar behind them.
    void copy_kind_bar_parts(Screen screen, const viewer_kind_bar::KindBar& kinds, int first_x, int end_x, int shift) {
        constexpr int card_top = 19;
        for (int y = 0; y <= viewer_kind_bar::lower_rim_row; ++y) {
            for (int x = first_x; x < end_x; ++x) {
                if (kinds.is_part(x, y)) {
                    picture_limits::set_page_pixel(c, x + shift, card_top + y, at(screen, x, y));
                }
            }
        }
    }
    // The Help button at the right end of the footer. It is as wide as its word: "Informations" in French is 35 columns
    // longer than "Help". The right end stays where it is.
    struct HelpButton {
        static constexpr int ds_x = 167; // the round (Y)
        int ds_columns = 36;             // the button and the word "Help"
        int x = 302;
        int width = 68;
    };
    static HelpButton help_button(Screen lower_screen) {
        constexpr Rect word{181, 177, 74, 13};
        constexpr int free_columns_behind_word = 2;
        HelpButton button;
        for (int column = word.x; column < word.x + word.w; ++column) {
            if (!any(lower_screen, {column, word.y, 1, word.h}, glyph)) {
                continue;
            }
            const int columns = column + 1 + free_columns_behind_word - HelpButton::ds_x;
            const int more = std::max(0, columns - button.ds_columns);
            button.ds_columns += more;
            button.width += more;
            button.x -= more;
        }
        return button;
    }
    void pill(Screen s,bool help,int x,int w){
        const int sx=help?HelpButton::ds_x:2,sy=help?177:178,h=help?13:12;
        int sw=help?help_button(s).ds_columns:76;
        if(!help){ // longer words in other languages: the pill grows with them
            // Only as far as the game's button goes (its lower rim, row 189): while the page comes in, the description's last
            // line stands on the same rows right beside it (Spanish, 3022-3023).
            int last=sx+sw-1,end=last;
            for(int col=last+1;col<151;++col)if(at(s,col,189)==at(s,60,189))end=col;
            for(int col=last+1;col<=end && col-last<=6;++col)if(any(s,{col,sy,1,h},glyph))last=col;
            const int more=last-(sx+sw-1);
            sw+=more;w+=more;
        }
        if(help){
            if(at(s,172,177)!=0 || at(s,169,182)!=0xffffef || at(s,176,181)!=0xffffef)return;
        }else if(at(s,4,179)!=0xffffef || at(s,20,179)!=0xffffef || at(s,2,179)!=0 || at(s,18,179)!=0)return;
        viewer_clan::rounded(c,x,184,w,15,6,0x714114);
        viewer_clan::rounded(c,x+1,185,w-2,13,5,0xe7a634);
        for(int j=0;j<h;++j)for(int i=0;i<sw;++i){
            const uint32_t p=at(s,sx+i,sy+j);
            const bool button=help?sx+i<=178:sx+i<=32;
            if(glyph(p) || (button && (p==0 || p==0xffffef || p==0xaeae96 || p==0x6d6d5d)))
                picture_limits::set_page_pixel(c,x+(w-sw)/2+i,185+j,p);
        }
        map({sx,178,sw,12},x,184,w,15);
    }
    void footer(Screen s,bool info){
        pill(s,false,15,97);
        if(info){
            const HelpButton button=help_button(s);
            pill(s,true,button.x,button.width);
        }else viewer_clan::clan_back_pill(s,c,hits);
    }
    void rows(Screen s){
        const int w=190;
        viewer_clan::card(c,12,47,w,132);
        viewer_clan::rounded(c,15,50,w-6,126,3,0xa55e40);
        text(19,51,word(viewer_words::name),true);
        column(102,viewer_words::worn);column(164,viewer_words::held);
        viewer_clan::band(c,17,68,w-10,1,0xce9363);
        for(int i=0;i<4;++i){
            const int sy=39+i*18,dy=73+i*22;
            if(!any(s,{46,sy,109,16},name_ink))continue;
            if(any(s,{19,sy,11,16},pointer))viewer_clan::rounded(c,17,dy-1,w-13,17,2,0xc97445);
            icon(s,30,sy,19,dy);
            name(s,sy,110,37,dy,true);
            letters(s,{163,sy,29,16},127,dy,true);letters(s,{199,sy,29,16},158,dy,true);
            map({19,sy,206,16},17,dy-1,w-15,18);
        }
        bool scroll=false;
        for(int yy=37;yy<109;++yy)if(at(s,234,yy)==0xf7961c || at(s,234,yy)==0x00ffff)scroll=true;
        if(scroll){
            const int bar_x=viewer_scroll_bar::left_column(s,43,229);
            mask(s,{bar_x,37,12,73},187,72,[](uint32_t p)->int{
                const int r=p>>16,g=(p>>8)&255,b=p&255;
                return (r>160 && g>68 && b<95) || (r<25 && g>120 && b>175) || p==0x143c55?static_cast<int>(p):-1;
            });
            map({bar_x,37,12,73},187,72,12,73);
        }
    }
    // The lines follow each other every 14 rows, but stand a row or so lower in their panel in French. A cut at fixed
    // rows went through p, g and commas there, and their last row was drawn as words of its own on the next line.
    // The cut with the fewest letters through it; the letters keep their rows on the card.
    static int line_cut(Screen s,Rect area){
        int best=0,least=1<<30;
        for(int d:{0,1,-1,2,-2}){
            int cut=0;
            for(int y=area.y+d;y<=area.y+area.h+d && y<192;y+=14)for(int x=area.x;x<area.x+area.w;++x)
                cut+=glyph(at(s,x,y)) && glyph(at(s,x,y-1));
            if(cut<least){least=cut;best=d;}
        }
        return best;
    }
    int wrap(Screen s,Rect area,int left,int y,int right,bool has_sign=false){
        bool (*const is_ink)(uint32_t)=has_sign?glyph_or_sign:glyph;
        // A word includes its outline. Leave the native glyphs and their
        // lettering intact when the narrower card changes a line break.
        // A word across the screen centre is one column wider than in the old 16:9 picture, which left
        // out DS column 128 (runtime/dev_wide_clip.hpp). Its line may end one column later, so the
        // approved line breaks stay ("... the perfect focus / for a mage's magickal energies.").
        const int cut=line_cut(s,area);
        int x=left,limit=right;
        int first_baseline=-1; // of the first line, from the top of its cut
        for(int sy=area.y+cut;sy<area.y+cut+area.h;sy+=14){
            const int h=std::min(14,area.y+cut+area.h-sy);
            const int baseline = viewer_text_baseline::find(s, area.x, sy, area.w, h);
            if (first_baseline < 0 && baseline >= 0) {
                first_baseline = baseline - sy;
            }
            const int lower_by = baseline < 0 ? 0 : std::clamp(first_baseline - (baseline - sy), -2, 2);
            int first=-1,last=-1;
            for(int col=area.x;col<=area.x+area.w+3;++col){
                if(col<area.x+area.w && any(s,{col,sy,1,h},is_ink)){if(first<0)first=col;last=col;}
                if(first<0 || col-last<3)continue;
                const int w=last-first+1;
                if(first<=128 && last>=128)limit=right+1;
                if(x>left && x+w>limit){x=left;y+=14;limit=right+(first<=128 && last>=128);}
                if(y+h>179)return y;
                letters(s,{first,sy,std::min(w,limit-x),h},x,y+cut+lower_by,false);
                if(has_sign)sign(s,{first,sy,std::min(w,limit-x),h},x,y+cut+lower_by);
                x+=w+3;first=-1;
            }
        }
        return y+14;
    }
    void sign(Screen s, Rect from, int x, int y) {
        mask(s, from, x, y, [](uint32_t p) {
            return viewer_element_sign::is_sign(p) && !glyph(p) ? static_cast<int>(p) : -1;
        });
    }
    // The first line, "Broadsword (2-H) / * Earth": the sign stands in the only wide space between two words.
    void sign_between_words(Screen s, Rect line, int x, int y) {
        int last_letter = -1;
        for (int i = 0; i < line.w; ++i) {
            if (!any(s, {line.x + i, line.y, 1, line.h - 1}, glyph)) {
                continue;
            }
            const int first = last_letter + 1, columns = i - first;
            if (last_letter >= 0 && columns > viewer_element_sign::widest_word_space) {
                sign(s, {line.x + first, line.y, columns, line.h}, x + first, y);
            }
            last_letter = i;
        }
    }
    void description(Screen lower,const viewer_shop::Item& item){
        const int selected=selected_row(lower);
        if(selected>=0){
            const int sy=39+18*selected;
            icon(lower,30,sy,208,48);name(lower,sy,113,228,48,false);
        }else if(item.ok)text(209,48,item.name);
        letters(lower,{4,113,161,16},208,65,false);
        sign_between_words(lower,{4,113,161,16},208,65);
        line(208,81,153);
        int end=85;
        if(item.ok && item.effect){
            // Effect and flavor occupy separate lines on the original page.
            // A new wrap must never attach the next sentence to "Remove Doom".
            end=wrap(lower,{6,130,246,14},209,end,366,true);
            end=wrap(lower,{6,144,246,28},209,end,366);
        }else end=wrap(lower,{6,130,246,42},209,end,366);
        int index=0;
        for(int i=0;i<viewer_shop::stat_count;++i)if(item.ok && item.stat[i]){
            const int y=end+3+(index/2)*14;
            if(y+14>179)break;
            const int x=209+(index%2)*82;
            text(x,y,stat(i," ",item.stat[i]));++index;
        }
    }
    static int stat_rows(const viewer_shop::Item& item){
        return item.ok?static_cast<int>(std::count_if(item.stat.begin(),item.stat.end(),[](int value){return value!=0;})):0;
    }
    void item_summary(Screen lower,const viewer_shop::Item& item){
        viewer_clan::card(c,12,47,190,132);
        viewer_clan::rounded(c,15,50,184,126,3,0xa55e40);
        text(19,51,word(viewer_words::item),true);
        int selected=-1;
        if(lower)for(int row=0;row<4;++row)if(any(lower,{19,39+row*18,11,16},pointer))selected=row;
        if(selected>=0){
            const int sy=39+selected*18;
            icon(lower,30,sy,21,72);name(lower,sy,111,42,72,true);
        }else text(21,72,item.name,true);
        viewer_clan::band(c,19,92,173,1,0xce9363);
        text(19,95,word(viewer_words::effects),true);
        int pos=0;
        for(int i=0;i<viewer_shop::stat_count;++i)if(item.stat[i]){
            text(20+86*(pos%2),112+15*(pos/2),stat(i," +",item.stat[i]),true);
            ++pos;
        }
    }
    void abilities(Screen s,const viewer_shop::Item& item){
        if(stat_rows(item)>2){
            text(208,54,item.name);
        }else{
            text(208,47,word(viewer_words::effects));
            int position=0;
            for(int i=0;i<viewer_shop::stat_count;++i)if(item.ok && item.stat[i]){
                text(208+position*81,62,stat(i," +",item.stat[i]));
                ++position;
            }
        }
        line(208,80,154);text(209,82,word(viewer_words::abilities));
        for(int i=0;i<3;++i){
            const int sy=64+i*36,y=101+i*26;
            if(!any(s,{124,sy,107,14},glyph))continue;
            if(any(s,{112,sy,12,13},pointer))viewer_clan::rounded(c,206,y-1,159,25,3,0xeabc77);
            mask(s,{124,sy,119,14},210,y,[](uint32_t p)->int{
                return glyph(p)?static_cast<int>(p):-1;
            });
            // Value, progress and job are original pixels. AP and mastery
            // values come from the actual unit, never an inferred stat.
            mask(s,{138,sy+12,26,12},208,y+13,[](uint32_t p)->int{
                return p==0xffffef?0x563323:p==0x002c4d?0xe3c581:-1;
            });
            viewer_clan::copy(s,{{163,sy+14,64,7},235,y+15},c);
            mask(s,{188,sy+19,65,12},300,y+12,[](uint32_t p)->int{
                return p==0xdfcf75?0x563323:-1;
            });
            map({113,sy,137,34},206,y-1,159,26);
        }
    }
    // Item Info beside the jobs table: the list gives its place to the chosen item and its abilities.
    void abilities_beside_jobs(Screen list_screen, Screen item_info, const viewer_shop::Item& item) {
        viewer_item_ability_panel::Panel panel(c, hits, assets, viewer_item_ability_panel::on_tall_card);
        panel.draw(item.name, item_info, [&](int to_x, int to_y) {
            constexpr int ds_icon_x = 30, first_row_y = 39, row_step = 18;
            const int row = list_screen ? selected_row(list_screen) : -1;
            if (row >= 0) {
                icon(list_screen, ds_icon_x, first_row_y + row_step * row, to_x, to_y);
            }
        });
    }
    void draw_list_with_jobs(Screen upper, Screen list_screen, const viewer_shop::Item& item,
                             const viewer_list_with_jobs::Motion& motion);
    void draw_info_with_jobs(Screen upper, Screen list_screen, Screen item_info, Screen lower,
                             const viewer_shop::Item& item, const viewer_list_with_jobs::Motion& motion);
    void draw_card_with_jobs(Screen list_screen, const viewer_list_with_jobs::Places& now,
                             const viewer_list_with_jobs::Motion& motion, bool with_arrows);
    // Where the DS list has the description of the chosen item.
    struct DescriptionPlace {
        Rect kind;
        Rect text;
        int line_step;
        bool has_moving_lines; // they stand up to two rows higher or lower in some languages
    };
    static constexpr DescriptionPlace in_item_list{{4, 113, 161, 15}, {6, 130, 246, 42}, 14, true};
    void draw_description_under_jobs(Screen upper, Screen list_screen, const viewer_list_with_jobs::Motion& motion,
                                     const DescriptionPlace& ds_place = in_item_list);
    void copy_description_under_jobs(Screen list_screen, const DescriptionPlace& ds_place);
    // The left side of the page with Item Info, without the table.
    void chosen_item_or_rows(Screen list_screen, const viewer_shop::Item& item) {
        if (!list_screen || stat_rows(item) > 2) {
            item_summary(list_screen, item);
        } else {
            rows(list_screen);
        }
    }
    // size: how far the game has opened the box (dev_prompt_motion.hpp). Until it is full and has its
    // words (`empty`), only the bare card and its share of the dimming are drawn: memory runs a picture
    // ahead of the screen, which still shows the page around the smaller box.
    // is_page_dimmed: the game darkens the page behind most of its messages, but not behind those over the rows of a list.
    void dialog(Screen lower,Rect box,Page mode,int cursor=-1,int size=viewer_prompt::full,bool empty=false,
                bool is_page_dimmed=true){
        // Retain the game's inline symbols, selection, translated words and
        // soft glyph outlines. Discard its square blue frame and backing.
        // The box spans the screen centre: one column wider than in the old 16:9 picture. width+1 keeps
        // the card's left edge and the words left of the centre where they were.
        const int w=mode==Page::sort?300:box.w+18,h=box.h+16,x=(width+1-w)/2,y=(216-h)/2;
        if(is_page_dimmed)for(auto& p:c)p=viewer_prompt::toward(p&0xffffffu,((p&0xfefefe)>>1)+((p&0xfcfcfc)>>2),size);
        hits.pieces.clear();
        if(empty || size<viewer_prompt::full){
            const Rect card=viewer_prompt::grown({x,y,w,h},size);
            if(card.w>=16 && card.h>=5)viewer_clan::card(c,card.x,card.y,card.w,card.h);
            return;
        }
        viewer_clan::card(c,x,y,w,h);
        Rect body{box.x+2,box.y+1,box.w-4,box.h-2};
        auto message_ink=[](uint32_t p)->int{
            if(p==0x247d86 || p==0x75dfd7)return -1;
            if(p==0x1c243c)return 0xd8ba80;
            if(p==0xcfe7df)return 0x563323;
            if(p==0xff4d0c)return 0x9e3e19;
            return static_cast<int>(p);
        };
        if(mode==Page::sort){
            const int first=box.y+box.h-34;
            const int more=std::max(0,(box.h-60)/16)*16; // a question of more than two lines pushes the answers down
            mask(lower,{body.x,body.y,body.w,first-body.y},x+13,y+7,message_ink);
            line(x+12,y+45+more,w-24);
            // Both stock cursor tiles stay available on the screen. Reuse them
            // and the original glyph outlines at the selection the game owns.
            const int tile_width=14;
            int highlighted=-1;
            if(cursor>=0){
                for(int row=0;row<2;++row)
                    if(any(lower,{body.x,first+row*16,tile_width,16},pointer))highlighted=row;
            }
            for(int row=0;row<2;++row){
                const int sx=body.x,sy=first+row*16,dx=x+45+row*142;
                if(cursor<0)mask(lower,{sx,sy,90,16},dx,y+55+more,message_ink);
                else{
                    const int tile=highlighted<0?row:(row==cursor?highlighted:1-highlighted);
                    mask(lower,{sx,first+tile*16,tile_width,16},dx,y+55+more,message_ink);
                    mask(lower,{sx+tile_width,sy,90-tile_width,16},dx+tile_width,y+55+more,[&](uint32_t p){
                        if(p==0x1c243c || p==0xff4d0c)return row==cursor?0x9e3e19:0xd8ba80;
                        if(p==0xcfe7df || p==0xffcf6d)return row==cursor?0xffcf6d:0x563323;
                        return message_ink(p);
                    });
                }
                map({sx,sy,90,16},dx-12,y+51+more,109,22);
            }
        }else{
            mask(lower,body,x+11,y+9,message_ink);
            map(body,x+9,y+8,box.w,box.h);
        }
    }
};
// The rows of the Item List for the page with the jobs table beside it (dev_list_with_jobs.hpp).
class ItemRows {
public:
    ItemRows(Screen list_screen, Painter& page_painter)
        : screen(list_screen), ds_scroll_bar{viewer_scroll_bar::left_column(list_screen, 43, 229), 37, 12, 73},
          painter(page_painter) {
        const viewer_clan::DrawData draw{painter.assets};
        const auto width_of = [&](viewer_words::Word word) {
            return viewer_shop_cards::advance(draw, painter.word(word));
        };
        const auto english_end = [&](int x, viewer_words::Word word) {
            return x + viewer_shop_cards::advance(draw, viewer_words::places[word].english);
        };
        const int worn_width = width_of(viewer_words::worn);
        const int held_width = width_of(viewer_words::held);
        closed_heading_x = {19, 0, english_end(102, viewer_words::worn) - worn_width,
                            english_end(164, viewer_words::held) - held_width};
        constexpr int words_end_x = 113;
        constexpr int words_apart = 5;
        const int held_x = words_end_x - held_width;
        open_heading_x = {11, 0, held_x - words_apart - worn_width, held_x};
    }

    bool has_row(int row) const { return row < viewer_list_with_jobs::list_rows && any(screen, {46, ds_row_y(row), 109, 16}, name_ink); }
    bool is_chosen(int row) const { return any(screen, {19, ds_row_y(row), 11, 16}, pointer); }
    Rect ds_row(int row) const { return {19, ds_row_y(row), 206, 16}; }

    void draw_name(Canvas&, int row, int x, int y) const { painter.name(screen, ds_row_y(row), 110, x, y, true); }
    void draw_picture(Canvas&, int row, int x, int y) const { painter.icon(screen, 30, ds_row_y(row), x, y); }
    void draw_number(Canvas&, int row, int column, int x, int y) const {
        constexpr int worn_column = 1, held_column = 2; // the Item List has no prices
        if (column == worn_column) {
            painter.letters(screen, {163, ds_row_y(row), 29, 16}, x, y, true);
        } else if (column == held_column) {
            painter.letters(screen, {199, ds_row_y(row), 29, 16}, x, y, true);
        }
    }
    void draw_heading(Canvas&, int heading, int x, int y) const {
        constexpr std::array<viewer_words::Word, 4> words{viewer_words::name, viewer_words::price, viewer_words::worn,
                                                          viewer_words::held};
        const viewer_words::Word word = words[static_cast<size_t>(heading)];
        if (word != viewer_words::price) {
            painter.text(x, y, painter.word(word), true);
        }
    }

    Screen screen;
    static constexpr viewer_list_with_jobs::Places places{
        .card = {7, 17, 370, 185},
        .title_bar = {11, 21, 362, 24},
        .panel = {12, 47, 190, 132},
        .rows_end_y = 176,
        .heading_band = {17, 68, 180, 1}, // a line under the headings; beside the table a band behind them
        .row_y = 73,
        .row_step = 22,
        .mark_x = 17,
        .mark_width = 177,
        .mark_above = 1,
        .mark_height = 17,
        .name_x = 37,
        .picture_x = 19,
        .picture_y = 0,
        .number_y = 0,
        .scroll_bar = {187, 72, 12, 73},
        .arrow_height = 8,
    };
    static constexpr int first_row = 0;
    static constexpr int open_first_row = 0;
    static constexpr viewer_list_with_jobs::Colours colours{
        .panel = 0xa55e40,
        .heading_band = 0xce9363,
        .mark = 0xc97445,
        .scroll_thumb = 0x00ffff,
        .scroll_track = 0x143c55,
    };
    Rect ds_scroll_bar;
    std::array<int, 4> closed_heading_x{};
    std::array<int, 4> open_heading_x{};
    static constexpr int closed_heading_y = 51;
    static constexpr int open_heading_y = 28;
    static constexpr std::array<int, 3> closed_number_x{0, 127, 158};
    static constexpr std::array<int, 3> open_number_x{0, 62, 87};

private:
    static int ds_row_y(int row) { return 39 + 18 * row; }

    Painter& painter;
};

constexpr int buttons_rows_down = 11; // while the jobs table is open

// The card while the jobs table is open, and on the way there and back.
inline void Painter::draw_card_with_jobs(Screen list_screen, const viewer_list_with_jobs::Places& now,
                                         const viewer_list_with_jobs::Motion& motion, bool with_arrows) {
    constexpr int title_rows_up = 17;
    const Rect& card = now.card;
    viewer_clan::rounded(c, card.x, card.y + 2, card.w, card.h, 7, 0x795637);
    viewer_clan::card(c, card.x, card.y, card.w, card.h);
    const Rect& bar = now.title_bar;
    viewer_clan::rounded(c, bar.x, bar.y, bar.w, bar.h, 5, 0x813e2c);
    viewer_clan::band(c, bar.x + 5, bar.y + bar.h - 2, bar.w - 10, 1, motion.early_colour(0xb77b48, 0x813e2c));
    if (list_screen) {
        const auto draw_header = [&] { header(list_screen, with_arrows); };
        viewer_list_with_jobs::draw_moved_down(c, hits, motion.early(0, -title_rows_up), draw_header);
    }
}

inline void Painter::draw_list_with_jobs(Screen upper, Screen list_screen, const viewer_shop::Item& item,
                                         const viewer_list_with_jobs::Motion& motion) {
    namespace jobs_page = viewer_list_with_jobs;
    constexpr int full_light = 256;
    const ItemRows rows(list_screen, *this);
    const jobs_page::Places now = jobs_page::between(rows.places, motion);
    draw_card_with_jobs(list_screen, now, motion, true);
    const int page_light = viewer_shop::item_top_light(upper);
    jobs_page::draw_with_light(c, page_light, full_light, [&] {
        const int rows_down = now.panel.y - rows.places.panel.y;
        jobs_page::draw_moved_down(c, hits, rows_down, [&] { description(list_screen, item); });
    });
    jobs_page::draw_table(c, upper, motion);
    jobs_page::ListPanel(c, hits, rows, motion).draw();
    draw_description_under_jobs(upper, list_screen, motion);
    jobs_page::draw_moved_down(c, hits, motion.early(0, buttons_rows_down), [&] { footer(list_screen, false); });
}

// Item Info: only the panel on the left differs from the page with the list. Without the table the abilities stand on the
// right; that page goes up with the card and is gone before the table comes.
inline void Painter::draw_info_with_jobs(Screen upper, Screen list_screen, Screen item_info, Screen lower,
                                         const viewer_shop::Item& item, const viewer_list_with_jobs::Motion& motion) {
    namespace jobs_page = viewer_list_with_jobs;
    const jobs_page::Places now = jobs_page::between(ItemRows::places, motion);
    draw_card_with_jobs(list_screen, now, motion, false);
    jobs_page::draw_with_light(c, motion.light_of_page_without_table(), motion.full_page_light, [&] {
        const int rows_down = now.panel.y - ItemRows::places.panel.y;
        jobs_page::draw_moved_down(c, hits, rows_down, [&] {
            chosen_item_or_rows(list_screen, item);
            abilities(item_info, item);
        });
    });
    hits.pieces.clear();
    jobs_page::draw_table(c, upper, motion);
    if (motion.has_full_height()) {
        jobs_page::draw_with_table_light(c, upper, [&] { abilities_beside_jobs(list_screen, item_info, item); });
    }
    if (!motion.is_open()) {
        hits.pieces.clear();
    }
    draw_description_under_jobs(upper, list_screen, motion);
    jobs_page::draw_moved_down(c, hits, motion.early(0, buttons_rows_down), [&] { footer(lower, true); });
}

inline void Painter::draw_description_under_jobs(Screen upper, Screen list_screen,
                                                 const viewer_list_with_jobs::Motion& motion,
                                                 const DescriptionPlace& ds_place) {
    namespace jobs_page = viewer_list_with_jobs;
    const int line_y = motion.early(181, jobs_page::description_line_y);
    viewer_clan::band(c, motion.early(17, 13), line_y, motion.early(350, 358), 1, 0xc39f66);
    viewer_clan::band(c, 17, line_y + 1, 350, 1, motion.early_colour(0xf2dca1, 0xe8cc90));
    if (list_screen && motion.has_full_height()) {
        jobs_page::draw_with_table_light(c, upper, [&] { copy_description_under_jobs(list_screen, ds_place); });
    }
}

inline void Painter::copy_description_under_jobs(Screen list_screen, const DescriptionPlace& ds_place) {
    namespace jobs_page = viewer_list_with_jobs;
    constexpr int ds_kind_lower = 2; // its letters begin two rows lower in their line than those of the text
    const Rect& ds_kind = ds_place.kind;
    const Rect& ds_text = ds_place.text;
    const int ds_line_step = ds_place.line_step;
    const int kind_y = jobs_page::description_y - ds_kind_lower;
    const int kind_columns = jobs_page::columns_of_kind(list_screen, ds_kind, glyph);
    const Rect first_line{ds_kind.x, ds_kind.y, kind_columns, ds_kind.h};
    letters(list_screen, first_line, jobs_page::kind_x, kind_y, false);
    sign_between_words(list_screen, first_line, jobs_page::kind_x, kind_y);
    if (kind_columns < ds_kind.w) {
        const Rect second_line{ds_kind.x + kind_columns, ds_kind.y, ds_kind.w - kind_columns, ds_kind.h};
        letters(list_screen, second_line, jobs_page::kind_x, kind_y + jobs_page::description_step, false);
        sign(list_screen, second_line, jobs_page::kind_x, kind_y + jobs_page::description_step);
    }
    const int first_y = ds_text.y + (ds_place.has_moving_lines ? line_cut(list_screen, ds_text) : 0);
    for (int line = 0; line < ds_text.h / ds_line_step; ++line) {
        const Rect area{ds_text.x, first_y + line * ds_line_step, ds_text.w, ds_line_step};
        letters(list_screen, area, jobs_page::description_x,
                jobs_page::description_y + jobs_page::description_step * line, false);
    }
}

inline void jobs(Canvas& canvas,Screen upper,int x=115,int y=48){
    if(!upper || x<0 || y<0 || x+256>width || y+130>viewer_clan::height ||
       canvas.size()!=static_cast<size_t>(width*viewer_clan::height))return;
    viewer_jobs_table::draw(canvas,upper,x,y);
}
inline uint32_t lift_hint(uint32_t p){
    // The first native hint precedes every undimmed list. Only recover its
    // backing. The dialog itself always uses the original, untouched plane.
    switch(p&0xffffffu){
    case 0x0c101c:return 0x1c243c;case 0x5d6965:return 0xcfe7df;
    case 0x000c14:return 0x001c2c;case 0x5d7171:return 0xcff7f7;
    case 0x753c00:return 0xff8600;case 0x651c00:return 0xdf4500;
    case 0x755d24:return 0xffcf55;case 0x694d18:return 0xe7a634;
    case 0x2c1404:return 0x652c0c;case 0x1c3441:return 0x45758e;
    case 0x0c2430:return 0x1c556d;case 0x001820:return 0x00344d;
    case 0x75756d:return 0xffffef;case 0x1c5169:return 0x3caee7;
    case 0x081c24:return 0x143c55; // the scroll bar's track
    }
    auto lift=[](uint32_t v){return std::min(255u,((v&255)*255+58)/117);};
    return (lift(p>>16)<<16)|(lift(p>>8)<<8)|lift(p);
}

struct State {
    bool visible=false;
    Page page=Page::none;
    Canvas canvas;
    viewer_clan::Layout hits;
    Canvas list,ability;
    Canvas parent; // the card under a prompt that opens before the full card can be drawn
    Canvas bar; // rows 0-20 of the bar with the categories, at rest, from before the hint's box covered the last of them
    Canvas opening; // the rows as they slid in; a hint of two lines covers the first of them before the list is ever clear
    viewer_list_with_jobs::Motion list_motion; // of the card with the list, to the page with the jobs and back
    bool dismissed=false,valid_list=false,had_item_widget=false,entering=false,hold_previous_parent=false;
    // The card is up but the game's own list is not in place: it slides in or out below the card. On
    // Back it leaves about twelve pictures before the roster shows (story file 1, 2703-2714), which is
    // when the window asks for the roster's rows; not for the whole visit, each request costs a 3D render.
    bool list_moving=false;
    int slide=0; // on Back: how many rows the game's list has gone down, 0 in place
    int coming=0; // on the way in: how many rows the game's list still has to come up (dev_unit_info_view.hpp)
    int cached_id=-1;
    unsigned pending=0;
    static constexpr unsigned bridge=36;
    // Pictures in a row for which the game's Item List was up but could not be read. The game follows the player all the
    // time, so an old picture is never kept for long: after `hold` of them both DS screens are shown until the page can
    // be read again. The longest way of the game's own, from a page to another, takes less.
    unsigned unread=0;
    bool native_pair=false;
    viewer_message_layer::ShownByPage messages; // the hint, the question and the help this page draws itself
    static constexpr unsigned hold=45;
    viewer_prompt::Waiting wait; // a full message box whose words are still missing
    void reset(){visible=false;page=Page::none;pending=0;wait={};hits.pieces.clear();list.clear();ability.clear();parent.clear();opening.clear();bar.clear();dismissed=false;valid_list=false;cached_id=-1;
        had_item_widget=false;entering=false;hold_previous_parent=false;list_moving=false;slide=coming=0;unread=0;native_pair=false;
        list_motion={};shown_half=Half::none;change.stop();}
    void give_up(){
        if(++unread<=hold)return;
        unread=hold;native_pair=true;visible=hold_previous_parent=list_moving=false;
    }
    // The card while the game's page comes in, up to its rest: `opening` has its rows. The bar with the categories comes
    // down from above in our heading as it does on the screen. The words of the description appear with their panel, line
    // by line, each brighter the nearer the panel is to its place; the values under them come with the last line. Bar and
    // panel need six pictures more than the list, and the first hint dims the page meanwhile (2319-2324).
    void arrive(Screen lower,const viewer_shop::Tracker& shop,const viewer_law::Assets* assets,Screen parchment,const WayIn& way){
        Canvas lit;
        if(way.dim){lit.resize(pixels);std::transform(lower,lower+pixels,lit.begin(),lift_hint);lower=lit.data();}
        viewer_clan::system_paper(parchment,canvas);viewer_clan::shell(canvas);
        Painter paint{canvas,hits,assets};
        if(way.rim>=0 && !bar.empty()){
            constexpr int top=20,rows=24;
            const Canvas empty(canvas.begin()+top*width,canvas.begin()+(top+rows)*width);
            paint.header(bar.data());
            const Canvas full(canvas.begin()+top*width,canvas.begin()+(top+rows)*width);
            const int up=20-way.rim;
            if(up)for(int y=0;y<rows;++y)for(int x=0;x<width;++x){
                const size_t from=static_cast<size_t>((y+up)*width+x),to=static_cast<size_t>(y*width+x);
                const bool piece=y && y+up<rows && full[from]!=empty[from];
                canvas[static_cast<size_t>(top*width)+to]=piece?full[from]:empty[to];
            }
        }
        paint.rows(opening.data());
        paint.footer(lower,false);
        Canvas words=opening;
        if(selected_row(opening.data())<0)return;
        const Canvas bare=canvas;
        auto item=shop.item;
        std::fill(item.stat.begin(),item.stat.end(),0);
        paint.description(opening.data(),item);
        if(way.under<0)return;
        const int low=way.low();
        const std::array<std::array<int,2>,4> lines{{{{113,15}},{{130,14}},{{144,14}},{{158,14}}}};
        for(const auto& line:lines){
            const int reach=176-line[0]-line[1]; // farther down than this the line is under the buttons
            if(low>reach)break;
            for(int y=line[0];y<line[0]+line[1];++y)std::copy_n(lower+(y+way.under)*256,256,words.begin()+y*256);
            const Canvas before=canvas;
            canvas=bare;
            paint.description(words.data(),line[0]==158?shop.item:item);
            const int part=viewer_prompt::full-low*viewer_prompt::full/(reach+1);
            for(size_t i=0;i<canvas.size();++i)if(canvas[i]!=before[i])
                canvas[i]=viewer_prompt::toward(before[i]&0xffffffu,canvas[i]&0xffffffu,part);
        }
    }
    // The part of the page that R changes: the words of the item, its abilities, or neither while the game changes from
    // the one to the other. With the jobs table open it is the panel beside it: the list or the abilities. A change
    // between them dissolves (dev_page_dissolve.hpp). L has its own motion.
    enum class Half {none,words,empty,abilities,list_beside_jobs,abilities_beside_jobs};
    static bool is_beside_jobs(Half half) { return half == Half::list_beside_jobs || half == Half::abilities_beside_jobs; }
    Half shown_half=Half::none;
    viewer_pages::Dissolve change;
    Canvas beside_canvas; // while two halves share the picture: the finished page, which is all that follow() knows

    void update(Screen upper, Screen lower, const viewer_shop::Tracker& shop, const viewer_law::Assets* assets,
                Screen parchment = nullptr, bool returned_to_roster = false, const uint8_t* ram = nullptr) {
        if (change.is_running()) {
            canvas.swap(beside_canvas);
        }
        follow(upper, lower, shop, assets, parchment, returned_to_roster, ram);
        if (!visible) {
            change.stop();
        }
        if (change.is_running()) {
            if (change.draw(canvas, beside_canvas)) {
                hits.pieces.clear();
            }
            canvas.swap(beside_canvas);
        }
    }

    // Called before the finished page is drawn into the canvas.
    void turn_to(Half half) {
        const bool has_own_motion = is_beside_jobs(half) != is_beside_jobs(shown_half);
        if (half == Half::none || !visible || has_own_motion) {
            change.stop();
        } else if (shown_half != Half::none && shown_half != half) {
            change.start(change.is_running() ? beside_canvas : canvas);
        }
        shown_half = half;
    }

    // R was pressed: what the right half had is on its way out, as on the DS, and the new one can not be read yet.
    void draw_empty_half(const viewer_shop::Tracker& shop, const viewer_law::Assets* assets, Screen parchment) {
        const bool comes_from_abilities = page == Page::abilities || page == Page::help;
        turn_to(Half::empty);
        viewer_clan::system_paper(parchment, canvas);
        viewer_clan::shell(canvas);
        Painter paint{canvas, hits, assets};
        paint.header(list.data(), !comes_from_abilities);
        if (comes_from_abilities) {
            paint.chosen_item_or_rows(list.data(), shop.item);
        } else {
            paint.rows(list.data());
        }
        paint.footer(list.data(), false);
        hits.pieces.clear();
    }

    struct PageUp {
        bool list = false;        // the list stands, and its art can be copied from this picture
        bool dimmed_list = false; // the same under a question or a hint
        bool info = false;        // Item Info stands and can be copied
        bool has_jobs_table = false;
    };

    // In the Unit Menu the game's memory says which page is up, and the colours only whether this picture of it can be
    // copied. Other menus with the same list are not known there: for them the colours have to do.
    static PageUp read_page(Screen lower, const uint8_t* ram) {
        PageUp up{viewer_shop::item_list(lower) || (ram != nullptr && at_rest(lower)),
                  viewer_shop::item_list_dimmed(lower), info_in_place(lower), true};
        const auto pages = viewer_item_pages::of_item_list(viewer_shop::Ram{ram});
        if (pages.is_open) {
            up.list = up.list && pages.list.is_at_rest;
            up.dimmed_list = up.dimmed_list && pages.list.is_up;
            up.info = up.info && pages.info.is_at_rest;
            up.has_jobs_table = pages.has_jobs_table;
        }
        return up;
    }

    void follow(Screen upper,Screen lower,const viewer_shop::Tracker& shop,const viewer_law::Assets* assets,
                Screen parchment,bool returned_to_roster,const uint8_t* ram){
        const Owner widget=menu_owner(ram);
        list_moving=false;coming=0;native_pair=false;messages.clear();
        if(!upper || !lower || shop.visit.list || widget==Owner::equipment){reset();return;}
        const bool owned=widget==Owner::item_list;
        if(owned && !had_item_widget && !visible && !dismissed)entering=true;
        had_item_widget=owned;
        if(!owned){entering=false;hold_previous_parent=false;}
        if(entering && visible && page!=Page::none && !returned_to_roster)entering=false;
        const PageUp up=read_page(lower,owned?ram:nullptr);
        const bool main=up.list,modal=up.dimmed_list,top=viewer_shop::item_top(upper);
        const int entry_shift=widget==Owner::item_list && page==Page::none?list_slide(lower):-1;
        const bool bare_floor=visible && page!=Page::none && !shop.active && roster_floor(lower);
        // The native child widgets can outlive their visible screens. A
        // named roster, or its actual bare floor after the old tracker closes,
        // wins even while an Item List allocation is still present.
        if(widget==Owner::roster || (!entering && (returned_to_roster || (entry_shift<0 && roster(upper,lower)) || bare_floor))){
            const bool had_page=visible || dismissed;
            reset();had_item_widget=owned;dismissed=had_page && owned;return;
        }
        if(dismissed){
            if(widget!=Owner::item_list || main || modal)dismissed=false;
            else return;
        }
        bool clear=false;
        if(const int rim=owned && !valid_list?bar_rim(lower,&clear):-1;rim>=0 && clear){
            bar.assign(21*256,0x385d6d);
            const bool dim=at(lower,24,rim)==0x080404;
            for(int i=0;i<(rim+1)*256;++i)bar[static_cast<size_t>((20-rim)*256+i)]=dim?lift_hint(lower[i]):lower[i];
        }
        const JobPalette grid=(main || shop.unit_list || widget==Owner::item_list)?job_palette(upper):JobPalette{};
        const bool jobs=grid.light!=0 && up.has_jobs_table;
        list_motion.follow(upper);
        const bool owner=widget==Owner::item_list || shop.unit_list || ((main || modal) && (top || jobs));
        Rect box=(modal || visible || owner)?message_box(lower):Rect{};
        const bool knows_messages=!viewer_message_layer::do_pages_know_nothing();
        const ItemDialog dialog=owned && knows_messages?item_dialog(ram):ItemDialog{};
        const bool words=message_text(lower,box); // in the box as the screen has it, not as memory has it
        const bool moving=dialog.page!=Page::none &&
            (!dialog.settled || (dialog.page==Page::sort && box.h<35) || !words);
        // The box opens and closes at the game's own size (hint 2312-2325 and 2604-2610: it used to
        // appear and vanish complete, with the dimming, in one picture).
        const auto prompt=owned && knows_messages?viewer_prompt::find({ram}):viewer_prompt::Prompt{};
        const bool learned=dialog.page==Page::none && dialog.inspected && prompt.scale && !ability.empty() &&
            (page==Page::abilities || page==Page::help) && !main && !modal;
        const bool learned_moving=wait.box(learned?prompt:viewer_prompt::Prompt{},words);
        int size=viewer_prompt::full;
        if(moving && visible){
            hits.pieces.clear();
            if(!prompt.scale){give_up();return;} // Nothing drawn yet, or the last picture of the closing box.
            size=prompt.scale;box=prompt.box;
            messages.add(prompt.window);
            // The first-visit hint comes before any clear list. Until the game has dimmed its own
            // page completely, that list cannot be read: open the box over the card that is up.
            const bool dimmed=viewer_shop::close_to(at(lower,196,150),0x142830) &&
                viewer_shop::close_to(at(lower,250,150),0x142830);
            // Once it could be read it stays so: a letter of the description on its way in may lie on one of these two
            // places for a picture, and the card that is up is dimmed already (a second time in Spanish, frame 2750).
            const bool read=page==Page::hint && !list.empty();
            if(!valid_list && !dimmed && !read && !(dialog.closing && !list.empty())){
                if(const auto way=way_in(lower);way.moving() && !opening.empty()){arrive(lower,shop,assets,parchment,way);parent=canvas;}
                if(parent.empty())parent=canvas;
                canvas=parent;
                Painter{canvas,hits,assets}.dialog(lower,box,dialog.page,dialog.cursor,size,true);
                hits.pieces.clear();return;
            }
        }else if(learned_moving){size=prompt.scale;box=prompt.box;}
        Page next=Page::none;
        const bool info=up.info;
        if(dialog.page!=Page::none){
            if(!moving || visible)next=dialog.page;
        }else if(owner && (main || modal)){
            if(modal && box.w && !dialog.inspected)next=box.h>40?Page::sort:Page::hint;
            else if(!modal && main && (top || jobs || !list_motion.is_at_rest_without_table() || (widget==Owner::item_list && page==Page::none)))next=jobs?Page::jobs:Page::list;
        }else if(owner && info)next=Page::abilities;
        if(dialog.page==Page::none && owner && box.w && !main && !modal){
            const bool live_abilities=any(lower,{124,64,117,14},glyph) &&
                viewer_shop::close_to(at(lower,103,150),0x3c6dd7,20);
            if((!ability.empty() && (page==Page::abilities || page==Page::help)) || live_abilities){
                next=Page::help;
                if(ability.empty())ability.assign(lower,lower+pixels);
            }
        }
        if(learned_moving)next=Page::help;
        else if(dialog.page==Page::none && (next==Page::help || next==Page::hint || next==Page::sort) && !message_text(lower,box))next=Page::none;
        if(next==Page::none){
            hits.pieces.clear();
            if(widget==Owner::item_list){
                // The incoming parent and the native list are both moving.
                // Keep the real parent until its replacement actually has a
                // rim. The card then comes up with it, its rows in their eventual
                // positions: each can be read before the card has brought it in.
                const int shift=entry_shift;
                if(shift>=0){
                    list.assign(pixels,0);
                    for(int row=0;row<4;++row){
                        const int dest=39+18*row,source=dest+shift;
                        if(opening_row(lower,source))std::copy_n(lower+(source-2)*256,18*256,list.begin()+(dest-2)*256);
                    }
                    opening=list;
                    arrive(lower,shop,assets,parchment,way_in(lower));
                    coming=shift;visible=true;hits.pieces.clear();hold_previous_parent=false;
                }
                if(entering && !visible)hold_previous_parent=true;
                list_moving=visible;
                // Only on the way back to the roster. For Item Info the game's list goes as well, ours stays beside it.
                const auto own=viewer_unit_pages::items(viewer_shop::Ram{ram});
                if(visible && valid_list && (page==Page::list || page==Page::jobs) && (!own.open || own.leaving))
                    slide=std::max(slide,list_slide(lower));
                pending=0;
                if(own.changing && visible && valid_list && list_motion.is_at_rest_without_table())
                    draw_empty_half(shop,assets,parchment);
                if(shift>0)unread=0;else give_up(); // coming up, it is seen moving
                return;
            }
            if(!visible || ++pending>bridge)reset();
            return;
        }
        pending=0;unread=0;slide=0;visible=true;page=next;hold_previous_parent=false;parent.clear();
        if(next==Page::hint || next==Page::sort || next==Page::help)messages.add(viewer_prompt::find({ram}).window);
        if(!valid_list && !opening.empty() && (next==Page::list || next==Page::hint))if(const auto way=way_in(lower);way.moving()){
            arrive(lower,shop,assets,parchment,way);
            if(next==Page::hint && knows_messages)Painter{canvas,hits,assets}.dialog(lower,box,next,dialog.cursor,size,moving && !words);
            hits.pieces.clear();return;
        }
        if(main && (next==Page::list || next==Page::jobs)){
            const int drop=std::max(0,panel_drop(lower));
            opening.clear();bar.clear();
            if(description_in_place(lower,drop)){list.assign(lower,lower+pixels);level(list,drop);valid_list=true;}
            else{
                if(list.empty())list.assign(pixels,0);
                std::copy_n(lower,112*256,list.begin());std::copy(lower+176*256,lower+pixels,list.begin()+176*256);
                if(cached_id!=shop.shown_id)std::fill(list.begin()+112*256,list.begin()+176*256,0);
            }
            cached_id=shop.shown_id;
        }
        if(!valid_list && next==Page::hint && !(dialog.closing && !list.empty())){
            list.resize(pixels);std::transform(lower,lower+pixels,list.begin(),lift_hint);
            const int drop=std::max(0,panel_drop(lower,true));
            level(list,drop);
            // Under the box, its rim and its shadow only: beside it the arrows move, and there they are whole on the screen.
            for(int y=std::max(0,box.y-2),x=std::clamp(box.x-3,0,256),end=std::clamp(box.x+box.w+4,0,256);y<21;++y){
                if(bar.empty())std::fill(list.begin()+y*256+x,list.begin()+y*256+end,0x385d6d);
                else std::copy(bar.begin()+y*256+x,bar.begin()+y*256+end,list.begin()+y*256+x);
            }
            // No words of a description that is still sliding in (its rim, dimmed).
            if(!description_in_place(lower,drop,0x080404))std::fill(list.begin()+112*256,list.begin()+176*256,0);
            for(int row=0;row<4 && !opening.empty();++row)if(const int y=39+18*row;y<box.y+box.h+2 && opening_row(opening.data(),y))
                std::copy_n(opening.begin()+(y-2)*256,18*256,list.begin()+(y-2)*256);
        }
        if(next==Page::abilities)ability.assign(lower,lower+pixels);
        const bool learning=next==Page::abilities || next==Page::help;
        const bool with_jobs=(!list.empty() || learning) && !list_motion.is_at_rest_without_table();
        if(with_jobs)turn_to(learning?Half::abilities_beside_jobs:Half::list_beside_jobs);
        else turn_to(learning?Half::abilities:Half::words);
        hits.pieces.clear();viewer_clan::system_paper(parchment,canvas);if(!with_jobs)viewer_clan::shell(canvas);
        Painter paint{canvas,hits,assets};
        const Screen shown_list=list.empty()?nullptr:list.data();
        if(with_jobs && learning)paint.draw_info_with_jobs(upper,shown_list,ability.data(),lower,shop.item,list_motion);
        else if(with_jobs)paint.draw_list_with_jobs(upper,shown_list,shop.item,list_motion);
        else if(learning){
            if(shown_list)paint.header(shown_list,false);
            paint.chosen_item_or_rows(shown_list,shop.item);
            hits.pieces.clear(); // the list is no touch surface on this page
            paint.abilities(ability.data(),shop.item);
            paint.footer(lower,true);
        }else if(shown_list){
            paint.header(shown_list);
            paint.rows(shown_list);
            paint.description(shown_list,shop.item);
            paint.footer(shown_list,false);
        }else if(next==Page::hint || next==Page::sort){
            // On the first visit the hint precedes the first undimmed list.
            // The game has already supplied the hovered item and its name.
            paint.text(21,24,paint.word(viewer_words::item),true);paint.text(28,62,shop.item.name,true);
        }
        if(next==Page::hint || next==Page::sort || next==Page::help){
            if(knows_messages)paint.dialog(lower,box,next,dialog.cursor,size,(moving || learned_moving) && !words);
            if(owned && !dialog.inspected && (next==Page::sort || next==Page::hint))hits.pieces.clear();
            if(next==Page::help){
                const auto button=Painter::help_button(lower);
                paint.map({160,178,42,12},button.x,184,button.width,15);
            }
            if(moving || learned_moving)hits.pieces.clear();
        }
        if(next==Page::jobs && grid.light<246)hits.pieces.clear();
    }
};
} // namespace viewer_item_cards
