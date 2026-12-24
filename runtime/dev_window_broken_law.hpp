/* The Judge card after a broken law (16:9 battles; owner's yes to the picture of Dec 22).
 *
 * Once the law is broken the DS replaces the upper screen's law page with another one: the objective in a teal bar
 * and six compartments. A clan member knocked out from then on cannot be revived and stands in one of them behind
 * bars. The old Judge card would go on showing a law and a privilege that no longer count.
 *
 *   Page    reads the DS upper screen: which of the two pages it shows, and what stands in the compartments. The
 *           page counts only when it has settled (it slides in with a bounce). The compartments are alike, so a
 *           pixel that differs from an empty one belongs to the figure or its bars; pose, order and bars are the
 *           game's own, live.
 *   Popup   when that card opens by itself: a member has gone behind bars.
 *   Cards   which card is on the slide. The other one comes only when the first has gone (a law broken while the
 *           card is open: it leaves, the new one follows).
 *   render  the card, 222 x 80 DS pixels or wider for a long objective. Bar, tab and compartments are drawn here
 *           (no screen region, no art of the game); only the letters and the figures are the game's.
 */
#pragma once
#include "dev_window_law.hpp"

namespace viewer_broken {

using viewer_law::Painter;
using viewer_law::Font;
using viewer_law::card_clear;

constexpr int cells=6,cell_w=32,cell_h=77;            // what is read of a compartment: its opening and all above it (figures drop in over the bar)
constexpr int ds_x=12,ds_pitch=40,ds_y=0,arch_y=32;   // where the first one is on the DS upper screen; below arch_y all are alike
constexpr int covered_y=68;                           // the Weak / Immune box covers the page from this row on
constexpr int card_h=80,pitch_min=36;
constexpr uint32_t k_bar=0x30928a,k_edge=0x184959,k_page=0x206971,k_dark=0x102838,k_stone=0x184959,k_stone2=0x183849,k_key=0x185969,
    k_sill=0x186169,k_disc=0x186171,k_bang=0x51b29a,k_bang_shade=0x207971;
constexpr uint32_t k_wall[5]={0x185161,0x185969,0x186169,0x186971,0x207979},k_side[6]={0x185161,0x185969,0x186169,0x186971,0x207979,0x288282},
    k_floor[2]={0x389282,0x41a28a};
constexpr viewer_law::Ink ink_objective{0x101810,0x101810,0xaaba9a};

inline uint32_t px(const uint32_t* u,int x,int y){return u[y*256+x]&0xffffffu;}
inline bool is(const uint32_t* u,int x,int y,uint32_t c){return viewer_hud::close_to(px(u,x,y),c,3);}
// A colour of an empty compartment (its picture has thirteen).
inline bool empty_colour(uint32_t v){
    for(const uint32_t c:{0x102838u,0x184959u,0x186971u,0x389282u,0x207979u,0x185969u,0x288282u,0x41a28au,0x183849u,0x185161u,0x186169u,0x206971u,0x183049u})
        if(viewer_hud::close_to(v,c,3))return true;
    return false;
}
// A colour of what is above the openings: bar, words, tab and arches.
inline bool above_colour(uint32_t v){
    for(const uint32_t c:{k_bar,0xaaba9au,0x101810u,0x186171u,0x187979u,0x187171u,0x41b29au,0x51b29au,0x184151u,0x186169u,0x186969u})
        if(viewer_hud::close_to(v,c,3))return true;
    return empty_colour(v);
}
// The page after a broken law, at rest and in full light: the bar's last row and the row under its edge, then the
// posts of the compartments. On its way in the same rows are one or more pixels off.
inline bool settled(const uint32_t* u){
    if(!u)return false;
    for(const int x:{47,127,250})if(!is(u,x,1,k_bar))return false; // between the compartments: a figure may be dropping in
    if(!is(u,250,15,k_bar) || !is(u,250,16,k_edge) || !is(u,250,17,k_edge) || !is(u,250,18,k_page))return false;
    for(int i=1;i<cells;++i)if(!is(u,ds_x+ds_pitch*i-5,50,k_stone) || !is(u,ds_x+ds_pitch*i-2,50,k_dark))return false;
    return true;
}
// The law page, at rest and in full light.
inline bool law_page(const uint32_t* u){
    if(!u)return false;
    for(const int x:{31,140,250})if(!is(u,x,1,viewer_law::k_bar))return false;
    return is(u,250,15,viewer_law::k_bar) && is(u,250,17,viewer_law::k_bar_edge);
}

using Pixels=std::vector<uint32_t>; // on the heap: together these are 130 KB, and a window may stand on a test's stack
struct Cell {
    bool filled=false;
    Pixels px=Pixels(static_cast<size_t>(cell_w)*cell_h); // card_clear where the empty compartment shows
    bool operator==(const Cell& o)const{return filled==o.filled && px==o.px;}
};

struct Page {
    bool broken=false,law=false;  // law: the law page has been seen since the start (of the battle, or of the loaded save)
    std::array<Cell,cells> cell{};
    void reset(){*this=Page{};}
    int count()const{int n=0;for(const Cell& c:cell)n+=c.filled;return n;}
    // Once per frame of a battle. False: nothing new.
    bool update(const uint32_t* u){
        if(law_page(u)){const bool news=broken;if(news)reset();law=true;return news;}
        if(!settled(u))return false; // sliding, dimmed or another page: what was read stays
        const bool first=!broken;broken=true;
        const bool covered=!is(u,ds_x+ds_pitch-5,covered_y+2,k_stone); // the box comes and goes in one frame
        const int rows=covered?covered_y-ds_y:cell_h;
        learn(u,rows,first);
        bool news=first;
        for(int i=0;i<cells;++i){
            Cell now=read(u,i,rows);
            if(covered){ // under the box: the rows known from before, unless this figure is a new one
                const Cell& was=cell[static_cast<size_t>(i)];
                const size_t n=static_cast<size_t>(rows)*cell_w;
                if(now.filled && was.filled)std::copy(was.px.begin()+static_cast<std::ptrdiff_t>(n),was.px.end(),now.px.begin()+static_cast<std::ptrdiff_t>(n));
            }
            if(!(now==cell[static_cast<size_t>(i)])){cell[static_cast<size_t>(i)]=now;news=true;}
        }
        return news;
    }
private:
    Pixels empty_=Pixels(static_cast<size_t>(cell_w)*cell_h); // an empty compartment as the game draws it
    int known_=0;                                             // rows of it that have been seen
    Pixels above_=Pixels(static_cast<size_t>(256)*arch_y),still_=above_; // bar, words, tab and arches; what stands there now, if not that
    bool above_known_=false;
    int waited_=0;
    static uint32_t at(const uint32_t* u,int i,int x,int y){return viewer_broken::px(u,ds_x+ds_pitch*i+x,ds_y+y);}
    void learn(const uint32_t* u,int rows,bool first){
        // Above the openings each compartment has its own picture (words, tab): the page as it came. A figure only drops
        // through; if something else stays there it is the page's. A save loaded while one is dropping: once it is through.
        if(first)above_known_=false;
        if(!above_known_ && std::all_of(u,u+above_.size(),[](uint32_t v){return above_colour(v&0xffffffu);})){std::copy(u,u+above_.size(),above_.begin());above_known_=true;}
        if(above_known_ && std::equal(above_.begin(),above_.end(),u))waited_=0;
        else if(!waited_ || !std::equal(still_.begin(),still_.end(),u)){std::copy(u,u+still_.size(),still_.begin());waited_=1;}
        else if(++waited_>=30){above_=still_;above_known_=true;waited_=0;}
        for(int i=cells-1;i>=0 && known_<rows;--i){ // filled from the left: the last one is the likeliest
            bool bare=true;
            for(int y=arch_y;y<rows && bare;++y)for(int x=0;x<cell_w && bare;++x)bare=empty_colour(at(u,i,x,y));
            if(!bare)continue;
            for(int y=arch_y;y<rows;++y)for(int x=0;x<cell_w;++x)empty_[static_cast<size_t>(y)*cell_w+x]=at(u,i,x,y);
            known_=rows;
        }
    }
    Cell read(const uint32_t* u,int i,int rows)const{
        Cell c;std::fill(c.px.begin(),c.px.end(),card_clear);
        for(int y=0;y<rows;++y)for(int x=0;x<cell_w;++x){
            const uint32_t v=at(u,i,x,y);const size_t k=static_cast<size_t>(y)*cell_w+x;
            if(y<arch_y?above_known_?v==(above_[static_cast<size_t>(y)*256+static_cast<size_t>(ds_x+ds_pitch*i+x)]&0xffffffu):above_colour(v):
               y<known_?v==empty_[k]:empty_colour(v))continue;
            c.px[k]=v;c.filled=true;
        }
        return c;
    }
};

// The game's message box ("You've lost the protection of your judge! ..."): its plain rows on the DS lower screen.
inline bool message_box(const uint32_t* lower){
    if(!lower)return false;
    int rows=0;
    for(int y=40;y<152;++y){
        int run=0,best=0;
        for(int x=0;x<256;++x){run=px(lower,x,y)==0x247d86?run+1:0;best=std::max(best,run);}
        if(best>=40 && ++rows>=8)return true;
    }
    return false;
}

// A menu, an HP card, the attack preview or a button of the game is on screen (all of them are pieces the runtime moves).
inline bool pieces_up(const viewer_hud::UiLayout& ui){
    for(int i=0;i<ui.n;++i)if(!ui.g[static_cast<size_t>(i)].scene)return true;
    return false;
}
// The card opens by itself, once, when a member goes behind bars (owner's yes, Dec 22), and leaves again:
//  - knocked out later: at once, with the figure dropping in as on the DS;
//  - at the violation itself: after the game's words and its message box, with the figure at rest.
// It never stands beside something to read (`busy`: a menu, a card or the attack preview; or the message box): it leaves
// or waits, and what has waited too long is not shown any more. A button, click or touch sends it away and goes to the
// game as always.
struct Popup {
    // Frames, the slide in included. The DS lets a member drop in and closes the bars in 42 frames, with nothing else on
    // screen; the next turn begins about 140 frames after the first sight. 100 and the slide out stay inside that pause.
    static constexpr int stay=100,stay_rest=70,last_one=60,wait_max=90;
    static constexpr int menu_sure=12; // so many frames in a row a piece is up before it ends the violation's words
    static constexpr int gone=60; // so long fewer figures: one has really left its compartment
    int left=0;          // frames it still stays
    int known=-1;        // members behind bars so far; -1 = the page has not been seen yet
    int waiting=0;       // frames left to begin showing the new ones; 0 = nobody new
    // A button or the pointer went down since the last frame. The window notes it at the moment of the press: a short tap
    // is over again before the next frame, and a look at the buttons that are held then would miss it.
    bool player_input=false;
    bool words=false,box=false; // the violation's words are up; its message box has been seen
    void reset(){*this=Popup{};}
    bool step(const Page& p,bool busy,bool message){
        const bool pressed=player_input;
        player_input=false;
        if(!p.broken){reset();if(p.law)known=0;return false;} // the law stands
        const int n=p.count();
        if(known<0){                                          // the law page was not seen before
            // Somebody is behind bars: a save loaded in between, those are not new. Nobody yet: it may be breaking just now.
            known=n;was_broken_=true;words=unread_=n==0;return false;
        }
        if(!was_broken_){was_broken_=true;words=true;}
        if(words){
            box=box || message;
            // One stray piece is no menu: the word itself, swinging away, was moved for six frames once, and the card never came.
            busy_for_=busy && !message?busy_for_+1:0;
            const bool menu=busy_for_>=menu_sure,read=box && !message;
            if(menu || (read && busy))waiting=0;              // a menu is up already: too late
            // A card that still leaves as the law breaks (nobody is behind bars yet) does not end the words.
            if(read || (menu && (box || n>0 || unread_)))words=false;
        }
        const bool more=n>known;
        if(more){waiting=wait_max;if(left>0)left=std::max(left,last_one);}
        fewer_=n<known?fewer_+1:0;                            // a figure that is hidden for a moment is not a new one later
        if(more || fewer_>=gone){known=n;fewer_=0;}
        if(left>0){
            waiting=0;--left;
            if(busy || message || pressed)left=0;
        }else if(waiting>0 && !words){
            if(pressed)waiting=0;
            else if(busy || message)--waiting;
            else{left=more?stay:stay_rest;waiting=0;}
        }
        return left>0;
    }
private:
    bool was_broken_=false,unread_=false;
    int fewer_=0,busy_for_=0;
};

struct Cards {
    Page page;
    Popup popup;
    bool shown=false; // the card on the slide is the one after a broken law
    // One slide step per game frame. The card that no longer fits leaves first.
    void step(unsigned& slide,bool open,unsigned last){
        if(slide==0)shown=page.broken;
        if(open && shown==page.broken){if(slide<last)++slide;}
        else if(slide>0)--slide;
    }
};

inline int card_width(const char* objective,const Font& f,int base){
    if(!f.ok())return base;
    return std::clamp(viewer_law::card_goal_x+viewer_law::card_text_width(f,objective)+viewer_law::card_goal_end,base,base+viewer_law::card_goal_extra);
}

// One compartment, `l`,`t` = its opening's upper left corner.
inline void draw_cell(const Painter& p,int l,int t){
    constexpr int open=43;
    for(int y=0;y<open;++y)for(int x=0;x<cell_w;++x){ // walls and floor in steps of light, as deep as the game's
        const bool back=x>=9 && x<23;const int fy=y-23,odd=(x+y)%2;
        uint32_t c;
        if(fy>=1 && std::abs(2*x-31)<=14+fy)c=k_floor[fy<8 || (fy<10 && odd)?0:1];
        else if(back && y<23)c=k_wall[std::clamp((y+odd-1)/5,0,4)];
        else if(back && y==23)c=k_sill;
        else c=k_side[std::clamp((y+odd-1)/7,0,5)];
        p.put(l+x,t+y,c);
    }
    for(int y=-1;y<=open;++y)for(const int x:{-2,-1,32,33})p.put(l+x,t+y,x==-1 || x==32?k_dark:k_stone2);
    for(int x=-2;x<34;++x){
        p.put(l+x,t-1,k_dark);p.put(l+x,t+open,k_dark);p.put(l+x,t+open+1,x>4 && x<27?k_stone2:k_dark);p.put(l+x,t+open+2,k_dark);}
    for(int y=0;y<12;++y)for(int x=-2;x<34;++x){ // the arch: a flat fan of stones with a keystone
        const double dx=x-15.5,dy=(12-y)*1.45,r=std::sqrt(dx*dx+dy*dy);
        if(r>17.8)continue;
        const double a=std::atan2(dy,dx)*57.29577951308232;
        bool joint=false;for(const int k:{24,46,68,112,134,156})joint=joint || std::fabs(a-k)<3.2;
        uint32_t c=r>16.3 || joint || (r>7.5 && r<8.8)?k_dark:r>8.8?k_stone:k_stone2;
        if(std::fabs(dx)<3)c=(y==3 || y==4) && std::fabs(dx)<2?k_key:std::fabs(dx)>2?k_dark:k_stone2;
        p.put(l+x,t-13+y,c);
    }
}

inline void render(const Page& page,const char* objective,const Font& f,uint32_t* out,int w,int h){
    if(!out || w<=0 || h<=0)return;
    const Painter p{out,w,h};
    p.box(0,0,w,h,card_clear);
    const auto inside=[&](int x,int y){return viewer_law::card_inside(x,y,w,h);};
    for(int y=0;y<h;++y)for(int x=0;x<w;++x)p.put(x,y,y<16?k_bar:y<18?k_edge:k_page);
    if(f.ok())viewer_law::card_text(p,f,viewer_law::card_goal_x,0,objective,ink_objective,w-viewer_law::card_goal_end);
    // Six compartments side by side, a little closer than on the DS while the card is narrower than the screen.
    const int pitch=std::min(ds_pitch,pitch_min+std::max(0,w-viewer_hud::law_card_w)/(cells-1)),top=32;
    const int left=(w-(pitch*(cells-1)+cell_w+4))/2+2;
    for(int i=0;i<cells;++i)draw_cell(p,left+pitch*i,top);
    for(int y=0;y<26;++y)for(int x=0;x<30;++x){ // the round "!" tab: disc, light ring, the ring's edge
        const int d=(x-9)*(x-9)+(y-5)*(y-5);
        if(4*d<=33*33 || (4*d<=37*37 && y>=16))p.put(x,y,d<=13*13?k_disc:4*d<=33*33?k_bar:k_edge);
    }
    for(int j=0;j<13;++j)for(int i=0;viewer_law::card_bang[j][i];++i)
        if(viewer_law::card_bang[j][i]=='#'){p.put(8+i,4+j,k_bang_shade);p.put(7+i,3+j,k_bang);}
    for(int i=0;i<cells;++i){ // what stands in them, the game's own pixels, one row higher than on the DS like the rest
        const Cell& c=page.cell[static_cast<size_t>(i)];
        if(c.filled)for(int y=0;y<cell_h;++y)for(int x=0;x<cell_w;++x)
            if(const uint32_t v=c.px[static_cast<size_t>(y)*cell_w+x];v!=card_clear)p.put(left+pitch*i+x,ds_y-1+y,v);
    }
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){ // the law card's corners and outline
        if(!inside(x,y)){out[static_cast<size_t>(y)*w+x]=card_clear;continue;}
        if(!inside(x-1,y) || !inside(x+1,y) || !inside(x,y-1) || !inside(x,y+1))p.put(x,y,k_dark);
    }
}

} // namespace viewer_broken
