#pragma once
/* v0.4.7, owner choice "B: dark band" (Dec 22): Weak / Half Damage / Immune / Absorb beside the attack preview.
 *
 * On the DS these words stand on the upper screen while the lower one shows the preview (HIT, damage, two
 * nameplates). In the 16:9 window they stand on one dark see-through band in the free place between the two
 * nameplates, below the damage number: no frame, soft first and last rows, darkened like the band behind the
 * ability's name (45 %). Only rows that hold an element are shown, with the words and the element pictures
 * read from the DS screen of this very moment, in any language and at any word length.
 *
 * The band is drawn into the widened picture itself, on its own pixels: every look of the window (GPU, GDI,
 * SDL, sharper sprites) then scales it exactly like the game's picture. It fades in and out; nothing jumps. */
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>
#include "dev_window_affinity_reader.hpp"
#include "dev_window_hud.hpp"

namespace viewer_weak {

constexpr int cell_w=9,cell_h=12;          // an element picture's place in the DS row (8 wide, 9 apart)
constexpr int word_max=64;                 // the longest word so far: French "Vulnerabilite :", 48
constexpr int per_line=4;                  // a fifth element goes on a second line under the first
constexpr int fade_steps=8,fade_away=2;    // 8 game frames in; 4 out, before the falling HIT arrow comes through
constexpr int element_step=10,word_gap=4;
constexpr int base_w=342;                  // the widened picture the places below were measured in
constexpr uint32_t ink=0xf3f3e3,soft=0xa6a69e,word_line=0x1c1c2c,element_line=0xaeaeb6;

struct Element {
    std::array<uint32_t,cell_w*cell_h> px{};
    std::array<uint16_t,cell_h> on{};       // one bit per column that belongs to the picture
    bool has(int x,int y) const{return x>=0 && y>=0 && x<cell_w && y<cell_h && (on[static_cast<size_t>(y)]>>x&1);}
    friend bool operator==(const Element&,const Element&)=default;
};
struct Row {
    int word_w=0;
    std::array<uint8_t,word_max*cell_h> word{};  // 2 the letter, 1 its softer edge
    std::vector<Element> elements;
    int at(int x,int y) const{return x<0 || y<0 || x>=word_w || y>=cell_h?0:word[static_cast<size_t>(y*word_max+x)];}
    int lines() const{return (static_cast<int>(elements.size())+per_line-1)/per_line;}
    friend bool operator==(const Row&,const Row&)=default;
};
struct Table {
    std::array<Row,4> rows{};               // in the order of the band: Weak, Half Damage, Immune, Absorb
    int lines() const{int n=0;for(const Row& r:rows)n+=r.lines();return n;}
    friend bool operator==(const Table&,const Table&)=default;
};

// One line of the box as the band draws it: the word in two tones, the elements one by one.
inline Row row_of(const viewer_affinity::Line& line, const viewer_affinity::Colours& colours, int top) {
    Row row;
    row.word_w = line.label.w;
    for (int y = 0; y < line.label.h; ++y) {
        const int word_y = line.label.y + y - top;
        for (int x = 0; x < line.label.w && word_y < cell_h; ++x) {
            const uint32_t pixel = line.label.get(x, y);
            if (pixel) {
                const bool is_letter = viewer_affinity::ink_of(pixel, colours) == viewer_affinity::Ink::letter;
                row.word[static_cast<size_t>(word_y * word_max + x)] = is_letter ? 2 : 1;
            }
        }
    }
    constexpr int fewest_pixels = 12; // less is no element
    for (int left = 0; left < line.icons.w; left += cell_w) {
        Element element;
        int pixels = 0;
        for (int y = 0; y < line.icons.h; ++y) {
            const int cell_y = line.icons.y + y - top;
            for (int x = 0; x < cell_w && left + x < line.icons.w && cell_y < cell_h; ++x) {
                const uint32_t pixel = line.icons.get(left + x, y);
                if (pixel) {
                    element.px[static_cast<size_t>(cell_y * cell_w + x)] = pixel & 0xffffffu;
                    element.on[static_cast<size_t>(cell_y)] |= static_cast<uint16_t>(1u << x);
                    ++pixels;
                }
            }
        }
        if (pixels >= fewest_pixels) {
            row.elements.push_back(element);
        }
    }
    return row.elements.empty() ? Row{} : row;
}

inline Table read(const uint32_t* upper) {
    const viewer_affinity::Affinity affinity = viewer_affinity::read(upper);
    Table table;
    for (size_t i = 0; i < table.rows.size(); ++i) {
        table.rows[i] = row_of(affinity.lines[i], affinity.colours(), viewer_affinity::line_places[i].top);
    }
    return table;
}

// Where the band stands in the widened picture. Its right side follows the slanted side of the target's
// nameplate (one column per four rows), its bottom the nameplates' own.
struct Place {
    int width=0,top=0,bottom=0,label=0,pitch=0,first=0,right_edge=0;
    int right(int y) const{return right_edge-(y-142)/4;}   // first column right of the band
    int left(int y) const{return right(y)-width;}
};
inline Place place(const Table& t,int picture_w){
    Place p;const int lines=t.lines();
    if(!lines)return p;
    int elements=0;
    for(const Row& r:t.rows)if(!r.elements.empty()){
        p.label=std::max(p.label,r.word_w);elements=std::max(elements,std::min(per_line,static_cast<int>(r.elements.size())));}
    p.pitch=lines>4?10:lines>3?11:12;
    p.right_edge=picture_w-base_w+227;
    p.width=4+p.label+word_gap+element_step*elements+4;
    // Soft rows above and below; five lines (four rows, one of them wrapped) just fit under the damage number.
    p.bottom=lines>4?191:188;p.top=p.bottom-(p.pitch*lines+(lines>4?2:lines>3?3:6));
    p.first=p.top+(lines>4?0:lines>3?2:4);
    return p;
}

class Band {
public:
    // One game frame. `on`: the preview is up in a 16:9 battle picture. The words change only while the band
    // is away, and a new reading counts from its second frame on (the box is filled over two).
    void update(const uint32_t* upper,bool on){
        if(on){
            Table now=read(upper);
            settled_=now==next_;next_=std::move(now);
        }else settled_=false;
        const bool show=on && next_.lines()>0;
        if(level_==0 && show && settled_)shown_=next_;
        const bool hold=show && next_==shown_;
        if(hold && (level_>0 || settled_))level_=std::min(fade_steps,level_+1);
        else if(level_>0 && !(show && !settled_))level_=std::max(0,level_-fade_away);
    }
    void reset(){level_=0;settled_=false;next_={};shown_={};}
    int level() const{return level_;}
    const Table& shown() const{return shown_;}
    // Into a picture of w x 192 DS pixels drawn `scale` times as large. `light`: the picture's own, 0 black .. 16 full.
    void paint(uint32_t* picture,int w,int scale=1,int light=16) const{
        if(!picture || level_<=0 || scale<1 || w<base_w)return;
        const Place p=place(shown_,w);
        if(!p.width)return;
        const int lit=std::clamp(light,0,16);
        const auto cell=[&](int x,int y,auto change){
            if(x<0 || y<0 || x>=w || y>=viewer_hud::screen_h)return;
            for(int j=0;j<scale;++j){uint32_t* q=picture+static_cast<size_t>(y*scale+j)*static_cast<size_t>(w*scale)+static_cast<size_t>(x*scale);
                for(int i=0;i<scale;++i)q[i]=change(q[i]);}
        };
        const auto mix=[&](uint32_t a,uint32_t b){ // toward b by the fade
            uint32_t out=0;
            for(int s=0;s<24;s+=8){const int u=static_cast<int>(a>>s&255u),v=static_cast<int>(b>>s&255u)*lit/16;
                out|=static_cast<uint32_t>(u+(v-u)*level_/fade_steps)<<s;}
            return out;};
        const auto dot=[&](int x,int y,uint32_t c){cell(x,y,[&](uint32_t q){return mix(q,c);});};
        for(int y=p.top;y<=p.bottom;++y){
            const int in=std::min(y-p.top,p.bottom-y),keep=in==0?75:in==1?60:45;   // percent of the picture left
            const int part=100-(100-keep)*level_/fade_steps;
            for(int x=p.left(y);x<p.right(y);++x)cell(x,y,[&](uint32_t q){
                uint32_t out=0;for(int s=0;s<24;s+=8)out|=((q>>s&255u)*static_cast<uint32_t>(part)/100u)<<s;return out;});
        }
        int line=0;
        for(const Row& r:shown_.rows){
            if(r.elements.empty())continue;
            const int y=p.first+line*p.pitch,x=p.left(y+5)+4+p.label-r.word_w;
            for(int b=-1;b<=cell_h;++b)for(int a=-1;a<=r.word_w;++a){
                if(const int k=r.at(a,b)){dot(x+a,y+1+b,k==2?ink:soft);continue;}
                bool beside=false;for(int j=-1;j<=1;++j)for(int i=-1;i<=1;++i)beside=beside || r.at(a+i,b+j);
                if(beside)dot(x+a,y+1+b,word_line);
            }
            for(size_t n=0;n<r.elements.size();++n){
                const Element& e=r.elements[n];const int k=static_cast<int>(n);
                const int ey=y+k/per_line*p.pitch,ex=p.left(ey+5)+4+p.label+word_gap+k%per_line*element_step;
                for(int b=-1;b<=cell_h;++b)for(int a=-1;a<=cell_w;++a){
                    if(e.has(a,b))dot(ex+a,ey+b,e.px[static_cast<size_t>(b*cell_w+a)]);
                    else if(e.has(a-1,b) || e.has(a+1,b) || e.has(a,b-1) || e.has(a,b+1))dot(ex+a,ey+b,element_line);
                }
            }
            line+=r.lines();
        }
    }
private:
    Table shown_,next_;
    int level_=0;bool settled_=false;
};
} // namespace viewer_weak
