#pragma once
#include "dev_fitting_cards.hpp"
#include "dev_game_language.hpp"
#include "dev_jobs_backdrop.hpp"
#include "dev_jobs_list_place.hpp"
#include "dev_message_text.hpp"
#include "dev_message_layer.hpp"
#include "dev_message_windows.hpp"
#include "dev_picture_limits.hpp"
#include "dev_question_rows.hpp"
#include <cstdio>

namespace viewer_jobs_cards {
// Lower-screen columns here are the game's own DS columns in the corrected 16:9 picture (runtime/
// dev_wide_clip.hpp, tools/prepare_dev_soft3d_source.py). The 3D-drawn list, bars and pills right of the
// screen centre arrive one column further right than in the old picture these cards were first
// measured on (mastery bars 175 -> 176, Help pill medallion 166 -> 167); left of the centre nothing
// moved. A copy that spans the centre (job names) now shows the DS columns the old picture had squeezed out.
using viewer_shop_cards::Canvas;
using viewer_clan::DrawData;
using viewer_clan::Layout;
using viewer_layout::Rect;
using viewer_fitting_room::Tracker;
using viewer_jobs::UnitMenuPage;
using viewer_shop::px;
constexpr int width=viewer_clan::width,height=viewer_clan::height;
// v0.4.3 B + rework: Help and Back left of the JOBS list, above the game's portrait, clear of the units (owner, Dec 12: avoid
// covering units where it is easy).
constexpr Rect back_button{69,96,49,16},help_button{42,77,76,16};
// The game's word for Back is wider in French and Spanish: the button grows to the left.
constexpr int back_wider=3;
constexpr Rect back_place(dev_game_language::Language l){
    return l==dev_game_language::Language::english?back_button:Rect{back_button.x-back_wider,back_button.y,back_button.w+back_wider,back_button.h};
}
// The JOBS list below the band, right of the game's portrait (it may cover units: Back leads to the Unit Menu and from
// there to the roster card, which shows them all). The Help box opens over it, from help_top.
constexpr Rect jobs_list{122,50,143,103};
constexpr int help_top=50;
// The open Help box covers the list from the word JOBS to the foot of its third row and ends left of the scroll bar:
// nothing beside it is cut. Its middle, and the frame above and below the words of the game's box.
constexpr int help_middle = 129;
constexpr int help_frame_above = 3;
constexpr int help_frame_below = 4;
// Spanish: the band above has a third row of stats here (accept::stat_places), so the list and Help begin lower.
constexpr int lower_by(dev_game_language::Language l){return l==dev_game_language::Language::spanish?11:0;}

inline void box(Canvas& c,int x,int y,int w,int h,uint32_t rim,uint32_t light,uint32_t fill){
    viewer_clan::rounded(c,x+1,y+2,w,h,3,0x0c1826);
    viewer_clan::rounded(c,x,y,w,h,3,rim);
    viewer_clan::rounded(c,x+1,y+1,w-2,h-2,2,light);
    viewer_clan::rounded(c,x+2,y+2,w-4,h-4,2,fill);
}
inline void text(Canvas& c,const DrawData& d,int x,int y,const std::string& s,uint32_t ink=0xcfe7df,uint32_t edge=0x182038){
    viewer_clan::label(c,d,x,y,s,edge,edge,ink);
}
inline void right(Canvas& c,const DrawData& d,int x,int y,const std::string& s,uint32_t color){
    text(c,d,x-viewer_shop_cards::advance(d,s),y,s,color);
}
inline void meter(Canvas& c,int x,int y,int w,int value,int capacity,uint32_t color){
    viewer_clan::rounded(c,x,y,w,5,2,0x142434);
    viewer_clan::band(c,x+1,y+1,w-2,3,0x1c455d);
    if(capacity>0 && value>0)
        viewer_clan::band(c,x+1,y+1,std::clamp((value*(w-2)+capacity-1)/capacity,1,w-2),3,color);
}
// Wider native equipment and ability names already have a compact version on the upper page.
// Keep the game's entire original lettering when its larger UI font would overflow the card.
inline void page_name(Canvas& c,const DrawData& d,const uint32_t* upper,Rect original,
                      int x,int y,int end,const char* name){
    if(!name[0])return;
    if(viewer_shop_cards::advance(d,name)<=end-x){text(c,d,x,y,name);return;}
    original.w=std::min(original.w,end-x);
    viewer_shop_cards::ink(upper,c,original,x,y+3,[](uint32_t v){return v==0xcbe3db || v==0x182038;});
}
// ---- v0.4.3 decorations (owner, Dec 12: "Yes, add them"): the DS Unit Info page's own art, drawn new ---------------
// From the player's cartridge (viewer_shop::PageBackground, the page's background layer; the ornaments are page
// sprites). Older asset files have no background layer: then none of the three is drawn.
namespace decor {
// The faint figure behind the stats: the background's statue on its tower, in a 32x104 block at DS (96, 72) drawn
// with palette bank 12. The block also repaints the page's rings behind it: the inner ring 0x3D20 (bank 12 colour 12)
// inside the ring edge, the outer ring 0x4560 (colour 15) outside it; the edge is a circle centred at DS (58, -2),
// radius 141 (fitted to the rings beside the block: 42 edge points, 0.33 px spread). So the figure is colour 10
// (0x34E1, the statue) anywhere, and colour 12 outside the ring edge (the tower); the edge's shading (13, 14) and the
// rings are not drawn. The page starts it 8 rows above the Move row's lettering, right of the value column. The cards'
// panels are the inner ring's blue, so the whole figure takes the page's figure colour (colour 10, 0x34E1): one shade
// darker than its ground, as the statue on the page.
constexpr Rect figure_src{96,72,32,104};
constexpr int figure_above_move=8;
constexpr int ring_x=58,ring_y=-2,ring_r=141;
inline bool figure_ink(int x,int y,int k){
    const int dx=x-ring_x,dy=y-ring_y;
    return k==12*16+10 || (k==12*16+12 && dx*dx+dy*dy>=ring_r*ring_r);
}
// The emblem disc behind the race head: DS (0..26, 8..39), cut by the DS screen's left edge as on the page; the
// head is drawn 3 rows below the disc's top (DS 11). Inside its circle (centre 10.5, 23.5, radius 16.5), without
// the name strip (bank 10, colour 0) and the page ground around it (colour 15).
constexpr Rect disc_src{0,8,27,32};
constexpr int head_dy=3;
inline bool disc_ink(int x,int y,int k){
    const int dx=2*x-21,dy=2*y-47;
    return k && k!=10*16 && k!=10*16+15 && dx*dx+dy*dy<=33*33;
}
// The heading ornaments over a panel's top-left corner, as the DS page draws them (upper screen, frame 21425): the
// panel's left border (dark 0x000830, light beside it) IS the ornament's stem, so the diamond sits 8 px left of the
// EQUIPMENT panel's left border and the dot 7 px left of the ABILITIES one, both 7 rows above the panel's top border.
// From the border the page starts the headings at +9 (EQUIPMENT) / +7 (ABILITIES) and 2 rows down, the slot icons and
// ability tags at +4, the names at +20 (DS: borders x 134, diamond 126, dot 127, headings 143/141, icons 138, names 154).
// With the ornaments the panels take the page's border colours, so stem and border meet pixel for pixel.
constexpr int diamond_dx=-8,dot_dx=-7,ornament_dy=-7;
constexpr int equipment_heading=9,abilities_heading=7,row_icon=4,row_name=20;
constexpr uint32_t border_dark=0x000830,equipment_light=0x69bafb,abilities_light=0x38f3fb;
template<class Keep>
inline void background(Canvas& c,const viewer_shop::PageBackground& bg,Rect src,int x,int y,Rect clip,Keep keep){
    for(int j=0;j<src.h;++j)for(int i=0;i<src.w;++i){
        const int tx=x+i,ty=y+j;
        if(tx<clip.x || ty<clip.y || tx>=clip.x+clip.w || ty>=clip.y+clip.h || tx<0 || ty<0 || tx>=width || ty>=height)continue;
        const int k=bg.at(src.x+i,src.y+j);
        if(keep(src.x+i,src.y+j,k))picture_limits::set_page_pixel(c,tx,ty,bg.rgb[static_cast<size_t>(k)]);
    }
}
inline bool on(const DrawData& d){return d.assets && d.assets->page_bg.ok() && d.assets->page_art.ok();}
inline void figure(Canvas& c,const DrawData& d,int x,int y,Rect clip){
    if(!on(d))return;
    const auto& bg=d.assets->page_bg;
    const uint32_t ink=bg.rgb[12*16+10];
    for(int j=0;j<figure_src.h;++j)for(int i=0;i<figure_src.w;++i){
        const int tx=x+i,ty=y+j,sx=figure_src.x+i,sy=figure_src.y+j;
        if(tx<clip.x || ty<clip.y || tx>=clip.x+clip.w || ty>=clip.y+clip.h || tx<0 || ty<0 || tx>=width || ty>=height)continue;
        if(figure_ink(sx,sy,bg.at(sx,sy)))picture_limits::set_page_pixel(c,tx,ty,ink);
    }
}
inline void emblem(Canvas& c,const DrawData& d,int race,int x,int y){
    if(!on(d))return;
    background(c,d.assets->page_bg,disc_src,x,y,{0,0,width,height},[](int sx,int sy,int k){return disc_ink(sx,sy,k);});
    viewer_fitting_cards::page_sprite(c,d.assets->page_art,viewer_shop::race_silhouette(race),x,y+head_dy);
}
// The lower half of an ornament's picture ends in a piece of the panel's border, its stem. `rim` is the column that
// border stands in: a panel that begins further left than its ornament (accept::grown) has the stem there, and the
// picture's own piece would be a second line inside the panel.
inline void ornament(Canvas& c,const DrawData& d,const viewer_shop::PageSprite& s,int x,int y,int rim){
    if(!on(d) || c.size()<static_cast<size_t>(width)*height)return;
    const auto& art=d.assets->page_art;
    for(int j=0;j<s.h;++j){
        int first=0;while(first<s.w && !art.at(s.tile,s.w,first,j))++first;
        if(j>=s.h/2 && x+first>rim)continue;
        for(int i=first;i<s.w;++i){
            const int index=art.at(s.tile,s.w,i,j);
            if(index && x+i>=0 && x+i<width && y+j>=0 && y+j<height)c[static_cast<size_t>(y+j)*width+static_cast<size_t>(x+i)]=art.rgb[s.pal*16+index];
        }
    }
}
inline void diamond(Canvas& c,const DrawData& d,int panel_x,int panel_y,int rim){
    ornament(c,d,viewer_shop::sprite_ornament_equipment,panel_x+diamond_dx,panel_y+ornament_dy,rim);
}
inline void dot(Canvas& c,const DrawData& d,int panel_x,int panel_y,int rim){
    ornament(c,d,viewer_shop::sprite_ornament_abilities,panel_x+dot_dx,panel_y+ornament_dy,rim);
}
} // namespace decor
// The eight stats' words in the page's order, in the game's language.
using StatWords=std::array<const char*,8>;
using viewer_shop_cards::stat_word;
inline StatWords stat_words(const DrawData& d){
    StatWords words{};
    for(size_t i=0;i<words.size();++i)words[i]=stat_word(d,viewer_fitting_room::page_stats[i]);
    return words;
}
inline bool list_ink(uint32_t v){
    return v==0xcfe7df || v==0x1c243c || v==0x65716d || v==0x0c101c || v==0xcfe700 || v==0x1c2400;
}
inline bool cursor_ink(uint32_t v){
    return v==0xdf4500 || v==0xff8600 || v==0xffcf55 || v==0xffffa6 ||
           v==0x002445 || v==0x00456d || v==0x00345d;
}
// Where the game's Jobs list stands on the DS screen. Recorded Dec 22: in Spanish the whole list is 4 columns further
// right, and in French and Spanish the mastery bars begin 2 columns further left.
struct ListColumns {int cursor=71,name=82,bar=176;};
inline ListColumns list_columns(dev_game_language::Language language){
    using Language=dev_game_language::Language;
    if(language==Language::french)return {71,82,174};
    if(language==Language::spanish)return {75,86,174};
    return {};
}
inline void list(Canvas& c,const DrawData& d,Layout& hits,const uint32_t* lower,
                 const viewer_jobs::UnitMenuState& page,bool input,const ListColumns& at={}){
    const int top=jobs_list.y+lower_by(d.language());
    const int ox=jobs_list.x-4,oy=top-8; // the layout below was drawn for a list at 4,8
    box(c,jobs_list.x,top,jobs_list.w,jobs_list.h,0x123449,0x68c3ce,0x2486a6);
    viewer_clan::rounded(c,8+ox,12+oy,10,10,5,0x0c3445);
    viewer_clan::rounded(c,9+ox,13+oy,8,8,4,0x5edbd3);viewer_clan::rounded(c,10+ox,14+oy,6,6,3,0x2cefb6);
    text(c,d,22+ox,9+oy,d.word(viewer_words::jobs),0x9affdf,0x123449);
    int rows=std::clamp(page.length-page.first,0,5);
    for(int i=0;i<rows;++i){
        int y=28+15*i+oy,sy=54+16*i;
        if(page.row==page.first+i){
            viewer_clan::rounded(c,9+ox,y+1,127,14,4,0x0cc7b6);
            viewer_clan::rounded(c,10+ox,y+2,125,12,3,0x2cefb6);
        }
        // The dot is 8 x 8 and begins one row above the dark square.
        viewer_shop_cards::ink(lower,c,{at.cursor,sy+3,10,10},12+ox,y+2,cursor_ink);
        int end=at.name;
        for(int x=at.name;x<at.bar-1;++x)for(int j=0;j<15;++j)
            if(list_ink(px(lower,x,sy+j)))end=std::max(end,x+1);
        viewer_shop_cards::ink(lower,c,{at.name,sy,end-at.name,15},24+ox,y,list_ink);
        int filled=0;
        for(int x=at.bar;x<at.bar+62;++x){
            auto p=px(lower,x,sy+6);filled+=p==0x2cb696 || p==0xfff7b6;
        }
        int bar_x=std::max(91,27+end-at.name)+ox;meter(c,bar_x,y+5,132+ox-bar_x,filled,62,0x2cb696);
        if(input)hits.map({83,sy,127,15},9+ox,y);
    }
    viewer_clan::band(c,139+ox,32+oy,3,63,0x003451);
    int thumb=std::max(4,63*rows/std::max(1,page.length));
    int travel=(63-thumb)*page.first/std::max(1,page.length-rows);
    viewer_clan::band(c,139+ox,32+oy+travel,3,thumb,0x00d7df);
    for(int i=0;i<3;++i){
        viewer_clan::band(c,140-i+ox,28+i+oy,2*i+1,1,0xffa62c);
        viewer_clan::band(c,138+i+ox,97+i+oy,5-2*i,1,0xffa62c);
    }
    if(input){hits.map({246,51,10,10},135+ox,24+oy);hits.map({246,122,10,10},135+ox,94+oy);}
}
// One question needs a third row here in French and Spanish. This has to be known before its words are on the screen: the
// box opens without them, and must not grow once they appear.
constexpr int question_group = 52;
constexpr int cannot_change_back = 9; // "The unit will not be able to change back to this job ..."
constexpr int rows_of_cannot_change_back(dev_game_language::Language language) {
    return language == dev_game_language::Language::english ? 2 : 3;
}

// other: a message of the game that these pages do not know. The layer over all pages shows it (dev_message_layer.hpp).
// On the DS it lies over the rows that a page reads, so the page keeps its last picture until it is gone.
enum class Overlay {none,help,confirm,other};
// rows: how many rows the words of a question need (draw_question); 0: not known, the usual two are expected.
// whole_height: how high the inside of the game's own box is once it is whole.
// window: its address in memory, for a help or a question.
struct Dialog {Overlay kind=Overlay::none;bool ready=false;int rows=0;int whole_height=0;uint32_t window=0;};

// Is any part of this message window on the screen? What its mode and size say: dev_message_windows.hpp.
inline bool is_message_on_screen(const viewer_shop::Ram& memory, uint32_t window) {
    const uint32_t mode = memory.u32(window + viewer_message_windows::mode_offset) &
                          viewer_message_windows::low_bits_of_mode;
    const bool is_in_use = mode == viewer_message_windows::window_in_use ||
                           mode == viewer_message_windows::help_is_closing;
    return is_in_use && viewer_prompt::scale(memory, window) > 0;
}

inline Dialog dialog(const viewer_shop::Ram& r){
    const auto manager=r.u32(0x021299ec),active=r.u32(0x021299f0);
    if(manager%4 || !r.ok(manager,4))return {};
    Dialog found;
    bool has_other=false;
    const bool knows_messages=!viewer_message_layer::do_pages_know_nothing();
    uint32_t previous=0,node=r.u32(manager);
    for(int count=0;node;++count){
        if(count>=128 || node%4 || !r.ok(node,8) || r.u32(node)!=previous)return {};
        if(r.ok(node,0x324) && r.u32(node+0x274)==node){
            auto mode=r.u32(node+0x270),phase=r.u32(node+0x288);
            int choices=r.u8(node+0x318),a=r.u16(node+0x320),b=r.u16(node+0x322);
            if(!knows_messages)has_other|=is_message_on_screen(r,node);
            else if(!choices && a==0xffff && b==0xffff && (mode==0x1066 || mode==0x1067) && node!=active){
                found={Overlay::help,mode==0x1066 && phase==2};
                found.window=node;
            }
            else if(viewer_jobs::is_question_with_two_answers(r,node) && (mode==0x66 || mode==0x70 || mode==0x76)){
                found={Overlay::confirm,mode==0x76 && phase==7 && node==active && r.u16(node+0x31c)<2};
                found.window=node;
                found.whole_height=r.u16(node+0x16)-4; // the window; its inside is 4 smaller (dev_prompt_motion.hpp)
                if(viewer_message::shows(r,node,question_group,cannot_change_back))
                    found.rows=rows_of_cannot_change_back(dev_game_language::read(r.p));
            }else has_other|=is_message_on_screen(r,node);
        }
        previous=node;node=r.u32(node+4);
    }
    return found.kind==Overlay::none && has_other?Dialog{Overlay::other}:found;
}
inline bool dialog_ink(uint32_t p){
    return p==0xcfe7df || p==0x1c243c || p==0xff4d0c || p==0xffcf6d || p==0xfff7b6 || p==0xff8600 || p==0xdf4500 ||
           p==0xffcf55 || p==0xffffa6 || p==0x002445 || p==0x00456d || p==0x00345d;
}
// The question sits at the lower right (owner choice B, Dec 8): every stat and its change and HP / MP stay in sight. It
// covers the abilities and Back. Its last row, the second answer, ends here whatever its height.
constexpr int question_foot = 209;
constexpr int question_width = 219;
constexpr int question_frame = 2; // above and below the words
constexpr int question_margin = 4; // the least space beside the words
constexpr int question_answers_height = 2 * viewer_question::row_height + 2;
constexpr int usual_question_rows = 2;
constexpr int usual_question_height = question_answers_height + usual_question_rows * viewer_question::row_height + 2;
constexpr int question_top = question_foot - usual_question_height - question_frame;

// The rows of EQUIPMENT beside the question, as unit_page::slot_at places them.
constexpr int first_slot_top = 51;
constexpr int slots_end = first_slot_top + viewer_fitting_room::equipment_slots * viewer_question::row_height;

// The top of the whole box for a question with this many rows of words. A higher box than the usual one covers a slot
// of EQUIPMENT completely or not at all.
inline int question_box_top(int rows) {
    const int extra_rows = std::max(0, rows - usual_question_rows);
    const int top = question_top - extra_rows * viewer_question::row_height;
    if (top >= slots_end || top < first_slot_top) {
        return top;
    }
    return top - (top - first_slot_top) % viewer_question::row_height;
}

// The words of a question that is wider than our box. `room` is the place above the answers; what it is higher than the
// words is shared out above and below them.
inline void question_words(Canvas& c, const uint32_t* lower, const std::vector<viewer_question::Word>& words,
                           const viewer_question::Arrangement& text, Rect room) {
    const int text_y = room.y + (room.h - text.rows * viewer_question::row_height) / 2;
    for (size_t i = 0; i < words.size(); ++i) {
        const int word_y = text_y + text.places[i].row * viewer_question::row_height;
        viewer_shop_cards::ink(lower, c, words[i].place, room.x + text.places[i].x, word_y, viewer_question::is_letter);
    }
}

// The question with its two answers. `source` is the inside of the game's own box on the lower screen. While the box
// opens and closes it is smaller, and ours is smaller by as much.
inline void draw_question(Canvas& c, Layout& hits, const uint32_t* lower, Rect source, const Dialog& question) {
    const int box_width = std::min(source.w, question_width);
    const int x = 375 - box_width;
    const int answers = std::max(0, source.h - question_answers_height);
    const int answers_y = question_foot - source.h + answers;

    std::vector<viewer_question::Word> words;
    viewer_question::Arrangement text;
    const int first_line = answers % viewer_question::row_height;
    if (source.w > question_width) {
        words = viewer_question::find_words(lower, {source.x, source.y + first_line, source.w, answers - first_line});
        text = viewer_question::arrange(words, box_width * 4 / 5, box_width - 2 * question_margin, usual_question_rows);
    }
    int box_height = source.h + 2 * question_frame;
    const int rows = std::max(question.rows, text.rows);
    if (rows > usual_question_rows) {
        const int whole_height = question_foot + question_frame - question_box_top(rows);
        const int whole_source = std::max(source.h, question.whole_height);
        box_height = whole_height * source.h / whole_source;
    }
    const int box_top = question_foot + question_frame - box_height;
    box(c, x - 2, box_top, box_width + 4, box_height, 0x123449, 0x75dfd7, 0x247d86);

    if (source.w > question_width) {
        const int margin = words.empty() ? 0 : words.front().place.x - source.x;
        const int text_top = box_top + question_frame + first_line;
        question_words(c, lower, words, text, {x + margin, text_top, box_width - margin, answers_y - text_top});
        viewer_shop_cards::ink(lower, c, {source.x, source.y + answers, box_width, source.h - answers}, x, answers_y,
                               dialog_ink);
    } else {
        viewer_shop_cards::ink(lower, c, source, x, question_foot - source.h, dialog_ink);
    }
    if (question.ready && source.h >= 60) {
        for (int i = 0; i < 2; ++i) {
            const int row = i * viewer_question::row_height;
            hits.map({source.x + 4, source.y + answers + row, box_width - 8, viewer_question::row_height}, x + 4,
                     answers_y + row);
        }
    }
}

// The game's Help box or its question over Change Jobs. The game's own formatted words, its selection and the movement
// of its box are kept; the same translation maps a pointer back into the real dialog. Help sits over the job list.
inline void draw_dialog(Canvas& c, Layout& hits, const uint32_t* lower, Rect source, const Dialog& message,
                        int lower_help = 0) {
    if (message.kind == Overlay::confirm) {
        draw_question(c, hits, lower, source, message);
        return;
    }
    const int x = std::max(3, help_middle - source.w / 2);
    const int y = std::max(help_top + 2, help_top + 6 + (54 - source.h) / 2) + lower_help;
    box(c, x - 2, y - help_frame_above, source.w + 4, source.h + help_frame_above + help_frame_below, 0x123449, 0x75dfd7,
        0x247d86);
    viewer_shop_cards::ink(lower, c, source, x, y, dialog_ink);
}
inline void help_pill(Canvas& c,const DrawData& d,const uint32_t* lower,bool open){
    viewer_shop_cards::button_body(c,help_button.x,help_button.y,help_button.w);
    const char* label=d.word(open?viewer_words::close_help:viewer_words::help);
    const int group=16+viewer_shop_cards::advance(d,label);
    int x=help_button.x+(help_button.w-group)/2;
    viewer_shop_cards::ink(lower,c,{167,177,12,13},x,help_button.y+1,[](uint32_t v){
        return v==0 || v==0x6d6d5d || v==0xaeae96 || v==0xffffef;
    });
    viewer_clan::label(c,d,x+16,help_button.y,label,0xe7a634,0xcf8e3c,0x382818);
}
inline void back_pill(Canvas& c,const DrawData& d,Rect b=back_button){
    viewer_shop_cards::button_body(c,b.x,b.y,b.w);
    viewer_clan::draw_badge(c,d,b.x+5,b.y+2,"B");
    viewer_clan::label(c,d,b.x+20,b.y,d.word(viewer_words::back),0xe7a634,0xcf8e3c,0x382818);
}
#include "dev_jobs_accept_card.hpp"
// v0.4.3 (owner, Dec 12: "Yes, B + rework"): the Unit Info roster while no card is up (a card not ready yet, a fade, a
// screen between two cards) is shown at the same place as every Unit Info card (viewer_jobs::roster_scene), not stretched
// over the whole window, so a hand-off between a card and the game's own screen never moves or rescales the grid. Only
// while the frame shows the roster's own floor (viewer_jobs::roster_floor). Taps reach the game 1:1 (DS = canvas -12,-24).
struct PlainRoster {
    Canvas canvas;
    Layout hits;
    bool visible=false;
    void update(bool unit_menu,bool card,const uint32_t* wide,int stride){
        hits.pieces.clear();visible=false;
        if(!unit_menu || card || !wide || stride<=256 || !viewer_jobs::roster_floor(wide,stride))return;
        viewer_jobs::roster_scene(canvas,wide,stride);
        hits.map({0,0,256,192},viewer_jobs::roster_x+(stride-256)/2,viewer_jobs::roster_y);
        visible=true;
    }
};
struct State {
    Canvas canvas,list_pixels;
    viewer_parts::Seen<viewer_jobs_list::Place> list_place; // the game's list, as this picture shows it
    Layout hits;
    uint32_t record=0;
    int list_job=-1; // The equipped job owns the gold label in a cached list.
    viewer_jobs_portrait::Portrait face{};
    const viewer_jobs_portrait::Portrait* face_source=nullptr;
    int prior_choice=-1;
    bool visible=false,can_help=false,can_back=false,changing_job=false;
    dev_game_language::Language language=dev_game_language::Language::english; // of the card drawn last
    // The accept moment (dev_jobs_accept_card.hpp): whether the card stood down for this change, and the
    // logged phase (0 off, 1 page, 2 none).
    bool accept_declined=false;
    int accept_phase=0;
    // B (cancel) while the Change Jobs question is up or closing: no class change, wherever the cursor is (spare
    // build 67 jobsnoyes: B pressed on Yes at 21300 started the accept card for 21307-21313). The game's held buttons
    // (0x02125fe4; developer save states of jobsaccept and jobsnoyes: A = 1, B = 2 from 21301 to 21304 while the box
    // closes; the box itself closes the same way for both answers).
    bool cancelled=false;
    static constexpr uint32_t held_buttons=0x02125fe4;
    std::array<int,8> accept_change{}; // the change column shown on the previous frame
    // Hand-off dissolve (owner, Dec 12: "i think we shouldn't have much snapping ... or at least smoother
    // movement"): when the Jobs card hands over to the accept card, or back, the panels of the one fade into the other
    // over fade_frames pictures instead of switching in one. The roster layer (floor, units, plinths, portrait) is never
    // faded where both pictures show it: it lies on the same pixels in both cards, and the game starts sliding the roster
    // during the entry fade (jobsaccept 21311-21317), so a fading still copy would trail it (build 64: a ghost of the
    // units and the portrait on 21311-21314; build 66, units only marked: a faint crystal and portrait where they had
    // been). shown: the card drawn last (0 none, 1 Jobs card, 2 accept card, 3 Jobs card without its list).
    // mark: per pixel of the current picture, 0xff000000|pixel where it shows the roster layer (set while drawing).
    static constexpr int fade_frames=8;
    int shown=0,fade_left=0;
    Canvas fade_from;
    std::vector<uint32_t> mark,fade_mark;
    void begin(int card){
        if(card!=shown){
            fade_left=0;
            if(shown && card && canvas.size()==static_cast<size_t>(width)*height){
                fade_from=canvas;fade_mark=mark;fade_left=fade_frames;
            }
        }
        shown=card;
        mark.assign(static_cast<size_t>(width)*height,0u);
    }
    void dissolve(){
        // A mark stays only where nothing was drawn over it afterwards.
        for(size_t i=0;i<mark.size() && i<canvas.size();++i)
            if(mark[i] && (mark[i]&0xffffffu)!=(canvas[i]&0xffffffu))mark[i]=0;
        if(fade_left<=0 || fade_from.size()!=canvas.size())return;
        const uint32_t a=static_cast<uint32_t>(fade_left*256/(fade_frames+1)),b=256u-a;
        const bool marks=fade_mark.size()==canvas.size() && mark.size()==canvas.size();
        for(size_t i=0;i<canvas.size();++i){
            if(marks && fade_mark[i] && mark[i])continue; // the game's picture in both: the live one
            const uint32_t p=fade_from[i],q=canvas[i];
            canvas[i]=((((p>>16)&255u)*a+((q>>16)&255u)*b)>>8<<16)|((((p>>8)&255u)*a+((q>>8)&255u)*b)>>8<<8)|
                      (((p&255u)*a+(q&255u)*b)>>8);
        }
        --fade_left;
    }
    // Another unit: the game takes its list away in one picture and slides the new one in. The page around it changes at
    // once, as the game's does; the old list and its two buttons fade.
    void fade_list_out(const Canvas& before,int list_top){
        fade_from=canvas;fade_mark=mark;fade_left=fade_frames;
        for(const Rect& r:{Rect{jobs_list.x-1,list_top,147,106},help_button,back_place(language)})
            for(int y=r.y;y<r.y+r.h;++y)for(int x=r.x;x<r.x+r.w;++x){
                const size_t i=static_cast<size_t>(y)*width+static_cast<size_t>(x);
                fade_from[i]=before[i];fade_mark[i]=0;
            }
    }
    void log_accept(int phase){
        if(phase==accept_phase)return;
        accept_phase=phase;
        static const char* const names[]={"off","page","none"};
        std::fprintf(stderr,"DEV_JOBS_ACCEPT phase=%s\n",names[phase]);
    }
    // The class-change animation after Yes: the game's roster with the unit's page around it, as the game's
    // upper page shows it on that frame.
    void accept_frame(const uint32_t* upper,const uint32_t* wide,int stride,const Tracker& t,
                      const viewer_law::Assets& assets,const viewer_shop::IconMemory& icons){
        hits.pieces.clear();
        if(accept_declined){log_accept(2);shown=0;fade_left=0;return;}
        const auto sheet=accept::from_tracker(t,upper,&accept_change);
        accept_change=sheet.change;
        begin(2);
        if(!accept::draw(canvas,DrawData{&assets},sheet,upper,wide,stride,icons,&mark)){
            accept_declined=true;log_accept(2);shown=0;fade_left=0;return;
        }
        dissolve();
        visible=true;
        log_accept(1);
    }
    viewer_message_layer::ShownByPage messages; // the question and the help this page draws itself
    void update_list_job(int job){
        if(job!=list_job){list_pixels.clear();list_job=job;}
    }
    void reset(){leave_page();list_place.reset();}
    // Everything but the place of the game's list, which is read on every picture.
    void leave_page(){shown=0;fade_left=0;log_accept(0);accept_declined=false;accept_change={};cancelled=false;visible=can_help=can_back=changing_job=false;prior_choice=-1;record=0;hits.pieces.clear();list_pixels.clear();face={};face_source=nullptr;}
    uint32_t key_at(int x,int y)const{
        if(!visible)return 0;
        if(can_help && help_button.contains(x,y))return DEV_BUTTON_Y;
        if(can_back && back_place(language).contains(x,y))return DEV_BUTTON_B;
        return 0;
    }
    void update(const uint32_t* upper,const uint32_t* lower,const uint32_t* wide,int stride,const Tracker& t,
                const viewer_law::Assets& assets,const viewer_shop::IconMemory& icons,const uint8_t* ram){
        const bool was_visible=visible;
        hits.pieces.clear();visible=can_help=can_back=false;messages.clear();
        list_place.step(viewer_jobs_list::read_place({ram}));
        if(!ram || !lower || !upper || !t.active || !t.unit_menu || !t.unit.ok || !t.unit.roster ||
           !assets.font.ok() || !assets.page_art.ok()){leave_page();return;}
        Canvas last_unit; // another unit by L or R: the picture with the old one's list
        if(record!=t.unit.record){
            if(was_visible && shown==1 && t.step==viewer_fitting_room::Step::change_job)last_unit.swap(canvas);
            leave_page();record=t.unit.record;
        }
        if(!wide || stride<256){wide=lower;stride=256;}
        const auto& page=t.menu_state;
        if(t.step!=viewer_fitting_room::Step::change_job){
            if(was_visible && t.step==viewer_fitting_room::Step::choose_unit && !t.set_abilities && list_place.now.is_on_screen){
                visible=true;return; // The retiring Jobs widget is still travelling off the parent; no old targets.
            }
            list_pixels.clear();changing_job=false;prior_choice=-1;face={};face_source=nullptr;log_accept(0);shown=0;fade_left=0;
            return;
        }
        const auto modal=dialog(viewer_shop::Ram{ram});
        messages.add(modal.window);
        if(modal.kind==Overlay::other){
            if(was_visible){visible=true;return;}
            shown=0;fade_left=0;return; // no picture to keep: the game's own two screens until it is gone
        }
        const bool focused=page.page==UnitMenuPage::jobs;
        const auto columns=list_columns(dev_game_language::read(ram));
        const bool landed=list_place.now.is_standing;
        update_list_job(t.unit.job);
        if(page.page==UnitMenuPage::job_confirmation)prior_choice=page.choice;
        if(modal.kind==Overlay::confirm){
            const viewer_shop::Ram r{ram};
            const uint32_t held=r.ok(held_buttons,2)?r.u16(held_buttons):0u;
            if(modal.ready && !held)cancelled=false;   // the question is up again, nothing answered yet
            if((held&2u) && !(held&1u))cancelled=true; // B: the question closes without a change
        }
        if((focused && landed) || (changing_job && list_place.now.is_on_screen)){changing_job=false;prior_choice=-1;cancelled=false;}
        // A state can start inside the animation, with no earlier confirmation in this window.
        if (t.restored_job_change && modal.kind == Overlay::none && !focused && !landed) {
            changing_job = true;
            accept_declined = false;
            accept_change = {};
        }
        if(prior_choice==0 && !cancelled && modal.kind==Overlay::none && !focused && !landed){
            if(!changing_job){accept_declined=false;accept_change={};}
            changing_job=true;
        }
        // After Yes: the game's whole class-change animation, with the unit's page around it (v0.4.3).
        if(changing_job){accept_frame(upper,wide,stride,t,assets,icons);return;}
        log_accept(0);
        // v0.4.3 B + rework: the accept card's scene and panels (band with the highlighted job's change column, emblem
        // with HP / MP, EQUIPMENT, ABILITIES, with the decorations) at the accept card's places, so the hand-off to it
        // and back only dissolves the JOBS list, the pills and the question. The game's portrait and HP card are part
        // of the scene. A page whose names cannot fit shows the game's own screen.
        const DrawData d{&assets};
        const auto sheet=accept::from_tracker(t,upper);
        language=d.language();
        const int stats=accept::stat_rows(d,true),list_top=jobs_list.y+lower_by(language)-1;
        if(!wide || stride<=256 || !accept::fits_all(d,sheet,upper,stats)){shown=0;fade_left=0;return;}
        // The JOBS list also fades in and out: it can be read only once it has landed, so it appeared in one picture
        // over the fading Unit Menu, and left in one when a job was chosen (route jobs, 20867 and 21107).
        const bool list_up=modal.kind!=Overlay::confirm && ((focused && landed) || !list_pixels.empty());
        begin(list_up?1:3);
        visible=true;
        accept::scene(canvas,wide,stride,&mark);
        accept::panels(canvas,d,sheet,upper,icons,stats);
        if(modal.kind!=Overlay::confirm){
            if(focused && landed){
                list(canvas,d,hits,lower,page,modal.kind==Overlay::none,columns);
                if(modal.kind==Overlay::none){
                    list_pixels.resize(147*106);
                    for(int y=0;y<106;++y)std::copy_n(canvas.data()+(list_top+y)*width+jobs_list.x-1,147,list_pixels.data()+147*y);
                }
            }
            if(!list_pixels.empty() && (!landed || !focused)){
                for(int y=0;y<106;++y)std::copy_n(list_pixels.data()+147*y,147,canvas.data()+(list_top+y)*width+jobs_list.x-1);
            }
            if(focused && landed){
                help_pill(canvas,d,lower,modal.kind==Overlay::help);
                can_help=modal.kind==Overlay::none || modal.ready;
            }else if(landed && t.unit_wait && !list_pixels.empty()){
                // L or R: the list has no cursor two pictures before the page changes. The DS still shows both buttons.
                help_pill(canvas,d,lower,false);
                back_pill(canvas,d,back_place(d.language()));
            }
        }
        // The "Proceed?" box covers the Back pill, so it is neither drawn nor tappable then (B on the pad still works).
        if(focused && landed && modal.kind!=Overlay::confirm){
            back_pill(canvas,d,back_place(d.language()));
            can_back=modal.kind==Overlay::none || modal.ready;
        }
        if(modal.kind!=Overlay::none){
            auto area=viewer_item_cards::message_box(lower);
            if(area.w)draw_dialog(canvas,hits,lower,area,modal,lower_by(language));
        }
        if(!list_up && last_unit.size()==canvas.size())fade_list_out(last_unit,list_top);
        dissolve();
    }
};
}
