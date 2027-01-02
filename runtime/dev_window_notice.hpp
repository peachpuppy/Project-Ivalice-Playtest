#pragma once
/* Short messages in the game window: their colours, size, place and duration,
 * and the key-help text of the Standard window. Both viewers use these, so the
 * two show the same box and the same words. The words of Help > About are here
 * too; only the Windows viewer has that menu.
 *
 * Windows draws the letters with its own font (Segoe UI). SDL2 has no text and
 * SteamOS does not have that font, so the second half of this file draws the
 * letters from the viewer's own small pixel font (dev_window_shop.hpp),
 * enlarged by a whole number. That font is part of the program: a message can
 * be shown before, or without, any file made from the cartridge.
 *
 * Presentation only; nothing here reads or writes game state. */
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>
#include "../tools/launcher/ivalice_version.h"
#include "dev_window_shop.hpp"

namespace viewer_notice {

using viewer_layout::Rect;

// ---- shared by both viewers --------------------------------------------------
constexpr uint32_t frame_rgb=0xc8aa5a,paper_rgb=0x141824,ink_rgb=0xf0e6c8,help_rgb=0xd2d2d2;

// About 2.5 seconds; long messages stay up long enough to read.
inline long long duration_ms(size_t letters){return std::max<long long>(2500,45LL*static_cast<long long>(letters));}
// Letter size (em) for a view of height h.
inline int letter_size(int h){return std::max(14,h/24);}
// Room for the text before it wraps, in a view of width w.
inline int text_room(int w,int size){return std::max(1,w-4*size);}
// The box around a text of tw x th: centred, near the top of the view.
// The gold frame is 2 pixels outside it, the text `size` / `size`/2 inside it.
inline Rect box(const Rect& view,int size,int tw,int th){
    const int bw=std::min(view.w-8,tw+size*2),bh=th+size;
    return {view.x+(view.w-bw)/2,view.y+size,bw,bh};
}

// The incoming layout ID can change while the previous panel is still fading out.
// Only the live card owns the equipment targets, including while Help covers the slots.
template <class Window, class Card>
bool is_equipment_slots(const Window& window, const Card& card) {
    const auto& equipment = window.party_equipment;
    return card.hits == &equipment.hits && equipment.layout_id() == equipment.slots_card &&
           equipment.seen == decltype(equipment.seen)::slots && !equipment.question_held &&
           !equipment.leaving && !window.clan_layer;
}

inline bool is_state_success(const std::string& message) {
    return message == "State saved" || message == "State loaded";
}

inline bool is_state_success(const std::wstring& message) {
    return message == L"State saved" || message == L"State loaded";
}

// On Equipment, keep the title and first slot readable. The strip below the buttons
// starts just beyond the Help shadow. Round inwards and include the two-pixel gold frame.
template <class Message>
Rect notice_box(const Rect& view, int size, int text_width, int text_height,
                bool equipment_slots, const Message& message) {
    const Rect normal = box(view, size, text_width, text_height);
    if (!equipment_slots || !is_state_success(message)) {
        return normal;
    }
    constexpr int menu_width = 384, menu_height = 216;
    constexpr int strip_left = 254, strip_right = 381, strip_top = 193;
    constexpr int frame = 2;
    const int left = (view.w * strip_left + menu_width - 1) / menu_width;
    const int right = view.w * strip_right / menu_width;
    const int top = (view.h * strip_top + menu_height - 1) / menu_height;
    if (text_width + 2 * size + 2 * frame > right - left || normal.h + 2 * frame > view.h - top) {
        return normal;
    }
    return {view.x + left + (right - left - normal.w) / 2,
            view.y + top + (view.h - top - normal.h) / 2, normal.w, normal.h};
}

// "Keep holding Esc to quit" with a filling bar, in the middle of the view: the same box, a little larger letters.
constexpr uint32_t track_rgb=0x3c4050;
inline int quit_letter_size(int h){return std::max(14,h/22);}
struct QuitBox {Rect box,text,track,done;};
inline QuitBox quit_box(const Rect& view,int size,int tw,int th,double progress){
    const int bar=std::max(4,size/3),bw=std::min(view.w-8,tw+size*2),bh=th+size+bar+size/2;
    const int bx=view.x+(view.w-bw)/2,by=view.y+(view.h-bh)/2,track_w=bw-2*size;
    const Rect track{bx+size,by+bh-bar-size/2,track_w,bar};
    return {{bx,by,bw,bh},{bx,by+size/2,bw,th},track,{track.x,track.y,static_cast<int>(track_w*progress),bar}};
}

// The gamepad's own names for the three buttons in the key help.
struct PadNames {const char* confirm;const char* back;const char* start;};
constexpr PadNames playstation_names{"Cross","Circle","Options"},playstation3_names{"Cross","Circle","Start"},
                   xbox_names{"A","B","Menu"},plus_button_names{"A","B","+"};
// The key help above the two screens of the Standard window (two lines).
inline std::string key_help(const PadNames& pad){
    return std::string("Arrows: Move   Z/A: Confirm   X/B: Back   Enter: Start   Shift: Select\n"
                       "Q/W: L/R   Hold Esc: Quit   Pad: ")+pad.confirm+" Confirm, "+pad.back+" Back, "+pad.start+" Start";
}

// Help > About. The version comes from the one file that also names it in the launchers' details.
inline std::string about_text(){
    return "Project Ivalice " IVALICE_VERSION_TEXT " (playtest)\n\n"
           "A native PC build made from your own copy of the game.\n"
           "Project Ivalice's original code is licensed GPL-3.0-or-later.\n"
           "Not affiliated with or endorsed by the game's publishers.";
}

// ---- letters without a system font -------------------------------------------
// Signs the shared font does not have; paths and reasons contain them.
constexpr viewer_shop::Glyph signs[]={
    {'_',{".....",".....",".....",".....",".....",".....",".....","#####"}},
    {'\\',{"#....",".#...",".#...","..#..","...#.","...#.","....#"}},
    {'~',{".....",".....",".#..#","#.##.",".....",".....","....."}},
    {'[',{"##","#.","#.","#.","#.","#.","##"}},
    {']',{"##",".#",".#",".#",".#",".#","##"}},
    {'=',{"....","....","####","....","####","....","...."}},
    {'%',{"##..#","##..#","...#.","..#..",".#...","#..##","#..##"}},
    {';',{"..",".#","..","..","..",".#",".#","#."}},
    {'#',{".#.#.",".#.#.","#####",".#.#.","#####",".#.#.",".#.#."}},
    {'*',{".....","#.#.#",".###.","#.#.#",".....",".....","....."}},
    {'@',{".###.","#...#","#.###","#.#.#","#.###","#....",".###."}},
    {'$',{"..#..",".####","#.#..",".###.","..#.#","####.","..#.."}},
    {'<',{"...","..#",".#.","#..",".#.","..#","..."}},
    {'>',{"...","#..",".#.","..#",".#.","#..","..."}},
};
inline const viewer_shop::Glyph* glyph(char c){
    for(const auto& g:signs)if(g.c==c)return &g;
    return viewer_shop::glyph(c); // a letter outside plain ASCII shows as '?'
}
// One '?' for each letter outside plain ASCII (UTF-8), and spaces for control characters.
inline std::string plain(const std::string& utf8){
    std::string out;
    for(const char c:utf8){
        const auto b=static_cast<unsigned char>(c);
        if(b<0x80)out+=c=='\n' || b>=0x20?c:' ';
        else if(b>=0xc0)out+='?';
    }
    return out;
}
inline int advance(char c,int scale){return (viewer_shop::glyph_w(glyph(c))+1)*scale;}
inline int width(const std::string& s,int scale){
    int w=0;for(const char c:s)w+=advance(c,scale);
    return s.empty()?0:w-scale;
}
// Lines of at most `room` pixels. Words stay whole; a longer one (a folder name) is cut where it has to be.
inline std::vector<std::string> wrap(const std::string& utf8,int scale,int room){
    std::vector<std::string> lines;
    const std::string text=plain(utf8);
    for(size_t at=0;at<=text.size();){
        const size_t end=std::min(text.find('\n',at),text.size());
        std::string line;size_t space=std::string::npos;
        auto push=[&](std::string s){while(!s.empty() && s.back()==' ')s.pop_back();lines.push_back(std::move(s));};
        for(size_t i=at;i<end;++i){
            if(text[i]==' '){if(!line.empty()){space=line.size();line+=' ';}else if(i==at)line+=' ';continue;}
            line+=text[i];
            while(line.size()>1 && width(line,scale)>room){
                if(space!=std::string::npos && space>0){
                    const size_t next=line.find_first_not_of(' ',space);
                    push(line.substr(0,space));line=next==std::string::npos?std::string():line.substr(next);
                }else{push(line.substr(0,line.size()-1));line=line.substr(line.size()-1);}
                space=std::string::npos;
            }
        }
        push(line);at=end+1;
    }
    return lines;
}
// A block of centred or left-hand text: lines `line_h` apart, capitals in the middle of each line.
struct Text {
    std::vector<std::string> lines;int scale=1,line_h=13,w=0;
    int h() const{return line_h*static_cast<int>(lines.size());}
    // `run(x,y,w,h)` for every horizontal piece of every letter, relative to a box `room` wide.
    template<class Run> void draw(int room,bool centred,Run run) const{
        for(size_t n=0;n<lines.size();++n){
            int x=centred?(room-width(lines[n],scale))/2:0;
            const int y=static_cast<int>(n)*line_h+(line_h-7*scale)/2;
            for(const char c:lines[n]){
                const viewer_shop::Glyph* g=glyph(c);
                for(int row=0;g && row<viewer_shop::glyph_rows && g->row[row];++row)
                    for(int i=0;g->row[row][i];){
                        const int from=i;const bool ink=g->row[row][i]=='#';
                        while(g->row[row][i] && (g->row[row][i]=='#')==ink)++i;
                        if(ink)run(x+from*scale,y+row*scale,(i-from)*scale,scale);
                    }
                x+=advance(c,scale);
            }
        }
    }
};
// Text with the capital height and line distance Segoe UI has at letter size `size`.
inline Text text(const std::string& utf8,int size,int room){
    Text t;t.scale=std::max(1,(size+4)/10);t.line_h=(size*4+2)/3;
    t.lines=wrap(utf8,t.scale,room);
    for(const auto& line:t.lines)t.w=std::max(t.w,width(line,t.scale));
    return t;
}
// The same on one line, as Windows draws it: these letters are wider, so they get smaller where it would not fit.
inline Text one_line(const std::string& utf8,int size,int room){
    Text t=text(utf8,size,room);
    while(t.lines.size()>1 && t.scale>1){
        --t.scale;t.lines=wrap(utf8,t.scale,room);t.w=0;
        for(const auto& line:t.lines)t.w=std::max(t.w,width(line,t.scale));
    }
    return t;
}
// The help band of the Standard window has the 100% size of the Windows one. SDL does not report
// a usable display scaling, so a tall picture (SteamOS full screen: 1200 rows) gets it doubled.
inline int band_scale(int height){return height>=2160?3:height>=1080?2:1;}
// Same place as on Windows: both screens at one even scale, centred under the band.
inline Rect stacked_display(int w,int h,int band){
    const int available=std::max(0,h-band),width=std::min(w,available*256/384),height=width*384/256;
    return {(w-width)/2,band+(available-height)/2,width,height};
}

} // namespace viewer_notice
