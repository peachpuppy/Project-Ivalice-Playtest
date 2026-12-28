#pragma once
#include "dev_bazaar_cards.hpp"
#include "dev_item_cards.hpp"
#include "dev_shop_cards.hpp"
#include "dev_window_fitting.hpp"

// "A new item is available for purchase": the Bazaar's page after a purchase (owner's yes to the picture, 22 December).
// The live shop stays the picture. Over it lie the shop's own item card at the right, the game's message at the left and
// the description along the lower edge. Each part comes and goes on the way of the DS part it stands for.
namespace viewer_new_item {
using viewer_clan::Rect;
using Screen=const uint32_t*;
using Canvas=std::vector<uint32_t>;
constexpr uint32_t clear=0xffffffffu; // of the overlay: the shop shows there
constexpr int full=4096,width=viewer_clan::width,height=viewer_clan::height;

// words, buttons: how far the description's panel and the L R button have come (0..4096). They leave together, and the
// button is gone from the list first (6967), so it then goes by the panel. box, size: the message window and how far it
// is open.
struct Reading {bool page=false,leaving=false;int item=0,words=0,buttons=0,size=0;Rect box{};};
inline Reading read(const uint8_t* ram){
    namespace pm=viewer_page_memory;
    const pm::Mem m{ram};pm::Widgets w;
    if(!pm::read_widgets(m,w) || m.u32(pm::scene_addr)!=0x00090002u)return {};
    // The Bazaar's record of the visit: still its materials page, no loot chosen any more, and a grade and a number from
    // the last purchase (2 and 2 for a D, 3 and 4 for a C; 255 and 0 without one). That is so from
    // the picture in which the upper screen is white (6839) to the one before the recipes come back (6985).
    constexpr uint32_t record=0x02139b70u;
    const uint32_t v=m.u32(record);
    if((v&255)!=1 || (v>>8&255)<1 || (v>>8&255)>3 || (v>>16&255)==255 || (m.u32(record+4)&255)==0)return {};
    for(uint32_t i=0;i<3;++i)if(m.u32(record+8+4*i)!=0xffffffffu)return {};
    Reading r;r.page=true;r.item=int(m.u32(viewer_shop::selected_item_addr)); // set since 6827
    const auto slide_progress=[&](uint32_t object){
        const uint32_t state=m.u32(object+0x78);
        if(!(state&4))return 0;
        return state&0x120?std::clamp<int>(static_cast<int16_t>(m.u32(object+0x60)&0xffff),0,full):full;
    };
    bool button=false;
    for(unsigned i=0;i<w.n;++i){
        if(w.cls[i]==0x021078a0u){r.words=slide_progress(w.obj[i]);r.leaving=(m.u32(w.obj[i]+0x78)&0x20)!=0;}
        if(w.cls[i]==0x020deb14u && m.u32(w.obj[i]+0x7c)==0x49u){button=true;r.buttons=slide_progress(w.obj[i]);}
    }
    if(!button && r.leaving)r.buttons=r.words;
    const uint32_t manager=m.u32(0x021299ec);
    if((manager&3u) || !m.ok(manager,4))return r;
    uint32_t node=m.u32(manager),prev=0;
    for(unsigned count=0;node;++count){
        if(count>=128 || (node&3u) || !m.ok(node,8) || m.u32(node)!=prev)return r;
        if(m.ok(node,0x324) && m.u32(node+0x274)==node){
            const auto at=m.u32(node+0x10),extent=m.u32(node+0x14);
            r.box={int(at&0xffff),int(at>>16),int(extent&0xffff),int(extent>>16)};
            r.size=std::clamp<int>(static_cast<int16_t>(m.u32(node+0x1a8)&0xffff),0,full);
            if(r.box.w<32 || r.box.h<24 || r.box.x+r.box.w>256 || r.box.y+r.box.h>192){r.box={};r.size=0;}
            return r;
        }
        prev=node;node=m.u32(node+4);
    }
    return r;
}

// The descriptions of all items: a group of texts as long as the one with the names, but with longer texts.
inline bool descriptions_ok(const viewer_shop::Ram& r,uint32_t a){
    return viewer_shop::group_ok(r,a,viewer_shop::item_name_count,400) && !viewer_shop::group_ok(r,a,viewer_shop::item_name_count);
}
inline uint32_t find_descriptions(const viewer_shop::Ram& r){
    if(!r.p)return 0;
    constexpr uint32_t count=viewer_shop::item_name_count,first=2u+10u*count;
    for(uint32_t o=0;o+12<viewer_shop::ram_size;o+=2){
        const uint8_t* q=r.p+o;
        if(q[0]!=(count&255) || q[1]!=(count>>8) || q[6]!=(first&255) || q[7]!=(first>>8&255) || q[8] || q[9])continue;
        if(descriptions_ok(r,viewer_shop::ram_base+o))return viewer_shop::ram_base+o;
    }
    return 0;
}
// Lines with a letter in them: C0 begins a new one, C2 ends the text, both with a second byte like every byte above C0.
inline int text_lines(const viewer_shop::Ram& r,uint32_t group,int index){
    if(!group || index<0 || index>=viewer_shop::item_name_count)return 0;
    const uint32_t entry=group+2+10u*static_cast<uint32_t>(index),len=r.u32(entry),text=group+r.u32(entry+4);
    if(!r.ok(text,len))return 0;
    int lines=0;bool ink=false;
    for(uint32_t i=0;i<len;++i){
        const uint8_t b=r.u8(text+i);
        if(b==0 || b==0xc2)break;
        if(b==0xc0){lines+=ink;ink=false;}
        if(b>=0xc0)++i;
        else ink|=b!=1;
    }
    return lines+ink;
}

struct State {
    bool page=false;     // the page is up: the window asks for the shop without the game's own windows
    bool visible=false;  // something of ours lies over the shop
    bool native_pair=false; // the page is open but cannot be drawn: the DS screens, both of them
    Canvas overlay;
    viewer_clan::Layout hits;
    void reset(){page=visible=native_pair=false;overlay.clear();hits.pieces.clear();shown={};item={};face.clear();said.clear();face_lines=0;paper.clear();pill.clear();}

    static constexpr int body=37,card_x=207,card_w=174,words_offset=96,button_offset=128;
    static constexpr Rect message_place{5,30,198,50};
    static constexpr uint32_t message_fill=0x963c2c;
    static int left(int slide_progress,int distance){return (distance*(full-slide_progress)+full-1)/full;} // still to go, as the game rounds it

    void update(Screen upper,Screen lower,const uint8_t* ram,viewer_fitting_room::Tracker& names,const viewer_law::Assets* assets){
        const Reading now=read(ram);
        if(!upper || !lower || !assets || !assets->font.ok() || !now.page){reset();return;}
        const Reading on=shown.page?shown:now; // the screens show the memory of one picture before
        shown=now;visible=false;hits.pieces.clear();
        const viewer_shop::Ram r{ram};
        names.text.find_text(r);
        if(!descriptions_ok(r,descriptions)){
            descriptions=0;
            if(search_wait)--search_wait;
            else{descriptions=find_descriptions(r);search_wait=viewer_shop::Tracker::scan_frames;}
        }
        if(now.item!=item.id || !item.name[0]){
            face.clear();said.clear();paper.clear();pill.clear();
            names.named(r,item,now.item);
        }
        // Without its name and stats the card would be a lie: the game's own two screens then.
        page=item.ok && item.name[0];native_pair=!page;
        if(!page){overlay.clear();return;}
        overlay.assign(static_cast<size_t>(width)*height,clear);
        const viewer_clan::DrawData d{assets};
        if(on.words>0)words(upper,lower,on,r,d);
        if(on.buttons>0)buttons(lower,left(on.buttons,button_offset),on.leaving,d);
        if(on.size>0)message(lower,on);
        jobs(upper,lower,on);
        if(on.words<full || on.buttons<full || on.leaving)hits.pieces.clear();
    }
    viewer_layout::Point touch(int w,int h,int x,int y,bool& covered)const{
        covered=false;
        if(!visible || x<0 || y<0 || x>=w || y>=h || overlay.size()!=static_cast<size_t>(width)*height)return {};
        const int cx=static_cast<int>(int64_t(x)*width/w),cy=static_cast<int>(int64_t(y)*height/h);
        covered=overlay[static_cast<size_t>(cy)*width+static_cast<size_t>(cx)]!=clear;
        return covered?viewer_clan::touch(hits,w,h,x,y):viewer_layout::Point{};
    }
private:
    Reading shown;
    viewer_shop::Item item;
    uint32_t descriptions=0;unsigned search_wait=0;
    Canvas face,sheet,native,said;
    Canvas paper,pill; // the description's panel and the button as they stood last: so they leave, whatever passes behind the button
    int face_lines=0;

    void put(const Canvas& from,int dx,int dy){
        for(int y=std::max(0,dy);y<std::min(height,height+dy);++y)for(int x=std::max(0,dx);x<std::min(width,width+dx);++x){
            const uint32_t p=from[static_cast<size_t>((y-dy)*width+x-dx)];
            if(p!=clear)overlay[static_cast<size_t>(y*width+x)]=p;
        }
        visible=true;
    }
    // The description's panel at the lower edge and the item card at the right, on the way of the game's panel.
    void words(Screen upper,Screen lower,const Reading& on,const viewer_shop::Ram& r,const viewer_clan::DrawData& d){
        const int low=left(on.words,words_offset),cap=button_end(lower);
        if(on.leaving && !paper.empty()){
            if(!face.empty())put(face,left(on.words,width-card_x),0);
            put(paper,0,low);
            return;
        }
        // The game's lower screen as if its panel stood in its place; what is under the edge or the button is empty.
        native.assign(256*192,0);
        for(int y=112;y+low<192;++y)for(int x=y+low>=button_top?cap:0;x<256;++x)
            native[static_cast<size_t>(y*256+x)]=viewer_shop::px(lower,x,y+low);
        const auto lines=viewer_shop_cards::find_description(native.data(),106,std::min(175,192-low),true);
        // The kind of the item, the line of its effect, its text. The panel needs the number before it can see them all.
        const int texts=text_lines(r,descriptions,item.id);
        const int count=std::clamp(std::max(lines.count,texts?1+(item.effect!=0)+texts:0),1,5);
        const int top=height-24-13*count;
        if(face.empty() || face_lines!=count){
            face.clear();
            if(viewer_shop::item_top(upper)){
                face.assign(static_cast<size_t>(width)*height,clear);face_lines=count;
                // Element and effect are read below, with the description. Three abilities with long names (Spanish,
                // French) need up to 26 rows more: the card then begins higher.
                const int below_it=14*((item.element!=0)+(item.effect!=0)),room=top-body-12; // the last line ends five pixels above the card's edge
                const bool compact=viewer_shop_cards::detail_height(d,item,false)-below_it>room-1;
                const int y=body-std::clamp(viewer_shop_cards::detail_height(d,item,compact)-below_it-room,0,body-8);
                viewer_clan::card(face,card_x,y-7,card_w,top-y);
                viewer_shop_cards::details(upper,lower,lower,face,d,item,-1,y,viewer_shop_cards::Description{},false,compact);
            }
        }
        if(!face.empty())put(face,left(on.words,width-card_x),0);
        sheet.assign(static_cast<size_t>(width)*height,clear);
        viewer_clan::card(sheet,3,top-5,378,height+3-top);
        const int hidden_from = cap ? button_top - low : 192;
        for (int i = 0; i < lines.count; ++i) {
            const Rect& line = lines.lines[static_cast<size_t>(i)];
            const int line_y = top + 13 * i;
            const int lift = lines.lift[static_cast<size_t>(i)];
            const int our_y_on_the_way = line_y - lift + low;
            if (is_line_behind_button(line.y, line.h, hidden_from) ||
                (low > 0 && is_line_behind_button(our_y_on_the_way, line.h, our_button_top))) {
                continue;
            }
            viewer_shop_cards::paper_line(native.data(), sheet, line, 15, line_y, i == 0 && item.element,
                                          i == 1 && item.effect, lift);
        }
        put(sheet,0,low);
        if(on.words>=full && on.buttons>=full)paper=sheet;
        hits.map({0,116,256,60},15,top);
    }
    // The first row of the game's button on the lower screen, and of ours on the page.
    static constexpr int button_top = 176;
    static constexpr int our_button_top = 195;

    // On the way in the description comes up behind the game's button, which hides the beginning of a line. Our button
    // stands higher on the panel, so the rest of the line would stand alone below and beside it, or only the tops of its
    // letters above it. Such a line is drawn as soon as neither button hides any of it.
    static bool is_line_behind_button(int line_y, int line_height, int hidden_from) {
        const int first_empty_row = line_y + line_height - 1;
        return first_empty_row >= hidden_from;
    }

    // The column after the game's button: its black rim beside the gold one (94 in English, 109 in French). 0: no button there.
    static int button_end(Screen lower){
        for(int x=1;x<256;++x){
            bool rim=true;
            for(int y=182;y<185;++y)rim&=viewer_shop::px(lower,x-1,y)==0xffcf55 && viewer_shop::px(lower,x,y)==0;
            if(rim)return x+1;
        }
        return 0;
    }
    void buttons(Screen lower,int away,bool leaving,const viewer_clan::DrawData& d){
        if(leaving && !pill.empty()){put(pill,-away,0);return;}
        native.assign(256*192,1); // no colour of the button: nothing is drawn from beyond the edge
        const int rim=button_end(lower)-1; // the description behind it, seen in its round corners too, is no part of its word
        if(rim<0)return;
        // Of its word, what is still out counts as letters: the button has its full width from the start.
        for(int y=178;y<190;++y)for(int x=0;x<std::min(away,256);++x)native[static_cast<size_t>(y*256+x)]=0x3c1c1c;
        for(int y=172;y<192;++y)for(int x=away;x-away<(y<180 || y>187?rim-5:rim);++x)native[static_cast<size_t>(y*256+x)]=viewer_shop::px(lower,x-away,y);
        sheet.assign(static_cast<size_t>(width)*height,clear);
        viewer_shop_cards::shoulders(native.data(),sheet,hits,10,our_button_top,d.language()==dev_game_language::Language::english);
        // It stands up to 13 columns further right than the game's: what is still beyond the DS screen's edge has to be
        // beyond ours as well, or it comes in as an empty button (6748).
        put(sheet,away?-away-13:0,0);
        if(!away)pill=sheet;
    }
    // L and R put the list of the jobs that can equip the item on the upper screen. The Item List's own picture of it
    // comes over the item and the message from the right, as far as the game has lit the list up, and leaves with the
    // description. The message stays to be read: its words stand at the list's left, and leave with the list: the game
    // clears its window at once (7262) but takes the list away only nine pictures later.
    void jobs(Screen upper,Screen lower,const Reading& on){
        constexpr int x=118,dark=74,lit=251,column=100;
        const int light=viewer_item_cards::job_palette(upper).light;
        if(light<=dark || on.words<=0)return;
        const int away=std::max(width*(lit-std::min(light,lit))/(lit-dark),left(on.words,width));
        const int h=std::max(132,face_lines?height-24-13*face_lines-8:0),y=1+(h-134)/2;
        sheet.assign(static_cast<size_t>(width)*height,clear);
        viewer_clan::card(sheet,3,1,378,h);
        viewer_item_cards::jobs(sheet,upper,x,y+4);
        // The window is emptied while it still stands open (7262): empty, it says nothing new.
        const auto spoken=[&]{
            for(int j=on.box.y+3;j<on.box.y+on.box.h-4;++j)for(int i=on.box.x+4;i<on.box.x+on.box.w-4;++i)
                if(viewer_shop::px(lower,i,j)!=message_fill)return true;
            return false;
        };
        if(worded(lower,on) && spoken()){
            said.assign(static_cast<size_t>(width)*height,clear);
            const Rect b=on.box;
            int dy=y+8;
            for(int k=0;k<2;++k){
                Rect r{b.x+4,k?b.y+2+line:b.y+3,b.w-8,k?b.h-line-6:line-1};
                while(r.w>0){
                    const int w=part(lower,r,column);
                    if(!w)break;
                    viewer_shop_cards::ink(lower,said,{r.x,r.y,w,r.h},12,dy,[](uint32_t v){return v!=message_fill && !viewer_shop_cards::lettering(v);});
                    viewer_shop_cards::paper_line(lower,said,{r.x,r.y,w,r.h},12,dy);
                    r.x+=w;r.w-=w;dy+=14;
                }
                dy+=4;
            }
        }
        for(size_t i=0;i<said.size();++i)if(said[i]!=clear)sheet[i]=said[i];
        hits.pieces.resize(std::min(hits.pieces.size(),below)); // the message is under it
        put(sheet,away,0);
    }
    // How much of a line goes into a column: up to its last gap between words, 0 when nothing is left. Leading space
    // is dropped.
    static int part(Screen l,Rect& r,int column){
        const auto inked=[&](int x){
            for(int y=0;y<r.h;++y)if(viewer_shop::px(l,x,r.y+y)!=message_fill)return true;
            return false;
        };
        while(r.w>0 && !inked(r.x)){++r.x;--r.w;}
        while(r.w>0 && !inked(r.x+r.w-1))--r.w;
        if(r.w<=column)return r.w;
        for(int w=column;w>8;--w)if(!inked(r.x+w-1) && !inked(r.x+w-2) && !inked(r.x+w-3))return w;
        return column;
    }
    // The game's window stands open with its words: they are its own picture, in every language.
    static bool worded(Screen lower,const Reading& on){
        const Rect b=on.box;
        const auto filled=[&](int x,int y){return viewer_shop::px(lower,x,y)==message_fill;};
        return on.size>=full && filled(b.x+4,b.y+4) && filled(b.x+b.w-5,b.y+4) && filled(b.x+4,b.y+b.h-5) && filled(b.x+b.w-5,b.y+b.h-5);
    }
    static constexpr int line=19; // the first line's part of the window; the item with its picture stands in the rest
    size_t below=0;               // how many of the touch areas belong to what lies below the message
    void message(Screen lower,const Reading& on){
        below=hits.pieces.size();
        const Rect to=place_of_message(on.box);
        const Rect r=viewer_prompt::grown(to,on.size);
        if(r.w<16 || r.h<5)return;
        viewer_clan::rounded(overlay,r.x+1,r.y+2,r.w,r.h,3,0x140c14);viewer_clan::rounded(overlay,r.x,r.y,r.w,r.h,3,0x140c14);
        viewer_clan::rounded(overlay,r.x+1,r.y+1,r.w-2,r.h-2,2,0xdf654d);viewer_clan::rounded(overlay,r.x+2,r.y+2,r.w-4,r.h-4,2,message_fill);
        visible=true;
        if(!worded(lower,on))return;
        const Rect b=on.box;
        const auto ink=[](uint32_t v){return v!=message_fill;};
        const Rect sentence{b.x+4,b.y+3,b.w-8,line-1};
        const Rect item_line{b.x+4,b.y+2+line,b.w-8,b.h-line-6};
        const int item_y=to.y+7+line+(is_too_wide(b)?message_line_height:0);
        if(is_too_wide(b))draw_message_in_two_lines(lower,sentence,to.x+7,to.y+4);
        else{
            viewer_shop_cards::ink(lower,overlay,sentence,to.x+7,to.y+4,ink);
            hits.map(sentence,to.x+7,to.y+4);
        }
        viewer_shop_cards::ink(lower,overlay,item_line,to.x+7,item_y,ink);
        hits.map(item_line,to.x+7,item_y);
    }

    // The message stands beside the item card. The Spanish sentence is so long that its window would cover the first
    // letters of the card; it is broken into two lines, as it is beside the list of jobs.
    static constexpr int widest_message = card_x - message_place.x - 3; // its shadow and two free columns
    static constexpr int widest_sentence = widest_message - 2 * 7;
    static constexpr int message_line_height = 14;

    static bool is_too_wide(Rect game_window) {
        return game_window.w + 6 > widest_message;
    }

    static Rect place_of_message(Rect game_window) {
        Rect place = message_place;
        place.w = std::clamp(game_window.w + 6, message_place.w, widest_message);
        place.h = std::max(message_place.h, game_window.h + 10);
        if (is_too_wide(game_window)) {
            place.h += message_line_height;
        }
        return place;
    }

    void draw_message_in_two_lines(Screen lower, Rect sentence, int x, int y) {
        for (int text_line = 0; text_line < 2; ++text_line) {
            const int line_width = part(lower, sentence, widest_sentence); // also skips the space before the words
            const Rect words{sentence.x, sentence.y, line_width, sentence.h};
            viewer_shop_cards::ink(lower, overlay, words, x, y, [](uint32_t pixel) { return pixel != message_fill; });
            hits.map(words, x, y);
            sentence.x += line_width;
            sentence.w -= line_width;
            y += message_line_height;
        }
    }
};
} // namespace viewer_new_item
