#pragma once
#include <utility>
#include "dev_shop_cards.hpp"
#include "dev_name_gaps.hpp"
#include "dev_round_marks.hpp"
#include "dev_text_rows.hpp"
#include "dev_window_page_memory.hpp"
#include "dev_prompt_motion.hpp"
#include "dev_message_layer.hpp"
#include "dev_picture_limits.hpp"

namespace viewer_bazaar {
using viewer_clan::Rect;
using Screen=const uint32_t*;
using Canvas=std::vector<uint32_t>;
enum class Page {none,transition,recipes,materials,confirm,other_message};
// box: the game's own question window; size: how far it has opened (dev_prompt_motion.hpp).
// notices: every other message window over the page (instructions on a first visit, and any the game may still show).
struct Notice {Rect at{};int size=0;uint32_t window=0;}; // window: its address
struct Notices {std::array<Notice,3> all{};int n=0;};
// How the game moves the parts of a page (0..4096 = in place; a sine over 12 pictures for the list): the list, the
// words under it with the category above it, and the Back button. `out`: the page is leaving.
struct Slide {
    static constexpr int full=viewer_parts::in_place;
    int list=full,words=full,back=full;bool out=false;
    int remove = full; // the button "Remove", only while it leaves: it goes before the list does
    bool still()const{return list==full && words==full && back==full;}
};
struct Reading {
    Page page=Page::none;int cursor=-1;bool interactive=false;Rect box{};int size=0;int kinds=3;Notices notices{};Slide slide{};
    int slot = -1; // which of the recipe's sorts of loot the player chooses for, from 0; -1: none
    uint32_t question = 0; // the address of the question's window
};

// The two questions of the materials page: buying (157 wide) and "Clear selections and return to the
// shop?" (wider). Same window, same two answers, only as wide as its words. The words must fit ours.
inline bool question_window(Rect b){
    return b.h==56 && b.w>=100 && b.w<=199 && b.x+b.w<=256 && b.y>=56 && b.y<=80;
}

// The materials page is there as long as its list is. Its other parts leave the game's list of parts before that: the
// picker first (5283), then the owner and the words (5291), the list last (5300, eight pictures after the words).
constexpr uint32_t materials_list = 0x0210ba24u;
constexpr uint32_t materials_words = 0x0210b2c0u; // the description, with the category above it

// The part with the category's name also knows which of the recipe's sorts of loot that category is.
inline int slot_being_filled(const viewer_parts::Ram& ram) {
    constexpr uint32_t slot_in_part = 0x1c9;
    constexpr int slots = 3;
    const viewer_parts::Part words = viewer_parts::find(ram, materials_words);
    if (!words.object || !ram.ok(words.object, slot_in_part + 1)) {
        return -1;
    }
    const int slot = ram.u8(words.object + slot_in_part);
    return slot < slots ? slot : -1;
}

constexpr uint32_t back_line = 0x4a, remove_line = 0x4b;
inline viewer_parts::Part button(const viewer_parts::Ram& ram, uint32_t line) {
    constexpr uint32_t button_line = 0x020deb14u;
    viewer_parts::Part found;
    for (const auto& [object, kind] : viewer_parts::open_parts(ram)) {
        if (kind == button_line && ram.u32(object + 0x7c) == line) {
            found = viewer_parts::part(ram, object);
        }
    }
    return found;
}

inline Slide slide(const viewer_parts::Ram& ram, Page page) {
    if (page == Page::transition) return {0, 0, 0, true};

    const int back = button(ram, back_line).way;
    if (page == Page::recipes) {
        const viewer_parts::Part box = viewer_parts::find(ram, viewer_page_memory::list_box);
        return {box.way, box.way, back, box.closing};
    }
    const viewer_parts::Part list = viewer_parts::find(ram, materials_list);
    const bool is_out = list.leaving || !list.up;
    const viewer_parts::Part remove = button(ram, remove_line);
    const int remove_way = remove.leaving ? remove.way : Slide::full;
    return {list.way, viewer_parts::find(ram, materials_words).way, back, is_out, remove_way};
}
inline Reading read(const uint8_t* ram){
    namespace pm=viewer_page_memory;
    const pm::Mem m{ram};pm::Widgets w;
    if(!pm::read_widgets(m,w))return {};
    const auto bazaar=pm::bazaar_visit(m,w);
    if(!bazaar.open)return {};
    Page page=Page::transition;
    if(w.has(pm::loot_list) && w.has(materials_list))page=Page::materials;
    else if(w.has(pm::list_box) && !w.has(pm::loot_picker) && !w.has(pm::loot_list))page=Page::recipes;
    const auto manager=m.u32(0x021299ec),active=m.u32(0x021299f0);
    if(!m.ok(manager,4) || (manager&3u))return {Page::other_message};
    auto node=m.u32(manager);uint32_t prev=0;bool message=false;
    bool focused=false,moving=false;
    for(unsigned i=0;i<w.n;++i){
        if(w.cls[i]==materials_words || w.cls[i]==pm::loot_owner)
            moving|=(m.u32(w.obj[i]+0x78)&0x100)!=0;
        if((page==Page::recipes && w.cls[i]==pm::list_box) ||
           (page==Page::materials && w.cls[i]==materials_list)){
            const auto list=m.u32(w.obj[i]+8);
            focused|=m.u32(list)==0x020b31e8 && m.u32(w.obj[i]+0x78)==7 && (m.u32(list+0x78)&0x10)!=0;
        }
    }
    Reading result{page,-1,focused && !moving};
    result.slide=slide({ram},page);
    // The picker takes the player's choice. Without it the page still stands for a picture, but is left.
    const bool is_left=page==Page::materials && !w.has(pm::loot_picker);
    result.interactive&=!result.slide.out && !is_left;
    Notices notices;
    for(unsigned count=0;node;++count){
        if(count>=128 || !m.ok(node,8) || (node&3u) || m.u32(node)!=prev)return {Page::other_message};
        if(m.ok(node,0x324) && m.u32(node+0x274)==node){
            // An answered window adds 0x40 while it closes: 0x16 -> 0x56 (leaving question, p102 5420-5421).
            const auto options=m.u32(node+0x320),mode=m.u32(node+0x270),kind=mode&~0x40u;
            const int row=int(m.u32(node+0x31c)&0xffff);
            const auto at=m.u32(node+0x10),extent=m.u32(node+0x14);
            const Rect box{int(at&0xffff),int(at>>16),int(extent&0xffff),int(extent>>16)};
            const int size=std::clamp<int>(static_cast<int16_t>(m.u32(node+0x1a8)&0xffff),0,viewer_prompt::full);
            if(message || page!=Page::materials || !question_window(box) || (m.u32(node+0x318)&0xff)!=2 ||
               (options&0xffff)==0xffff || (options>>16)==0xffff ||
               (options&0xffff)==(options>>16) || (kind!=0x16 && kind!=0x06 && kind!=0x10)){
                // Not one of the two questions: the page stays and the window is shown over it as it is.
                if(notices.n==int(notices.all.size()) || box.w<16 || box.h<16 || box.x+box.w>256 || box.y+box.h>192)
                    return {Page::other_message};
                notices.all[size_t(notices.n++)]={box,size,node};
                prev=node;node=m.u32(node+4);continue;
            }
            message=true;
            result=(mode==0x16 && m.u32(node+0x288)==7 && active==node && row<2)?
                Reading{Page::confirm,row,true}:Reading{Page::transition};
            result.box=box;
            result.size=size;
            result.question = node;
        }
        prev=node;node=m.u32(node+4);
    }
    result.kinds=bazaar.kinds;
    if (page == Page::materials) {
        result.slot = slot_being_filled({ram});
    }
    result.notices=notices;
    return result;
}

// Outside the screen: the brown of its floor, which every reader below leaves out.
inline uint32_t pixel(Screen s,int x,int y){return y<0 || y>=192 || x<0 || x>=256?0x753428u:s[y*256+x]&0xffffffu;}
constexpr int recipes_y=8,materials_y=25,not_there=-1000;
inline int header_y(Screen lower,bool recipe){
    // Both list widgets slide vertically before settling. The recipes come from above: their lower edge is the
    // first to be seen, 106 lines under the header. The materials come from below, with their ten-pixel header first.
    if(recipe)for(int y=114;y>=8;--y){
        // The line under the fifth row: the list's ground, or the marked row, right above it and not below.
        const auto ground=[&](int row){const auto p=pixel(lower,233,row);return p==0x8e4534 || p==0xff7d4d;};
        if(pixel(lower,233,y)!=0x652c2c || ground(y+1))continue;
        bool rows=true;
        for(int i=1;i<=8;++i)rows&=ground(y-i);
        if(rows)return y-106;
    }
    for(int y=4;y<=(recipe?45:180);++y)
        if(pixel(lower,6,y)==0x4d1c1c && pixel(lower,6,y-1)!=0x4d1c1c &&
           pixel(lower,6,y+9)==0x4d1c1c)return y;
    return not_there;
}
inline bool text_pixel(uint32_t p){
    return p==0x3c1c1c || p==0xdfd7cf || p==0x381818 || p==0xdbd3cb;
}
inline bool warm_back(uint32_t p){
    const int r=int(p>>16),g=int((p>>8)&255),b=int(p&255);
    return r>=86 && g>=36 && g<150 && b<99 && 100*r>=145*g && g<=b+65;
}
// The bare category strip on the materials page: its reds, its black edges and the dark blue wall above it.
inline bool strip_back(uint32_t p){
    const int r=int(p>>16),g=int((p>>8)&255),b=int(p&255);
    return p==0 || (b>r && b<0x34) || (r>=0x60 && r<=0x8a && g>=0x20 && g<=0x40 && b>=0x20 && b<=0x34);
}
constexpr int skip=-1;
struct Painter {
    Canvas& canvas;viewer_clan::Layout& hits;const viewer_law::Assets* assets;
    void box(Rect r,uint32_t edge,uint32_t fill){
        viewer_clan::rounded(canvas,r.x,r.y,r.w,r.h,3,edge);
        viewer_clan::rounded(canvas,r.x+1,r.y+1,r.w-2,r.h-2,2,fill);
    }
    const char* word(viewer_words::Word w)const{return viewer_clan::DrawData{assets}.word(w);}
    // Where a long name's full spelling begins in the header: behind the page's title, which is longest in French.
    int after_title()const{
        const viewer_clan::DrawData d{assets};
        return std::max(65,15+viewer_shop_cards::advance(d,d.word(viewer_words::bazaar))+5);
    }
    void label(int x,int y,const char* s,bool dark=false){
        viewer_clan::label(canvas,{assets},x,y,s,dark?0xd8b985:0x512d24,dark?0xf1d5a1:0x7c422a,dark?0x573023:0xffefcd);
    }
    template<class F>void draw(Screen s,Rect src,int x,int y,F ink){
        for(int j=0;j<src.h;++j)for(int i=0;i<src.w;++i){
            if(src.y+j<0 || src.y+j>=192 || src.x+i>=256)continue;
            const int p=ink(pixel(s,src.x+i,src.y+j));
            if(p!=skip)picture_limits::set_page_pixel(canvas,x+i,y+j,static_cast<uint32_t>(p));
        }
    }
    static int paper_text(uint32_t p){
        if(p==0xdfd7cf || p==0xdbd3cb)return 0x573023;
        if(p==0x3c1c1c || p==0x381818)return 0xe8c993;
        if(p==0x6d6965)return 0x78664e; // Materials this recipe cannot use.
        if(p==0x1c0c0c)return 0xe4c998;
        return skip;
    }
    static int light_text(uint32_t p){return text_pixel(p)?int(p):skip;}
    static int original(uint32_t p){return int(p);}
    static int on_merchant(uint32_t p){return warm_back(p)?skip:int(p);}
    // The letters keep their size. A long name gets narrower between its words (dev_name_gaps.hpp). One that is still
    // too wide ends with three dots, and the title has it in full while its row is marked.
    bool row_name(Screen s,int sy,int x,int y,int available,bool selected){
        std::vector<bool> ink(127);int end=0;
        for(int i=0;i<127;++i)for(int j=0;j<16;++j)
            if(paper_text(pixel(s,36+i,sy+j))!=skip){ink[size_t(i)]=true;end=i+1;break;}
        if(!end)return false;
        const std::vector<int> columns = viewer_name_gaps::columns_to_draw(ink, available);
        const int wanted = static_cast<int>(columns.size());
        const bool dense=wanted>available;
        const int limit=std::min(wanted,available-(dense?5:0));
        for(int dx=0;dx<limit;++dx)draw(s,{36+columns[size_t(dx)],sy,1,16},x+dx,y,paper_text);
        if(dense){
            for(int i=0;i<3;++i)picture_limits::set_page_pixel(canvas,x+limit+i*2,y+11,0x573023);
            if(selected)draw(s,{36,sy,127,16},after_title(),12,[](uint32_t p){
                return p==0x6d6965?0xd5c7a0:p==0x1c0c0c?0x563323:light_text(p);});
        }
        return true;
    }
    void chart_ground(){box({220,32,154,143},0x765333,panel);}
    void shell(){
        viewer_clan::system_paper(nullptr,canvas);
        viewer_clan::card(canvas,5,6,374,209);
        box({9,9,366,21},0xc89a60,0x7b3e2d);
        box({10,32,207,143},0xa47c53,0xe9cd95);
        chart_ground();
        viewer_clan::band(canvas,12,174,359,1,0xb49365);
        label(15,12,word(viewer_words::bazaar));
    }
    // The upper screen fades in from black after the list has come (first visit, 7717-7729): how bright it is there,
    // 0..16, read from a row's own ground. 16 when that is neither of its two colours.
    static constexpr uint32_t panel=0x176870;
    static uint32_t faded(uint32_t c,int light){
        const uint32_t k=uint32_t(light);
        return ((c>>16)*k/16)<<16|((c>>8&255)*k/16)<<8|(c&255)*k/16;
    }
    static bool close(uint32_t a,uint32_t b){
        const auto near_=[&](int s){return std::abs(int(a>>s&255)-int(b>>s&255))<=4;}; // the screen has 6 bits a colour
        return near_(16) && near_(8) && near_(0);
    }
    static int row_light(uint32_t ground){
        for(int k=0;k<16;++k)if(close(ground,faded(0x69cb9a,k)) || close(ground,faded(0xfbba41,k))){
            const bool picked=(ground>>16)>(ground>>8&255);
            return std::clamp(int(picked?((ground>>16)*16+0x7d)/0xfb:((ground>>8&255)*16+0x65)/0xcb),0,16);
        }
        return 16;
    }
    // After a purchase the upper screen brightens to white (6828-6839): how white the row's own ground is, 0..16.
    static uint32_t whitened(uint32_t c,int white){
        const auto part=[&](int s){const uint32_t v=c>>s&255;return (v+(255-v)*uint32_t(white)/16)<<s;};
        return part(16)|part(8)|part(0);
    }
    static int row_white(uint32_t ground){
        for(int k=0;k<=16;++k)if(close(ground,whitened(0x69cb9a,k)) || close(ground,whitened(0xfbba41,k)))return k;
        return 0;
    }
    void chart_white(int white){
        for(int y=33;y<174;++y)for(int x=221;x<373;++x){auto& p=canvas[size_t(y)*viewer_clan::width+size_t(x)];p=whitened(p,white);}
    }
    // Three rows of loot and the item they make, one above the other as on the DS. The item's box has room for the DS
    // grade boxes whole (26 rows: the letter, the mark under it and their lower edge). Its name stands 3 rows lower than
    // those boxes, as on the DS. A name so long that it reaches over them stands above them instead: the rows of loot are
    // then a little lower and touch.
    struct ChartPlace {int row,step,row_h,item,name,grades;};
    static constexpr ChartPlace short_name_place{34,36,34,142,147,144},long_name_place{33,32,32,130,130,145};
    static constexpr int grade_h=26;
    // The border round the slot that is being filled. The game shows it only while the materials stand.
    static constexpr uint32_t slot_border = 0x00ebcb;
    static bool has_slot_border(Screen upper, int kinds) {
        constexpr int column = 175, first_border_row = 20, from_row_to_row = 32;
        for (int row = 0; row < kinds; ++row) {
            if (pixel(upper, column, first_border_row + from_row_to_row * row) == slot_border) return true;
        }
        return false;
    }
    // Two pixels wide: the slot's own edge and the free line outside it. The grades begin right inside the edge. The first
    // slot under a long name touches the panel's edge, which stays whole.
    void slot_with_border(Rect slot, uint32_t fill) {
        constexpr int panel_inside_top = 33;
        const int top = std::max(slot.y - 1, panel_inside_top);
        const int bottom = slot.y + slot.h + 1;
        viewer_clan::rounded(canvas, slot.x - 1, top, slot.w + 2, bottom - top, 3, slot_border);
        viewer_clan::rounded(canvas, slot.x + 1, slot.y + 1, slot.w - 2, slot.h - 2, 2, fill);
    }
    // kinds: how many sorts of loot this recipe takes. The DS draws that many rows and leaves the rest free.
    // slot: the one that is being filled.
    void chart(Screen upper,int kinds,int slot=-1){
        const int marked = slot < kinds && has_slot_border(upper, kinds) ? slot : -1;
        const int lit_rows=kinds?row_light(pixel(upper,175,30)):16;
        // The box with the recipe's name comes up from the lower edge, 8 rows a picture, and goes down again (first
        // visit, 8008-8012). `low`: how far it is still under its place, by its own upper edge.
        constexpr int box_way=38;
        int low=0;
        if(lit_rows==16)for(int y=154;y<192;++y)if(pixel(upper,144,y)==0x924138){if(pixel(upper,144,y-1)==0xba6141)low=y-154;break;}
        const bool reward=low || (lit_rows>=4 && close(pixel(upper,144,168),faded(0x924138,lit_rows)));
        bool long_name=false;
        if(reward)for(int y=158+low;y<std::min(175+low,192) && !long_name;++y)for(int x=84;x<184;++x){
            const auto p=pixel(upper,x,y);
            if(text_pixel(p) || (lit_rows>1 && lit_rows<16 && close(p,faded(0xdfd7cf,lit_rows)))){long_name=true;break;}
        }
        const ChartPlace& at=long_name?long_name_place:short_name_place;
        const int row_h=at.row_h;
        for (int turn = 0; turn < kinds; ++turn) {
            // The marked slot comes last: its border lies over the edge of the slot under it when they touch.
            const int row = (marked + 1 + turn) % kinds;
            // Under a long name the rows stand closer. They draw together on the way of its box.
            const int sy=23+row*32,wide=short_name_place.row+row*short_name_place.step;
            const int y=wide-(wide-at.row-row*at.step)*(box_way-low)/box_way;
            const uint32_t ground=pixel(upper,175,sy+7);
            if(const int light=row_light(ground);light<16){ // the row comes out of our panel as the DS row out of black
                const uint32_t fill=(ground>>16)>(ground>>8&255)?0xfbba41:0x69cb9a,under=faded(panel,16-light);
                if(!light)continue;
                box({223,y,148,row_h},under+faded(0x0a555f,light),under+faded(fill,light));
                const auto lit=[&](uint32_t p){
                    for(const uint32_t c:{fill,0x08828au,0x08718au,0x089a8au})if(close(p,faded(c,light)))return skip;
                    return int(under+faded(p,16));};
                draw(upper,{0,sy,17,18},226,y+1,lit);
                draw(upper,{20,sy,51,18},244,y+1,[&](uint32_t p){return close(p,faded(0xdfd7cf,light)) || close(p,faded(0x3c1c1c,light))?lit(p):skip;});
                draw(upper,{186,sy+1,65,16},303,y+1,lit);
                draw(upper,{72,sy+1,111,15},243,y+(long_name?16:18),lit);
                continue;
            }
            const bool picked=ground==0xfbba41;
            const uint32_t fill=picked?0xfbba41:0x69cb9a;
            if (row == marked) {
                slot_with_border({223, y, 148, row_h}, fill);
            } else {
                box({223, y, 148, row_h}, 0x0a555f, fill);
            }
            auto foreground=[&](uint32_t p){
                return p==fill || p==0x08828a || p==0x08718a || p==0x089a8a?skip:int(p);};
            draw(upper,{0,sy,17,18},226,y+1,foreground);
            draw(upper,{20,sy,51,18},244,y+1,light_text);
            draw(upper,{186,sy+1,65,16},303,y+1,foreground);
            // The complete chosen item fits on its own line under the category;
            // the game's empty slot remains visible until a material is chosen.
            draw(upper,{72,sy+1,111,15},243,y+(long_name?16:18),foreground);
        }
        if(!reward)return;
        const int y=at.item;
        if(lit_rows<16){
            const uint32_t under=faded(panel,16-lit_rows);
            box({223,y,148,173-y},under+faded(0x61362d,lit_rows),under+faded(0x924138,lit_rows));
            draw(upper,{9,158,long_name?144:80,16},225,at.name,[&](uint32_t p){return close(p,faded(0x924138,lit_rows))?skip:int(under+p);});
            draw(upper,{186,155,65,grade_h},304,at.grades,[&](uint32_t p){return int(under+p);});
            return;
        }
        const int top=y+low,name=at.name+low,grades=at.grades+low;
        const auto rows=[&](int h,int sy,int dy){return std::min({h,192-sy,173-dy});}; // what has come up on both screens
        if(top+3>173)return;
        box({223,top,148,173-top},0x61362d,0x924138);
        if(const int h=rows(16,158+low,name);h>0)
            draw(upper,{9,158+low,long_name?144:80,h},225,name,[](uint32_t p){return p==0x924138?skip:int(p);});
        if(const int h=rows(grade_h,155+low,grades);h>0)draw(upper,{186,155+low,65,h},304,grades,original);
    }
    // Moves what is drawn in `part` and leaves the empty card behind; nothing goes past the edges of `part`.
    void shift(const Canvas& blank,Rect part,int dx,int dy){
        if(!dx && !dy)return;
        Canvas from(size_t(part.w)*size_t(part.h));
        for(int y=0;y<part.h;++y)std::copy_n(canvas.data()+(part.y+y)*viewer_clan::width+part.x,part.w,from.data()+y*part.w);
        for(int y=0;y<part.h;++y)for(int x=0;x<part.w;++x){
            const int sx=x-dx,sy=y-dy;
            const size_t to=size_t((part.y+y)*viewer_clan::width+part.x+x);
            canvas[to]=sx>=0 && sx<part.w && sy>=0 && sy<part.h?from[size_t(sy*part.w+sx)]:blank[to];
        }
    }
    // The columns of the materials list. Three stars fill DS x 204..233, the scroll bar starts at 238 there and at 203
    // here: the stars end at 198, with the same four free pixels. The numbers lie on 147..164, one digit or two.
    static constexpr int held_x=140,rank_x=171;
    // The category's bar with its black edge, and the list under it.
    static constexpr Rect list_part{12,34,203,139},strip_part{12,34,203,22},under_strip{12,56,203,117},words_part{11,175,250,39},buttons_part{264,186,112,21};
    static int left(int way,int distance){return (distance*(Slide::full-way)+Slide::full/2)/Slide::full;} // to its place
    void moved(const Canvas& blank,const Slide& s,bool recipe,int header){
        int list=0;
        if(s.list<Slide::full){
            // The materials' list is taken from the game's list of parts long before its picture is out (7437, out at
            // about 7446): it is followed as long as its header can be seen.
            const int off=header==not_there || (recipe && !s.list)?1000:header-(recipe?recipes_y:materials_y);
            // The recipes' five rows are taller here, so they go a sixth further to be out at the same time.
            list=recipe?-std::min(off==1000?1000:-off*7/6,list_part.h):std::clamp(off,0,list_part.h);
        }
        if(!recipe){
            // As on the DS the bar comes down from the upper edge in one piece, its name, pictures and their shadow on it,
            // while the list comes up. It leaves upwards, row for row as far as the list has gone down.
            shift(blank,strip_part,0,-std::min(s.out?list:left(s.words,32),strip_part.h));
            shift(blank,under_strip,0,std::min(list,under_strip.h));
        }else shift(blank,list_part,0,list);
        shift(blank,words_part,0,std::min(left(s.words,recipe?49:96),words_part.h));
        shift(blank,buttons_part,std::min(left(s.back,137),buttons_part.w),0);
    }
    // part_way: the words are still moving. A line is then drawn when it has cleared the buttons it comes up between.
    void description(Screen lower,bool part_way=false){
        // Three full native 12-pixel lines fit beside the footer pills. Keep
        // each whole line; trimming the final scanlines would cut its letters.
        std::array<Rect,3> lines{};int count=0;bool previous=false;
        for(int y=124;y<(part_way?191:181);++y){
            bool ink=false;
            const int x0=y>=176?98:7,x1=y>=176?224:250;
            for(int x=x0;x<x1 && !ink;++x)ink=text_pixel(pixel(lower,x,y));
            if(ink){
                if(!previous){if(count==3)break;lines[count++]={7,y,243,0};}
                ++lines[count-1].h;
            }
            previous=ink;
        }
        int out=count==3?175:179;
        for(int i=0;i<count;++i){
            if(out+lines[i].h>214 || (part_way && lines[i].y+lines[i].h>170))break;
            draw(lower,lines[i],14,out,paper_text);out+=lines[i].h+1;
        }
    }
    void pill(Screen lower,bool remove,int moved=0){
        const int x=remove?267:338,w=remove?66:34;
        int sx=remove?4:230+moved,sy=-1;bool enabled=true;
        if(sx+8>255)return;
        for(int y=169;y<184 && sy<0;++y)for(int dx=0;dx<=(remove?0:1);++dx){
            // The cap of the game's round badge is six black pixels wide.
            const int left=sx+dx;
            if(pixel(lower,left+3,y)!=0 || pixel(lower,left+8,y)!=0 ||
               pixel(lower,left+5,y-1)==0)continue;
            const auto face=pixel(lower,left+5,y+1);
            if(face!=0xffffef && face!=0x7d7d75)continue;
            sy=y;sx=left;enabled=face==0xffffef;break;
        }
        if(sy<0)return;                      // it is on its way with the list: no button without its letter
        viewer_clan::rounded(canvas,x,188,w,17,6,0x68401f);
        viewer_clan::rounded(canvas,x+1,189,w-2,15,5,enabled?0xe7a634:0xb79556);
        draw(lower,{sx,sy,12,std::min(13,192-sy)},x+3,190,[](uint32_t p){
            return p==0 || p==0xffffef || p==0xaeae96 || p==0x6d6d5d ||
                   p==0x7d7d75 || p==0x555549 || p==0x34342c?int(p):skip;});
        if(remove)draw(lower,{18,sy,44,std::min(13,192-sy)},x+18,190,[](uint32_t p){
            return text_pixel(p) || p==0x6d6965 || p==0x1c0c0c?int(p):skip;});
        else draw(lower,{241,sy-1,12,std::min(14,193-sy)},x+17,189,[](uint32_t p){
            return p==0xc75d24 || p==0x7d2c14 || p==0xbe6514 || p==0xdf7d14 ||
                   p==0x612c10 || p==0x3c1408 || p==0x5d3008 || p==0x6d3c08?int(p):skip;}); // greyed on a first visit
        if(enabled && !moved)hits.map({sx,sy,remove?55:std::min(26,256-sx),std::min(15,192-sy)},x+2,189);
    }
    // "Remove" as it stands on the card, down to the card's edge.
    static constexpr Rect remove_part{267, 188, 66, 26};
    std::vector<uint32_t> copy(Rect part) const {
        std::vector<uint32_t> pixels;
        pixels.reserve(size_t(part.w) * size_t(part.h));
        for (int y = part.y; y < part.y + part.h; ++y) {
            const auto row = canvas.begin() + y * viewer_clan::width + part.x;
            pixels.insert(pixels.end(), row, row + part.w);
        }
        return pixels;
    }
    // On the DS the button leaves to the left and is gone after 94 of the 137 pixels of its way. Here the description
    // stands on its left, so it goes down, and is gone at the same time.
    void remove_leaving(const std::vector<uint32_t>& button, int way) {
        constexpr int whole_way = 137, until_gone = 94;
        const int down = left(way, whole_way) * remove_part.h / until_gone;
        for (int y = 0; y < remove_part.h - down && !button.empty(); ++y) {
            const int row = remove_part.y + down + y;
            std::copy_n(button.data() + y * remove_part.w, remove_part.w,
                        canvas.data() + row * viewer_clan::width + remove_part.x);
        }
    }
    // The two pictures beside the category's name. Each category has its own colours, so everything is copied that is not
    // the strip behind them. The strip's last row is its black edge on the DS, where the end of a shadow is not seen; on our
    // brown edge it was a dash. While the strip itself is dark or not there yet its colours are not known: nothing is copied.
    void category_icons(Screen lower,int above){
        const int bare=std::max(17-above,0); // a row of the strip that is on the screen as long as the pictures or their shadow are
        if(pixel(lower,186,bare)==0 || !strip_back(pixel(lower,186,bare)) || (pixel(lower,186,bare)>>16)<0x60)return;
        draw(lower,{190,0-above,45,20},147,35,[](uint32_t p){return strip_back(p)?skip:int(p);});
    }
    // Where the parts of a row stand. `mark_shift` is the way of the round mark from its DS column to ours. The picture
    // goes the same way in the materials' list, because the ring of a chosen row reaches into it. No recipe is ever
    // chosen: its mark is only copied up to the picture, and the name has the room of the ring. `name_room` ends one
    // blank column before the grades or the number held; every name of the three languages fits into it.
    struct RowPlaces {
        int mark_shift;
        int mark_columns;
        int picture;
        int picture_row; // the first row of the picture, counted from the row's own first one
        int name;
        int name_room;
    };
    static constexpr int ds_picture = 20;
    static constexpr RowPlaces recipe_row{3, ds_picture - viewer_round_marks::in_list_row.x, 21, 0, 37, 106};
    static constexpr int recipe_grades = 142;
    static constexpr RowPlaces material_row{6, viewer_round_marks::in_list_row.w, ds_picture + 6, 1, 42, 103};
    static int round_mark(uint32_t pixel) {
        return viewer_round_marks::is_mark(pixel) ? static_cast<int>(pixel) : skip;
    }
    void row_mark(Screen lower, int ds_row, int y, const RowPlaces& places) {
        const Rect mark = viewer_round_marks::in_list_row;
        draw(lower, {mark.x, ds_row + mark.y, places.mark_columns, mark.h}, mark.x + places.mark_shift, y + mark.y,
             round_mark);
    }
    // The picture of a row. Its last screen row can lie under the question's window: what the window covers is left out.
    void row_picture(Screen lower, int ds_row, int y, const RowPlaces& places, Rect question) {
        constexpr int size = 16;
        const int first = ds_row + places.picture_row;
        const int last = first + size - 1;
        const int target = y + places.picture_row;
        const bool is_covered = last >= question.y && last < question.y + question.h;
        const int columns = is_covered ? std::clamp(question.x - ds_picture, 0, size) : size;
        draw(lower, {ds_picture, first, size, size - 1}, places.picture, target, on_merchant);
        draw(lower, {ds_picture, last, columns, 1}, places.picture, target + size - 1, on_merchant);
    }
    // question: the window of the question on the lower screen, without a size when there is none.
    // hidden: a part of the lower screen under a window that has been there since the page came.
    // above: how far the category over the materials is still above its place (the part comes down with the words).
    void rows(Screen lower,int h,bool recipe,Rect question,int& selected,Rect hidden={},int above=0){
        const bool confirm = question.w > 0;
        const int first=h+(recipe?25:12),dy=recipe?19:18,top=recipe?73:69;
        const RowPlaces& places = recipe ? recipe_row : material_row;
        box({12,34,203,22},0x653224,0x854631);
        if(recipe){
            label(16,37,word(viewer_words::bazaar)); // the DS list has the page's own name over its rows
            label(157,37,word(viewer_words::grade));
            draw(lower,{169,h+12,61,12},recipe_grades,57,[](uint32_t p){return p!=0xef6d3c && warm_back(p)?skip:int(p);}); // the A is that red
        }else{
            // Category name, left/right arrows and material-class symbols.
            auto arrow=[](uint32_t p){return p==0xe7a634 || p==0xffcf55 || p==0xf76524 || p==0xffffef || p==0 ||
                                             p==0x455545 || p==0xae5d14?int(p):skip;};
            draw(lower,{0,6-above,18,13},14,39,arrow);
            draw(lower,{19,4-above,117,16},33,37,light_text);
            category_icons(lower,above);
            draw(lower,{235,6-above,21,13},192,39,arrow); // from the cross's black outline on
            label(16,54,word(viewer_words::name),true);
            label(held_x,54,word(viewer_words::held),true);label(rank_x,54,word(viewer_words::rank),true);
            hits.map({0,2,18,16},14,37);hits.map({236,2,20,16},193,37);
        }
        // A native purchase question covers rows 3-5. Paint neither the
        // underlying choices nor values that the player can't currently see.
        const int n=confirm?2:5;
        for(int i=0;i<n;++i){
            const int sy=first+16*i,y=top+dy*i;
            if(sy>=176)break;
            if(hidden.w && sy<hidden.y+hidden.h && sy+16>hidden.y)continue;
            const bool active=pixel(lower,229,sy+6)==0xff7d4d;
            if(active)selected=i;
            if(active)viewer_clan::rounded(canvas,13,y,197,16,3,0xf58a4e);
            row_mark(lower, sy, y, places);
            row_picture(lower, sy, y, places, question);
            const bool named=row_name(lower,sy,places.name,y,places.name_room,active);
            if(recipe)draw(lower,{169,sy,61,16},recipe_grades,y,[](uint32_t p){
                return p==0x8e4534 || p==0xff7d4d || p==0xcf653c?skip:int(p);});
            else{
                draw(lower,{178,sy,24,16},held_x+2,y,[](uint32_t p){return p==0xffffe7?0x573023:paper_text(p);});
                draw(lower,{202,sy,32,16},rank_x-4,y,on_merchant);
            }
            if(named)hits.map({7,sy,188,16},13,y);
        }
        if(!confirm){
            draw(lower,{236,first,14,80},201,top,[](uint32_t p){
                return p==0x552424 || p==0xf7961c || p==0xffae24?int(p):skip;});
            hits.map({236,first,14,80},201,top);
        }
    }
    static constexpr Rect question_card{12,104,203,68};
    // The bare window on its way open or shut, at the size the game gives its own.
    void question_moving(int size){
        const Rect r=viewer_prompt::grown(question_card,size);
        if(r.w>=16 && r.h>=5)box(r,0x46261e,0x8c412f);
    }
    // Any other window of the game: its own size and its own picture inside our frame, about the same rows as on
    // the DS. Nothing in it is read or left out, so no language and no text needs to be known.
    static constexpr uint32_t window_fill=0x963c2c;
    static Rect notice_card(Rect b){
        constexpr int middle_x=113,middle_y=138;
        return {std::max(12,middle_x-b.w/2),std::clamp(middle_y-b.h/2,2,viewer_clan::height-2-b.h),b.w,b.h};
    }
    void notice(Screen lower,Notice n){
        const Rect to=notice_card(n.at),r=viewer_prompt::grown(to,n.size);
        if(r.w>=16 && r.h>=5)box(r,0x46261e,0x8c412f);
        if(n.size<viewer_prompt::full)return;
        draw(lower,{n.at.x+3,n.at.y+3,n.at.w-6,n.at.h-6},to.x+3,to.y+3,[](uint32_t p){return p==window_fill?skip:int(p);});
        hits.map(n.at,to.x,to.y);
    }
    void question(Screen lower,Rect from,int cursor){
        box(question_card,0x46261e,0x8c412f);
        constexpr int line_height = viewer_text_rows::line_height;
        constexpr int question_y = 112, first_answer_y = 129, answer_step = 18; // on our page
        draw(lower, {from.x + 4, viewer_text_rows::line_top(from, 0), from.w - 4, line_height}, 19, question_y, light_text);
        const int answers = viewer_text_rows::line_top(from, 1);
        const int pointer = from.x + 6;
        // The words of an answer: from behind the pointer to the window's frame, or as far as the marked row reaches here.
        constexpr int answer_x = 36, marked_row_end = 205, frame = 5;
        const int answer_width = std::min(from.x + from.w - frame - (pointer + 13), marked_row_end - answer_x);
        hits.pieces.clear();
        int native_cursor=cursor;
        for(int i=0;i<2;++i)for(int y=answers+i*line_height;y<answers+(i+1)*line_height;++y)
            for(int x=pointer;x<pointer+13;++x)if(pixel(lower,x,y)==0xffcf55)native_cursor=i;
        for(int i=0;i<2;++i){
            const int sy=answers+line_height*i,y=first_answer_y+i*answer_step;
            if(i==cursor)viewer_clan::rounded(canvas,20,y-1,185,line_height+1,3,0xac522e);
            const int pointer_row=i==cursor?native_cursor:1-native_cursor;
            draw(lower,{pointer,answers+line_height*pointer_row,13,line_height},23,y,round_mark);
            draw(lower,{pointer+13,sy,answer_width,line_height},answer_x,y,[&](uint32_t p){
                if(p==0x3c1c1c || p==0xff4d0c)return i==cursor?0x9e3e19:0x512d24;
                if(p==0xdfd7cf || p==0xffcf6d)return i==cursor?0xffcf6d:0xffefcd;
                return skip;});
            hits.map({pointer,sy,143,line_height},20,y);
        }
    }
};

struct State {
    static constexpr uint32_t clear=0xffffffffu; // of `overlay`: the shop shows there
    bool visible=false;
    viewer_message_layer::ShownByPage messages; // the question and the notices, in the pictures that show them
    // The card on its way over the shop or off it: how many rows it is still above its place (0: it stands), and the
    // picture of that. It comes down with the first list, on the list's own way, and goes up as the game darkens the
    // chart after the last one. Nothing is timed here.
    int above=0;
    Canvas overlay;
    bool arriving=false;
    int went=0;     // where the darkness of the picture before had it
    static int risen(int way){return viewer_clan::height*(Slide::full-std::clamp<int>(way,0,Slide::full))/Slide::full;}
    void place(int rows){
        above=std::clamp(rows,0,viewer_clan::height);
        if(!above)return;
        hits.pieces.clear();
        overlay.assign(canvas.size(),clear);
        std::copy(canvas.begin()+above*viewer_clan::width,canvas.end(),overlay.begin());
    }
    Canvas canvas,title;
    Canvas parent;       // the complete page under a question while its window opens and closes
    bool complete=false; // the canvas is that page, with nothing over it
    bool asked=false;    // the question itself has been drawn since its window appeared
    Canvas under;        // the lower screen of `under_page` with no window over it
    Page under_page=Page::none;
    Canvas patched;
    int last_kinds=3;
    std::vector<uint32_t> remove_button; // its last picture at rest
    int last_slot = -1; // as named by the memory of the picture before, which the screens show now
    Canvas settled,blank; // the last page with every part in place, and the card with nothing in it
    bool settled_recipe=true;
    Slide sliding;       // of the last update, like `shown`
    Notices shown;       // the windows of the last update: the screens show the memory of one picture before
    viewer_clan::Layout hits;
    void forget(){parent.clear();complete=asked=false;}
    void reset(){visible=arriving=false;above=went=0;settled.clear();sliding={};title.clear();hits.pieces.clear();forget();under.clear();under_page=Page::none;shown={};last_kinds=3;last_slot=-1;remove_button.clear();}
    // The lower screen without the windows in `on` and `coming`. `hidden` is set when nothing is known about it there.
    // Two windows: everything between them counts as unknown too.
    Screen uncover(Screen lower,Page page,const Notices& on,const Notices& coming,Rect& hidden){
        bool any=false;
        const auto each=[&](auto use){for(const auto* list:{&on,&coming})for(int i=0;i<list->n;++i)if(list->all[size_t(i)].size)use(list->all[size_t(i)].at);};
        each([&](Rect){any=true;});
        if(!any)return lower;
        if(under.empty() || under_page!=page){
            each([&](Rect r){
                if(!hidden.w){hidden=r;return;}
                const int x=std::min(hidden.x,r.x),y=std::min(hidden.y,r.y);
                hidden={x,y,std::max(hidden.x+hidden.w,r.x+r.w)-x,std::max(hidden.y+hidden.h,r.y+r.h)-y};
            });
            return lower;
        }
        patched.assign(lower,lower+256*192);
        each([&](Rect r){
            for(int y=r.y;y<r.y+r.h;++y)picture_limits::copy_ds_row(under.data(),r.x,y,patched,256,192,r.x,y,r.w);
        });
        return patched.data();
    }
    void update(Screen upper,Screen lower,const uint8_t* ram,const viewer_law::Assets* assets){
        const auto state=read(ram);
        messages.clear();
        if(!upper || !lower || state.page==Page::none){reset();return;}
        hits.pieces.clear();
        if(state.page==Page::other_message){visible=false;forget();return;}
        const Notices over=shown;
        Slide way=sliding;sliding=state.slide;
        // The page's first picture: its list is still outside the screen. The card opens empty and the list comes in.
        if(!visible && !state.slide.still() && !state.slide.out){way={0,0,0,false};arriving=true;}
        above=0;
        const int before=std::exchange(went,0);
        // A page on its way in replaces the last one. Left again before it stood still, it goes from where it is.
        if(!way.still() && !way.out)settled.clear();
        if(way.out && state.page==Page::transition && settled.empty() && blank.size()==canvas.size())settled=blank;
        const int kinds=std::min(state.kinds,last_kinds);
        shown=state.notices;last_kinds=state.kinds;
        const int slot = std::exchange(last_slot, state.slot);
        Painter paint{canvas,hits,assets};
        Rect hidden{};
        const Screen page=uncover(lower,state.page,over,state.notices,hidden);
        const bool recipe=state.page==Page::recipes,confirm=state.page==Page::confirm;
        const bool leaving=way.out && !settled.empty() && !state.box.w; // also while no page is there at all
        const int h=header_y(page,leaving?settled_recipe:recipe);
        if(leaving && visible){
            // The page goes the way it came; its own last picture moves, so nothing of it is lost at the screen's edge.
            const uint32_t row=pixel(upper,175,30);
            const int light=kinds?Painter::row_light(row):16,white=kinds?Painter::row_white(row):0;
            canvas=settled;
            if(white)paint.chart_white(white);
            else if(light==16){paint.chart_ground();paint.chart(upper,kinds,slot);settled=canvas;}
            paint.moved(blank,way,settled_recipe,h);
            forget();
            // The visit ends: the chart goes dark (7575 to 7587), and the card leaves with it as it was.
            // The game darkens by two steps and by one in turn: half way between two pictures the card goes evenly.
            // After a purchase it goes white instead, and the card is gone with the last of it (6839).
            const int go=state.page==Page::transition?risen(Slide::full*std::min(light,16-white)/16):0;
            place((before+go)/2);went=go;
            return;
        }
        if(state.page==Page::transition || (h==not_there && way.list==Slide::full)){
            // The list is still on its way in: the card comes with it, never as an empty frame.
            if(!visible)return;
            if(state.page==Page::transition && state.box.w){
                if(complete){parent=canvas;complete=false;}
                // An answered question stays as it is until its window starts to close.
                if(!parent.empty() && !(asked && state.size==viewer_prompt::full)){
                    canvas=parent;paint.question_moving(state.size);
                }
                if (!parent.empty()) {
                    messages.add(state.question);
                }
            }
            visible=true;return;
        }
        if(!confirm)forget();
        else if(complete){parent=canvas;complete=false;}
        visible=true;paint.shell();blank=canvas;int selected=-1;
        const bool moving=!way.still() && !confirm;
        paint.rows(page,h,recipe,confirm?state.box:Rect{},selected,hidden,moving?Painter::left(way.words,32):0);
        if(selected>=0 && h+25+selected*16<0)selected=-1;
        if(recipe){
            if(selected>=0 || !moving)title.clear();
            if(selected>=0){
                const int sy=h+25+selected*16;
                title.resize(127*16);
                for(int j=0;j<16;++j)picture_limits::copy_ds_row(page,36,sy+j,title,127,16,0,j,127);
            }
        }
        if(!title.empty())for(int j=0;j<16;++j)for(int i=0;i<127;++i){
            const int p=Painter::light_text(title[j*127+i]&0xffffffu);
            if(p!=skip)canvas[(12+j)*viewer_clan::width+231+i]=static_cast<uint32_t>(p);
        }
        paint.chart(upper,kinds,slot);paint.description(page,moving && way.words<Slide::full);
        const int back=moving?Painter::left(way.back,137):0;
        if (!recipe) {
            if (way.remove < Slide::full) {
                paint.remove_leaving(remove_button, way.remove);
            } else {
                paint.pill(page, true);
                if (way.still() && !confirm) remove_button = paint.copy(Painter::remove_part);
            }
        }
        paint.pill(page,false,back);
        if(moving){paint.moved(blank,way,recipe,h);hits.pieces.clear();}
        else if(!confirm && !over.n && !state.notices.n && way.remove == Slide::full && h==(recipe?recipes_y:materials_y)){settled=canvas;settled_recipe=recipe;}
        if(confirm){paint.question(lower,state.box,state.cursor);asked=true;messages.add(state.question);}
        else complete=true;
        if(page==lower && !hidden.w){under.assign(lower,lower+256*192);under_page=state.page;}
        if(!state.interactive)hits.pieces.clear();
        if(!moving)arriving=false;
        if(arriving)place(risen(way.list));
        if(over.n || state.notices.n){
            // Nothing behind a window can be touched. The page alone is kept for a question that follows.
            // Over a question the page is already kept without it, and this picture has the question in it.
            if(!confirm)parent=canvas;
            complete=false;hits.pieces.clear();
            for(int i=0;i<over.n;++i)paint.notice(lower,over.all[size_t(i)]);
            // Memory is one picture ahead of the screens: a notice that opens or closes now is in one of the two lists.
            for (const Notices* notices : {&over, &state.notices}) {
                for (const Notice& notice : notices->all) {
                    messages.add(notice.window);
                }
            }
        }
    }
};
}
