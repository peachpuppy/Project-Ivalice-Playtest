#pragma once
#include "dev_dispatch_cards.hpp"
#include "dev_dispatch_instruction.hpp"
#include "dev_picture_limits.hpp"

namespace viewer_dispatch {
enum class Prompt {none,leader,leader_tip,placement_tip,party,question,party_tip,party_message};

// The game signals an open window before it has grown to its final size.
// A warm background must cover all four text corners before we can move
// any text. The game state, not the colour, identifies the dialog.
inline bool window_filled(const uint32_t* lower,Rect b){
    if(!lower || b.w<16 || b.h<16)return false;
    for(int x:{b.x+6,b.x+b.w-7})for(int y:{b.y+4,b.y+b.h-5}){
        const auto col=px(lower,x,y);
        if((col>>16)<(col>>8&255)+36 || (col>>16)<(col&255)+36)return false;
    }
    return true;
}

// Only the board is magnified. All text, buttons and roster neighbours
// stay on the normal card pixel grid. Reject additional content outside
// the crop rather than losing a slot, a requirement or another message.
inline bool fits_board(const uint32_t* board,Rect crop){
    if(!board)return false;
    bool tile=false;
    for(int y=74;y<160;++y)for(int x=0;x<256;++x){
        const auto p=px(board,x,y);
        const unsigned g=p>>8&255,b=p&255;
        if(g>(p>>16) && g>b && b>=28 && b<=135)continue; // green floor and shadows
        if(!crop.contains(x,y))return false;
        if((p>>16)>g+32 && (p>>16)>b+32)tile=true;
    }
    return tile;
}
inline bool fits_heading(const uint32_t* upper){
    for(int y=0;y<26;++y)for(int x=123;x<180;++x){
        const auto p=px(upper,x,y);
        if(y<18?p!=px(upper,255,y):!parchment(p))return false;
    }
    return true;
}
// Only the lower layer is dimmed during an instruction. Lift the
// header and original return tab to match the undimmed roster.
inline uint32_t lift(uint32_t p){
    const auto channel=[](uint32_t n){return std::min(255u,2u*(n&255));};
    return channel(p>>16)<<16 | channel(p>>8)<<8 | channel(p);
}
// The floor around a moved piece stays behind. The dark outline of "Lv." (0x242c1c)
// is greener than it is red, but far darker than any floor shade.
inline bool floor_like(uint32_t p){
    const unsigned g=p>>8&255,b=p&255;
    return g>(p>>16) && g>b && b>=56;
}
// window: the game's instruction window, for the two prompts that have one.
// refused: the pictures are here, but this quest or formation does not fit.
// complete: gets the places of the parts that the game brings in after the page, as far as they have arrived.
// kept_back: the page's Back between two pictures, so that ours stands still while the game's own slides out.
// Any other failure is a part that has not finished arriving.
// The Back button at the lower screen's right edge, cut off there (DS columns 224-255). Its
// other end is its left one, mirrored. at(x,row) is the page's pixel, rows 173-191. The part
// behind the left end's B takes the last column, which is plain from edge to edge; column 251
// still has the tip of the arrow.
struct BackButton {
    static constexpr int first=224,top=173,rows=19,width=32,wide=40; // 40 on the canvas, with the closed end
    // The game slides the button in and out at the screen's edge. Only at rest does its outline begin in column `first`,
    // in the rows where its round left end reaches furthest.
    template <class At> static bool is_at_rest(const At& at) {
        constexpr int first_outline_row = 9, last_outline_row = 12;
        for (int row = first_outline_row; row <= last_outline_row; ++row) {
            if (floor_like(at(first, top + row))) return false;
        }
        return true;
    }
    template<class At,class Put> static void draw(const At& at,const Put& put,int x,int y){
        for(int j=0;j<rows;++j){
            const auto last=at(first+width-1,top+j);
            for(int i=0;i<wide+1;++i){
                const int other=wide-i; // the column of the left end that closes the right one
                const auto edge=other<8?at(first+other,top+j):last;
                const auto p=other<8?(floor_like(edge) || other<5 || j<4 || j>16?edge:last):i<width?at(first+i,top+j):last;
                if(!floor_like(p))put(x+i,y+j,p);
            }
        }
    }
    static Rect place(int x, int y) { return {x, y, wide + 1, rows}; }
    static void map(Layout& hits,int x,int y){
        hits.map({first,top,width,rows},x,y);
        hits.map({first+width-(wide+1-width),top,wide+1-width,rows},x+width,y);
    }
};
// The button as it last stood at rest. Ours stays in its place while the game's own slides away.
struct KeptBackButton {
    Canvas pixels;

    void clear() { pixels.clear(); }
    bool is_known() const { return !pixels.empty(); }
    template <class At> void remember(const At& at) {
        pixels.clear();
        for (int row = 0; row < BackButton::rows; ++row) {
            for (int x = 0; x < BackButton::width; ++x) pixels.push_back(at(BackButton::first + x, BackButton::top + row));
        }
    }
    // Takes a place on the DS screen, like the pictures it stands for.
    uint32_t operator()(int x, int y) const {
        return pixels[size_t(y - BackButton::top) * BackButton::width + x - BackButton::first];
    }
};

// The destination's panel on our page, and the colour of its thin outline.
constexpr Rect destination_panel{14, 33, 228, 32};
constexpr uint32_t destination_outline = 0x1c0c0c;
// With the head of a tall leader, which reaches over the panel.
constexpr Rect destination_place{5, 22, 240, 43};

inline bool draw_board(Canvas& c,Layout& hits,const uint32_t* u,const uint32_t* l,
                       const uint32_t* board,Prompt prompt,bool entering=false,bool* refused=nullptr,Rect window={},
                       std::vector<Rect>* complete=nullptr,KeptBackButton* kept_back=nullptr){
    using viewer_clan::rounded;
    hits.pieces.clear();
    if(refused)*refused=false;
    if(!u || !l || (prompt!=Prompt::leader && prompt!=Prompt::leader_tip && prompt!=Prompt::placement_tip) || !empty_well(u))return false;
    if(!fits_heading(u)){if(refused)*refused=true;return false;}
    const int roster=roster_start(u),split=split_header(l);
    if(roster<0 && refused)*refused=true;
    if(roster<0 || split<0)return false;
    const bool placement=prompt==Prompt::placement_tip;
    const bool tip=placement || prompt==Prompt::leader_tip;
    const int height=tip?106:145;
    const Rect crop{90,tip?94:84,91,(height-3)/2};
    if(!fits_board(board,crop)){if(refused)*refused=board!=nullptr;return false;}
    // The destination strip arrives several rows below its final position.
    // Locate its first continuous row, keeping the selector and all six pips.
    int banner=33;
    if(!placement){
        for(;banner<=42;++banner){
            int filled=0;
            for(int x=28;x<232;++x){
                const auto p=px(l,x,banner);
                if((p>>16)>=(p>>8&255))++filled;
            }
            if(filled>190)break;
        }
        if(banner>42 && !entering)return false;
    }
    const auto color=[&](int x,int y){auto p=px(l,x,y);return tip?lift(p):p;};
    const auto put=[&](int x,int y,uint32_t p){picture_limits::set_page_pixel(c,x,y,p);};
    const auto stamp=[&](Rect r,int dx,int dy){
        for(int y=0;y<r.h;++y)for(int x=0;x<r.w;++x){
            const auto p=color(r.x+x,r.y+y);
            if(floor_like(p))continue;
            put(dx+x,dy+y,p);
        }
    };
    viewer_clan::system_paper(nullptr,c);
    viewer_clan::card(c,1,0,382,216);
    rounded(c,5,3,374,29,5,0x753421);
    rounded(c,6,4,372,27,4,0xa55232);
    for(int y=3;y<=29;++y)for(int x=5;x<374-viewer_clan::rounded_inset(y-3,27,4);++x){
        const int k=x<split?x:x<split+118?split:x-118;
        put(5+x,1+y,color(k,y));
    }
    stamp({0,0,89,19},5,1);
    // The status tab itself has green lettering. Keep its opaque centre.
    for(int y=2;y<15;++y)for(int x=7;x<77;++x)put(5+x,1+y,color(x,y));
    const bool has_destination = banner <= 42; // else it still rises from below and fades in here once it is there
    if(placement){
        rounded(c,6,33,237,30,4,0x753421);
        for(int y=35;y<=61;++y)for(int x=0;x<233;++x)
            put(8+x,y,color(std::clamp(x+11,37,217),y));
    }else if(has_destination){
        stamp({9,banner,236,32},6,33);
        if(!tip)hits.map({9,banner,236,32},6,33);
    }
    rounded(c,247,33,132,30,4,0x966138);
    rounded(c,248,34,130,28,3,0xedd58f);
    copy(c,u,{0,0,123,26},251,35);
    constexpr int y0=65;
    for(const int x:{5,193}){
        rounded(c,x,y0,186,height,5,0x69432a);
        rounded(c,x+1,y0+1,184,height-2,4,0xae8754);
    }
    rounded(c,195,y0+2,182,height-4,3,0xebd38a);
    for(int j=0;j<height-4;++j){
        const int corner=viewer_clan::rounded_inset(j,height-4,3);
        for(int x=corner;x<182-corner;++x)
            put(7+x,y0+2+j,px(board,crop.x+x/2,crop.y+j/2));
    }
    if(!tip)hits.map(crop,7,y0+2,2);
    const int top=y0+height/2-50;
    copy(c,u,{roster,91,180,101},196,top);
    for(int x=0;x<180;++x){
        if(pip(px(u,roster+x,191)))put(196+x,top+101,0x102828);
        for(int j=roster+x>=252?0:97;j<101;++j)
            if(px(u,roster+x,91+j)==0xebc369)put(196+x,top+j,0xebd38a);
    }
    if(tip){
        rounded(c,5,172,374,41,5,0x421b15);
        rounded(c,6,173,372,39,4,0xbd6a44);
        rounded(c,7,174,370,37,3,0x963c2c);
        // Back stands at the right end of the bar, but the placement page has none.
        constexpr int bar_inner_end = 372;
        const int text_end = placement ? bar_inner_end : instruction_end_before_back;
        if (!draw_instruction(c, hits, l, window, text_end)) {
            hits.pieces.clear();
            if (refused) *refused = true;
            return false;
        }
    }
    KeptBackButton only_this_picture;
    KeptBackButton& back = kept_back ? *kept_back : only_this_picture;
    const bool back_rests = !placement && banner <= 42 && BackButton::is_at_rest(color);
    if (placement) back.clear();
    if (back_rests) back.remember(color);
    if (back.is_known()) {
        const int y = tip ? 182 : 186;
        BackButton::draw(back, put, 332, y);
        if (back_rests) BackButton::map(hits, 332, y);
        if (complete) complete->push_back(BackButton::place(332, y));
    }
    if (complete && banner <= 42) complete->push_back(destination_place);
    return true;
}
} // namespace viewer_dispatch
