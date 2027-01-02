#pragma once

#include "dev_input.h"
#include "dev_picture_limits.hpp"
#include "dev_window_clan.hpp"
#include <array>

// The original game owns the bid, standings, event overlays and clock. This
// viewer only lays out the two completed video planes in one wide picture.
namespace viewer_auction_bidding {
using viewer_clan::Rect;
using Canvas=std::vector<uint32_t>;
using Screen=const uint32_t*;
using FaceKeys=std::array<uint32_t,4>;
inline constexpr FaceKeys native_positions{DEV_BUTTON_X,DEV_BUTTON_Y,DEV_BUTTON_A,DEV_BUTTON_B};
inline constexpr std::array<Rect,4> face_slots{{
    {304,0,31,17},{270,8,31,17},{338,8,31,17},{304,17,31,16}
}};
inline constexpr Rect pass_slot{262,189,43,25},retire_slot{307,189,67,25};
// Where the DS board writes the words of these two buttons, wide enough for all three languages: PASS, PASSER, PASAR;
// Retire, Abandonner, ": Abandonar".
inline constexpr Rect pass_word{206, 33, 40, 10}, retire_word{184, 179, 57, 10};
// The R key over PASS. French and Spanish have it two columns further right.
inline constexpr Rect pass_key{216, 20, 17, 11};
inline constexpr int pass_key_shift = 2;

namespace drawing {
constexpr int w=viewer_clan::width,h=viewer_clan::height;
constexpr uint32_t orange=0xeb6938,cream=0xdbd3cb,outline=0x381818;
inline uint32_t pixel(Screen s,int x,int y){return picture_limits::ds_pixel(s,x,y);}

// Same six-bit/channel rounding used by the game's master brightness control.
inline uint32_t shade(uint32_t rgb,int level){
    if(level==16)return rgb;
    uint32_t out=0;
    for(int bit:{0,8,16}){
        const auto value=((((rgb>>bit)&255)>>2)*level+8)>>4;
        out|=((value<<2)|(value>>4))<<bit;
    }
    return out;
}
inline int token_index(uint32_t key){
    switch(key){
        case DEV_BUTTON_Y:return 0;
        case DEV_BUTTON_B:return 1;
        case DEV_BUTTON_A:return 2;
        case DEV_BUTTON_X:return 3;
        default:return -1;
    }
}
// Each value comes from its native ledger header. Keep the dark outlines and
// black numerals, which are distinct from both purples in its background.
inline constexpr std::array<Rect,4> tokens{{
    {145,69,12,11},{169,69,12,11},{193,69,12,11},{217,67,12,13}
}};
inline constexpr std::array<Rect,4> faces{{
    {129,28,14,15},{153,44,14,15},{177,28,14,15},{153,8,14,15}
}};
struct Paint {
    Canvas& out;
    Screen lower;
    int light;
    uint32_t name_outline,name_ink,token_ink,button_ground,button_surround,ledger_ground,header_ground;
    Paint(Canvas& c,Screen screen,int level):out(c),lower(screen),light(level),
        name_outline(shade(outline,level)),name_ink(shade(cream,level)),token_ink(shade(orange,level)),
        button_ground(shade(0xaaa2c3,level)),button_surround(shade(0x69519a,level)),
        ledger_ground(shade(0x493879,level)),header_ground(shade(0x301869,level)){}
    void round(int x,int y,int rw,int rh,int radius,uint32_t rgb){
        viewer_clan::rounded(out,x,y,rw,rh,radius,shade(rgb,light));
    }
    template<class Filter> void stamp(Rect r,int x,int y,Filter filter){
        for(int j=0;j<r.h;++j)for(int i=0;i<r.w;++i){
            const auto p=pixel(lower,r.x+i,r.y+j);
            if(filter(p))picture_limits::set_page_pixel(out,x+i,y+j,p);
        }
    }
    void type(Rect r,int x,int y,uint32_t ink){
        const auto color=shade(ink,light);
        for(int j=0;j<r.h;++j)for(int i=0;i<r.w;++i)
            if(pixel(lower,r.x+i,r.y+j)==token_ink)picture_limits::set_page_pixel(out,x+i,y+j,color);
    }
    void token(int index,int x,int y){
        stamp(tokens[index],x,y,[&](uint32_t p){return p!=button_surround && p!=ledger_ground;});
    }
    // The part of `area` between its first and its last column with ink; w is 0 when there is none.
    template <class Filter>
    Rect ink_in(Rect area, Filter filter) const {
        int first = area.x + area.w, last = area.x - 1;
        for (int y = area.y; y < area.y + area.h; ++y) {
            for (int x = area.x; x < area.x + area.w; ++x) {
                if (filter(pixel(lower, x, y))) {
                    first = std::min(first, x);
                    last = std::max(last, x);
                }
            }
        }
        return {first, area.y, std::max(0, last - first + 1), area.h};
    }
    template <class Filter>
    void centred(Rect word, Rect slot, int y, Filter filter) {
        stamp(word, slot.x + (slot.w - word.w) / 2, y, filter);
    }
    void pass_button() {
        const auto ink = [&](uint32_t v) { return v != button_ground && v != button_surround; };
        const bool shifted = !ink_in({pass_key.x, pass_key.y, pass_key_shift, pass_key.h}, ink).w;
        const Rect key{pass_key.x + (shifted ? pass_key_shift : 0), pass_key.y, pass_key.w, pass_key.h};
        centred(key, pass_slot, 190, ink);
        centred(ink_in(pass_word, ink), pass_slot, 201, ink);
    }
    void retire_button() {
        constexpr int colon_width = 4;
        const auto ink = [&](uint32_t v) { return v != ledger_ground; };
        stamp({136, 179, 42, 10}, 319, 190, ink); // START
        Rect word = ink_in(retire_word, ink);
        // Spanish has a colon between START and the word. Here they stand on two lines, without it.
        int gap = 0;
        while (gap < word.w && ink_in({word.x + gap, word.y, 1, word.h}, ink).w) {
            ++gap;
        }
        if (gap <= colon_width) {
            word = ink_in({word.x + gap, word.y, word.w - gap, word.h}, ink);
        }
        centred(word, retire_slot, 201, ink);
    }
    void button(Rect r,int x,int y){
        stamp(r,x,y,[&](uint32_t p){return p!=button_ground && p!=button_surround;});
    }
    void controls(const FaceKeys& keys,bool pad){
        for(unsigned i=0;i<face_slots.size();++i){
            const int k=token_index(keys[i]);
            if(k<0)continue;
            const auto box=face_slots[i];
            const auto key=faces[k],coin=tokens[k];
            const int x=box.x+(box.w-(pad?coin.w:key.w+1+coin.w))/2;
            if(!pad)button(key,x,box.y+(box.h-key.h)/2);
            token(k,x+(pad?0:key.w+1),box.y+(box.h-coin.h)/2);
        }
    }
    // The longest area name (114 pixels) needs the gap between ROUND and its number.
    void header(){
        bool wide=false;
        for(int y=24;y<40 && !wide;++y)for(int x=110;x<128;++x)wide|=pixel(lower,x,y)==name_ink;
        if(!wide){
            type({12,11,76,12},8,4,0xffdb8b);
            stamp({0,24,111,16},86,2,[&](uint32_t v){return v!=header_ground;});
            return;
        }
        type({12,11,42,12},8,4,0xffdb8b);
        type({60,11,28,12},48,4,0xffdb8b);
        stamp({8,24,118,16},77,2,[&](uint32_t v){return v==name_ink || v==name_outline;});
    }
    void ledger(){
        for(int row=0;row<6;++row){
            const int sy=81+row*16,y=32+row*26;
            const auto strip=pixel(lower,125,sy+1);
            // The first two painted rows of text sit at a fixed origin. The
            // last two slots in a four-clan auction retain color but no name
            // or counts. Do not invent a row from its colored tab.
            bool occupied=false;
            for(int j=0;j<14 && !occupied;++j)for(int i=15;i<136;++i){
                if(pixel(lower,i,sy+j)==name_ink){occupied=true;break;}
            }
            round(260,y,118,24,3,occupied?0xbc915f:0xcaae7c);
            if(!occupied)continue;
            round(261,y+1,116,22,2,0x69492f);
            viewer_clan::band(out,264,y+3,3,7,strip);
            // Native numbers have a fixed origin in each 24-pixel cell. This
            // keeps single digits, zeros and changing counts aligned.
            stamp({15,sy,107,14},269,y-1,[&](uint32_t p){return p==name_ink || p==name_outline;});
            constexpr std::array<uint32_t,4> swatches{0x49badb,0x51b261,0xfbc351,0xeb7159};
            for(int i=0;i<4;++i){
                const int x=262+i*28;
                // One quiet marker per amount. The full numbered diamonds
                // already live in the controller diagram.
                const auto swatch=shade(swatches[i],light);
                for(int dy=-3;dy<=3;++dy){
                    const int inset=dy<0?-dy:dy;
                    viewer_clan::band(out,x+2+inset,y+16+dy,7-inset*2,1,swatch);
                }
                type({143+24*i,sy+2,15,10},x+11,y+11,0xffdc9a);
            }
        }
    }
};
// `retire`: the START / Retire button. The lot preview has none yet (the DS shows it only from
// the first round on), so its card leaves that place as plain card paper.
inline void background(Canvas& canvas,bool retire=true){
    viewer_clan::system_paper(nullptr,canvas);
    viewer_clan::card(canvas,3,1,376,214);
    viewer_clan::rounded(canvas,6,2,253,16,4,0x813e2c);
    viewer_clan::rounded(canvas,261,1,115,30,4,0x813e2c);
    for(Rect r:{pass_slot,retire_slot}){
        if(!retire && r.x==retire_slot.x)continue;
        viewer_clan::rounded(canvas,r.x,r.y,r.w,r.h,6,0x7d451c);
        viewer_clan::rounded(canvas,r.x+1,r.y+1,r.w-2,r.h-2,5,0xeaa534);
    }
}
}

struct Card {
    Canvas canvas;
    viewer_clan::Layout hits;
    void reset(){canvas.clear();hits.pieces.clear();interactive=false;}
    uint32_t key_at(int x,int y)const{
        if(!interactive)return 0;
        for(unsigned i=0;i<face_slots.size();++i)
            if(face_slots[i].contains(x,y))return drawing::token_index(keys[i])<0?0:keys[i];
        if(pass_slot.contains(x,y))return DEV_BUTTON_R;
        if(retire_slot.contains(x,y))return DEV_BUTTON_START;
        return 0;
    }
    void draw(Screen upper,Screen lower,const FaceKeys& token_keys=native_positions,bool positional_pad=false){
        paint(upper,lower,16,16,token_keys,positional_pad,true);
    }
    void draw_modal(Screen dialog_plane){
        if(!dialog_plane){reset();return;}
        // Retire replaces both planes with a black surround and the game's
        // own selector. Its original Continue default and cursor stay intact.
        // Never synthesize a token action behind an open dialog.
        interactive=false;hits.pieces.clear();
        canvas.assign(drawing::w*drawing::h,0);
        for(int y=0;y<192;++y)
            std::copy_n(dialog_plane+y*256,256,canvas.begin()+(12+y)*drawing::w+64);
    }
    void draw_transition(Screen upper,Screen lower,int upper_light,int lower_light,
                         const FaceKeys& token_keys=native_positions,bool positional_pad=false){
        paint(upper,lower,upper_light,lower_light,token_keys,positional_pad,false);
    }
    // v0.4.3 (top-screen audit gap 8): the lot preview ("The auction is about to begin." Take
    // Part / Skip). The DS shows this round's board (round, area, the token each button bids,
    // PASS and every clan's tokens) on its upper screen, the lot preview on its lower screen. The
    // same card: the lower screen in the arena, the board read from the upper screen beside it,
    // no Retire button. Stylus taps on the arena reach the game (Take Part / Skip); the card's
    // own buttons are not live before the bidding. `board_light`: the board's brightness 0..16.
    void draw_preview(Screen lot,Screen board,int board_light,
                      const FaceKeys& token_keys=native_positions,bool positional_pad=false){
        paint(lot,board,16,board_light,token_keys,positional_pad,false,true);
        if(!canvas.empty() && board_light==16)hits.map({0,0,256,192},4,19);
    }
    // v0.4.7: a round the player sits out. The DS upper screen (the other clans, "Waiting for
    // other clans to finish...", the result) is live in the arena, the board beside it. A tap on
    // a button of the board is passed on as the tap it is on the DS; the game decides about it.
    // START / Retire is there exactly while the DS board shows it.
    void draw_watch(Screen arena,Screen board,int light,
                    const FaceKeys& token_keys=native_positions,bool positional_pad=false){
        const bool retire=board && light>0 && retire_shown(board,light);
        paint(arena,board,16,light,token_keys,positional_pad,false,!retire);
        if(canvas.empty() || light!=16)return;
        for(unsigned i=0;i<face_slots.size();++i){
            const int k=drawing::token_index(token_keys[i]);
            if(k<0)continue;
            const auto box=face_slots[i],key=drawing::faces[k],coin=drawing::tokens[k];
            const int width=positional_pad?coin.w:key.w+1+coin.w;
            hits.map({key.x,key.y,width,key.h},box.x+(box.w-width)/2,box.y+(box.h-key.h)/2);
        }
        hits.map({212,19,25,25},pass_slot.x+(pass_slot.w-25)/2,pass_slot.y);
        if(retire)hits.map({136,177,67,14},retire_slot.x,retire_slot.y+6);
    }
    static bool retire_shown(Screen board,int light){
        const auto ground=drawing::shade(0x493879,light);
        int ink=0;
        for(int y=179;y<189;++y)for(int x=136;x<210;++x)ink+=drawing::pixel(board,x,y)!=ground;
        return ink>=40;
    }
private:
    Canvas base,base_preview;
    FaceKeys keys{};
    bool interactive=false;
    void paint(Screen upper,Screen lower,int upper_light,int lower_light,const FaceKeys& token_keys,bool pad,bool accept,
               bool preview=false){
        using namespace drawing;
        if(!upper || !lower || upper_light<0 || upper_light>16 || lower_light<0 || lower_light>16){
            reset();return;
        }
        Canvas& paper=preview?base_preview:base;
        if(paper.empty())background(paper,!preview);
        canvas.resize(w*h);
        if(lower_light==16)canvas=paper;
        else if(!lower_light)std::fill(canvas.begin(),canvas.end(),0);
        else std::transform(paper.begin(),paper.end(),canvas.begin(),[&](uint32_t v){return shade(v,lower_light);});
        keys=token_keys;interactive=accept;hits.pieces.clear();

        // The entire 256 x 192 arena is reserved. The caller's already faded
        // upper plane supplies actors, stack heights, announcements, STOCK,
        // bid bubbles and every pixel of the bonus/progress bar.
        for(int y=0;y<192;++y)std::copy_n(upper+y*256,256,canvas.begin()+(19+y)*w+4);
        if(!lower_light)return;
        Paint p(canvas,lower,lower_light);
        p.header();
        p.type({20,65,63,11},196,4,0xffdb8b);
        p.controls(token_keys,pad);p.ledger();
        p.pass_button();
        if(preview)return; // the board has no START / Retire yet
        p.retire_button();
    }
};
}
