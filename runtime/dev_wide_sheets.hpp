#pragma once
#include "dev_message_windows.hpp"
#include "dev_quick_save.hpp"
#include "dev_auction_house.hpp"
#include "dev_picture_limits.hpp"
#include "dev_shop_cards.hpp"

// The end-of-round ledger is a different page from Records inside the lobby.
// Both this ledger and the introduction keyboard have an unused upper screen.
// Keep all input in the original game. Only remap the visible touch targets.
namespace viewer_wide_sheets {
using namespace viewer_clan;
using Canvas=std::vector<uint32_t>;
using Screen=const uint32_t*;
using viewer_auction_house::distance;
using viewer_auction_house::fade;
inline uint32_t at(Screen s,int x,int y){return picture_limits::ds_pixel(s,x,y);}

inline void title(Canvas& c,const DrawData& d,const char* text){
    c.resize(width*height);
    viewer_quick_save::backdrop(c);
    rounded(c,7,10,370,201,7,0x301a16);
    card(c,7,7,370,201);
    rounded(c,11,11,362,28,5,0x813e2c);
    band(c,16,37,352,1,0xb77b48);
    label(c,d,24,17,text,0x50201b,0x984932,0xffedc8);
}
inline void ornaments(Canvas& c,int x,int y,uint32_t a,uint32_t b){
    for(int i=-1;i<=1;i++)viewer_quick_save::gem(c,x+8*i,y,i?2:3,i?a:b);
}

// Check geometry as well as brightness. The bands and their rails must all
// belong to this table, including during fades. Ignore the animated fill.
inline int records_light(Screen s){
    if(!s || at(s,0,0) || at(s,255,0))return 0;
    const auto stripe=at(s,105,29);
    if(!stripe || stripe==at(s,105,10))return 0;
    int light=0,best=13;
    for(int k=16;k>0;--k){
        const int e=distance(stripe,fade(0x86343c,k))+distance(at(s,105,44),fade(0x9e3c3c,k))
                    +distance(at(s,105,10),fade(0x4d1c1c,k));
        if(e<best){light=k;best=e;}
        if(!e)break;
    }
    if(!light)return 0;
    int rails=0;
    for(int i=0;i<10;++i){
        const int y=29+15*i;
        if(distance(at(s,105,y),fade(i%2?0x9e3c3c:0x86343c,light))>5)return 0;
        if(distance(at(s,239,y),fade(0x241424,light))<=5)++rails;
    }
    return rails>=8?light:0;
}

// The coin of a token row: before its words ("1-Coin Tokens", "Jetons 1p", columns 20-34), in Spanish behind the one
// word ("Fichas", then the coin at columns 49-62). The game's texts have the order, so the language decides it.
struct CoinPlace {int first,last,to;bool behind;}; // DS columns, and where column 0 stands from the row's left edge
constexpr CoinPlace coin_place(dev_game_language::Language language){
    return language==dev_game_language::Language::spanish?CoinPlace{48,63,-10,true}:CoinPlace{20,34,-11,false};
}
inline void records(Screen s,int light,const DrawData& d,Canvas& c,Layout& hits){
    const auto coin=coin_place(d.language());
    title(c,d,d.word(viewer_words::auction_records));
    hits.pieces.clear();
    ornaments(c,346,25,0xb47746,0xf5c779);
    for(int k=0;k<2;k++){
        const int x=15+180*k;
        rounded(c,x,46,174,134,5,0xb47d49);
        rounded(c,x+1,47,172,132,4,0xf1d59a);
        for(int j=0;j<5;j++){
            const int i=k*5+j,y=49+26*j;
            if(!(j%2))rounded(c,x+3,y-1,168,25,3,0xe6c387);
            label(c,d,x+(k && j<4 && !coin.behind?27:10),y,d.word(static_cast<viewer_words::Word>(viewer_words::played+i)),0xe8cc90,0xc69760,0x563323);
            rounded(c,x+10,y+17,152,5,2,0x703421);
            rounded(c,x+11,y+18,150,3,1,0x99553b);
        }
    }
    band(c,20,183,343,1,0xbf8f56);
    const bool back=at(s,236,174)!=at(s,211,174) &&
                    distance(at(s,236,174),fade(0xffcf55,light))<=5;
    if(back)viewer_shop_cards::button_body(c,320,187,45);
    if(light<16)for(auto& v:c)v=fade(v,light);
    // Copy live digits at their own pitch: do not turn counters into guessed
    // totals or recalculate their independently scaled progress meters.
    for(int i=0;i<10;++i){
        const int x=15+180*(i/5),y=49+26*(i%5),sy=29+15*i;
        const auto ink=[&](int dx,int dy){return (at(s,dx,sy+dy)>>16)>(at(s,105,sy+dy)>>16)+2;};
        int first=107;
        while(first<=150 && ![&]{for(int dy=-7;dy<=7;++dy)if(ink(first,dy))return true;return false;}())++first;
        // Keep the number's first digit where it was measured before the right half of the picture was
        // on its DS columns (dev_wide_clip.hpp).
        const int left=first>128?19:20;
        for(int dy=-7;dy<=7;dy++)for(int dx=first;dx<=150;dx++)
            if(ink(dx,dy))picture_limits::set_page_pixel(c,x+left+dx,y+8+dy,fade(0x6e291b,light));
        if(i>=5 && i<9){
            for(int dy=-7;dy<=7;++dy)for(int dx=coin.first;dx<=coin.last;++dx){
                const auto p=at(s,dx,sy+dy);
                if(p!=at(s,17,sy+dy))picture_limits::set_page_pixel(c,x+dx+coin.to,y+8+dy,p);
            }
        }
        for(int u=0;u<150;u++){
            const auto col=at(s,167+u*72/150,sy);
            if((col>>16)>(at(s,105,sy)>>16))band(c,x+11+u,y+18,1,3,col);
        }
        // Preserve the game's bright travelling spark at the current bar tip.
        for(int dy=-7;dy<=7;dy++)for(int dx=159;dx<246;dx++){
            const auto v=at(s,dx,sy+dy);
            if(((v>>8)&255)>unsigned(12*light) && (v>>16)>unsigned(13*light))
                picture_limits::set_page_pixel(c,x+11+(dx-167)*150/72,y+19+dy,v);
        }
    }
    if(back){
        viewer_shop_cards::ink(s,c,{229,176,23,14},331,188,[&](unsigned v){
            return distance(v,fade(0xe7a634,light))>5 && distance(v,fade(0xffcf55,light))>5;
        });
        if(light==16)for(int x:{320,342})hits.map({229,175,23,16},x,187);
    }
}


// The entire keyboard slides down from above, independently of the name
// strip. Follow its two side rails to the last visible row. No timer.
inline bool name_grid(viewer_shop::Ram r){
    // US introduction. Verify both the 10 x 6 keyboard and its live grid
    // descriptor (170 x 108, pitch 17 x 18). Its storage outlives the slide.
    constexpr uint32_t keys=0x021d51a0;
    const auto grid=r.u32(keys+0x1c);
    return !(grid&3) && r.ok(grid,0xa2) && r.u32(keys+8)==0x003c000a &&
           r.u8(keys+5)<3 && r.u32(grid+0x90)==0x006c00aa && r.u32(grid+0x94)==0x00120011 &&
           r.u32(grid+0x98)==0x000a0006 && r.u16(grid+0xa0)==60;
}
inline int keyboard_rows(Screen s,viewer_shop::Ram ram={}){
    if(!s || at(s,0,0) || at(s,255,0))return 0;
    const bool grid=name_grid(ram);
    if(!at(s,6,0) || at(s,6,0)==at(s,7,0))return 0;
    if(!grid && (distance(at(s,6,0),0x9e5534)>8 || distance(at(s,7,0),0x7d4d2c)>8))return 0;
    int y=0;
    while(y<167 && at(s,6,y)==at(s,6,0))++y;
    if(y>166 || at(s,6,y)!=at(s,7,0) ||
       at(s,7,y)!=at(s,6,0) || at(s,7,y+1)!=at(s,7,0) || at(s,6,y+1))return 0;
    if(at(s,7,y/2)!=at(s,7,0))return 0;
    auto rail=[&](int x){return at(s,x,0)==at(s,6,0) && at(s,x,y/2)==at(s,6,0) && at(s,x,y)==at(s,7,0);};
    if(!rail(249))return 0;
    return y+2;
}

// Split a bigger destination into rectangles wholly inside one native
// target. A tap on a key's edge must not move to the next letter.
inline void target(Layout& hits,Rect dest,Rect source){
    for(int y=0;y<dest.h;y+=source.h)for(int x=0;x<dest.w;x+=source.w){
        const int w=std::min(source.w,dest.w-x),h=std::min(source.h,dest.h-y);
        hits.map({source.x+(source.w-w)/2,source.y+(source.h-h)/2,w,h},dest.x+x,dest.y+y);
    }
}

inline void key_action(Canvas& c,const DrawData& d,Screen s,int y,bool erase,Layout& hits,int shift){
    const int sy=erase?80:112;
    constexpr int x=287,w=80;
    // Follow the game's disabled Done button, including its icon palette.
    // A zero cursor index alone need not mean that the name is empty.
    const bool disabled=!erase && !shift && at(s,202,119)==0x65452c && at(s,238,119)==0x65452c;
    viewer_shop_cards::button_body(c,x,y,w);
    const char* text=d.word(erase?viewer_words::delete_letter:viewer_words::done);
    const int dx=(w-15-viewer_shop_cards::advance(d,text))/2;
    viewer_shop_cards::ink(s,c,{212,sy-shift,16,16},x+dx-2,y,[](uint32_t v){return v!=0xae4d2c && v!=0x65452c;});
    label(c,d,x+dx+15,y,text,0xe7a634,0xcf8e3c,0x382818);
    if(disabled){
        for(int j=y;j<y+16;++j)for(int i=x;i<x+w;++i){
            auto& p=c[j*width+i];
            p=fade(p,10);
        }
    }else if(!shift)target(hits,{x,y,w,16},{200,sy+3,40,16});
}

inline void name_bar(Canvas& c,Screen s,Layout& hits,bool ready){
    int top=166;
    while(top<192 && at(s,52,top)!=0xe79e4d)++top;
    if(top>171)return;
    rounded(c,196,15,165,22,5,0xe79e4d);
    for(int i=0;i<9;i++){
        // The sixth cell crosses the DS centre; the ones after it are wholly on the right.
        const int x=202+17*i,sx=57+14*i+(i>5);
        rounded(c,x,18,15,16,1,0xb74f28);
        viewer_shop_cards::ink(s,c,{sx,top+2,i==5?13:12,16},x+1,18,
            [](unsigned v){return v==0xdfd7cf || v==0x3c1c1c || v==0xffbe00;});
        if(ready)target(hits,{x,18,15,16},{sx,168,12,16});
        // The animated gold triangle bobs independently of the underline.
        for(int y=155;y<=166;++y){
            const auto tip_color=at(s,62+i*14+(i>4),y);
            if(tip_color!=0xffbe00 && tip_color!=0xffc714)continue;
            const int tip=y-155;
            for(int j=0;j<5;j++)band(c,x+2+j,7+tip+j,11-2*j,1,0x4d2c1c);
            for(int j=0;j<4;j++)band(c,x+4+j,7+tip+j,7-2*j,1,0xffcf45);
            break;
        }
    }
}

inline void keyboard(Canvas& c,const DrawData& d,Screen s,int rows,Layout& hits){
    hits.pieces.clear();
    title(c,d,d.word(viewer_words::name_character));
    // Slide over black until the field and the keyboard have arrived.
    const int shift=168-rows;
    const bool ready=shift==0;
    if(shift<18)name_bar(c,s,hits,ready);
    rounded(c,19,59,250,135,5,0xb8834f);
    rounded(c,20,60,248,133,4,0x985132);
    for(int i=0;i<3;i++){
        const int x=55+60*i;
        const bool selected=shift<=26 && at(s,36+i*47,26-shift)==0xc7753c;
        rounded(c,x,45,57,20,3,0x7d3e25);
        rounded(c,x+1,46,55,18,2,selected?0xd0823e:0xa95132);
        viewer_shop_cards::ink(s,c,{39+47*i,25-shift,32,16},x+12,46,
            [](unsigned v){return v==0x4d1c14 || v==0xffc76d || v==0xa65d3c;});
        if(ready)target(hits,{x,45,57,20},{35+47*i,26,38,14});
    }
    if(shift<=24){
        for(int n=0;n<2;n++){
            const Rect source{12+161*n,24-shift,18,15};
            copy(s,{source,25+219*n,46},c);
            if(ready)hits.map(source,25+219*n,46);
        }
    }
    for(int row=0;row<6;row++)for(int col=0;col<10;col++){
        const int x=24+24*col,y=69+20*row,sx=16+17*col+(col>6),sy=47+18*row-shift;
        const bool on=ready && at(s,sx,sy)==0xffae3c;
        rounded(c,x,y,23,19,2,on?0xffed85:0x58251d);
        rounded(c,x+1,y+1,21,17,1,on?0xffaf27:0xcb804b);
        rounded(c,x+1,y+2,21,16,1,on?0xbd5826:0xa4492a);
        viewer_shop_cards::ink(s,c,{sx+2,sy+1,col==6?14:13,16},x+5,y+1,
            [](unsigned v){return v==0xdfd7cf || v==0x3c1c1c;});
        if(ready)target(hits,{x,y,23,19},{sx+2,sy+2,13,14});
    }
    band(c,277,55,1,132,0xbf8f56);band(c,278,55,1,132,0xf7dc9e);
    ornaments(c,327,74,0xbd8852,0x925332);
    ornaments(c,327,172,0xbd8852,0x925332);
    key_action(c,d,s,99,true,hits,shift);
    key_action(c,d,s,132,false,hits,shift);
    if(!ready){
        const int delta=(height*shift+167)/168;
        std::move(c.begin()+delta*width,c.end(),c.begin());
        std::fill(c.end()-delta*width,c.end(),0u);
    }
}

// Done opens a variable-width question over the original keys. Sampling
// those keys again would cut the question into letters. Freeze the clean
// keyboard and place the game's own animated dialog intact above it.
struct NamePrompt {
    Canvas behind;
    bool clean=false;
    uint32_t question=0; // the game's window drawn over the keys, or 0; the message layer leaves it to this page
    void reset(){clean=false;question=0;behind.clear();}

    static Rect bounds(viewer_shop::Ram r){
        const auto manager=r.u32(0x021299ec),n=r.u32(manager);
        if((manager&3) || (n&3) || !r.ok(n,0x31c) || r.u32(n+0x274)!=n ||
           r.u16(n+0x318)!=0x102)return {};
        Rect box{r.u16(n+0x10),r.u16(n+0x12),r.u16(n+0x14),r.u16(n+0x16)};
        const int center2=2*box.x+box.w;
        if(box.y!=68 || box.h!=56 || box.w<32 || box.x<8 ||
           (center2!=256 && center2!=255))return {};
        return box;
    }
    static bool accepts(viewer_shop::Ram r,Rect box){
        constexpr uint32_t table=0x021312dc;
        const auto n=r.u32(r.u32(0x021299ec));
        if(r.u32(0x021299f0)!=n || r.u32(n+0x19c)!=table || r.u32(n+0x1a0)!=2 ||
           r.u32(n+0x1a8)!=4096 || r.u32(n+0x288)!=7)return false;
        for(unsigned i=0;i<2;++i){
            const auto p=table+20*i;
            if(r.u32(p)!=unsigned(box.x+8) || r.u32(p+8)!=unsigned(box.x+box.w-8) ||
               r.u32(p+4)!=88+16*i || r.u32(p+12)!=104+16*i || r.u32(p+16)!=1)return false;
        }
        return true;
    }
    void draw(Canvas& c,const DrawData& d,Screen s,int rows,Layout& hits,viewer_shop::Ram ram){
        const Rect box=rows==168?bounds(ram):Rect{};
        question=box.w?ram.u32(ram.u32(viewer_message_windows::window_manager_pointer)):0;
        if(!box.w){
            keyboard(c,d,s,rows,hits);
            behind.clear();clean=rows==168;
            return;
        }
        hits.pieces.clear();
        if(behind.empty()){
            if(!clean || c.size()!=width*height){
                // A snapshot can load directly into the question.
                title(c,d,d.word(viewer_words::name_character));
                name_bar(c,s,hits,false);
            }
            behind=c;
            clean=false;
        }
        c=behind;
        constexpr int dx=(width-256)/2,dy=(height-192)/2;
        // RAM starts opening before any ink arrives. Follow the rendered
        // outline row by row, including its rounded corners and shadow.
        auto edge=[](uint32_t p){return !p || p==0x963c2c || p==0xef6545;};
        int painted=0;
        for(int y=box.y;y<box.y+box.h;++y){
            int left=box.x,right=box.x+box.w-1;
            while(left<=right && !edge(at(s,left,y)))++left;
            while(right>=left && !edge(at(s,right,y)))--right;
            if(left>right)continue;
            std::copy_n(s+y*256+left,right-left+1,c.data()+(y+dy)*width+left+dx);
            ++painted;
        }
        if(painted>=box.h-2 && accepts(ram,box))
            for(int y:{88,104})hits.map({box.x+8,y,box.w-16,16},box.x+8+dx,y+dy);
    }
};

// Only the leading four rows of the name strip remain visible at the two
// ends of the slide. Cover them only on the otherwise blank frame.
inline bool strip_only(Screen s){
    return at(s,49,188)==0xe79e4d && at(s,192,188)==0xae6534 &&
           at(s,57,191)==0xd76534 && at(s,194,191)==0xe79e4d &&
           std::none_of(s,s+187*256,[](uint32_t p){return p&0xffffffu;});
}

// The game can change its palette and even move the table during Back.
// Once the completed ledger has a Back button, follow the actual display
// brightness, using the last complete card rather than resampling dim text.
struct LedgerExit {
    Canvas complete;
    uint64_t frame=0;
    int light=0,age=0;
    void reset(){light=age=0;complete.clear();}
    void ready(uint64_t now){reset();frame=now;light=16;}
    bool dim(Screen s,Canvas& c,Layout& hits,uint64_t now){
        if(!light)return false;
        if(now<=frame || now-frame>2 || age>=20 || c.size()!=width*height){
            reset();
            return false;
        }
        unsigned peak=0;
        for(int i=0;i<256*192;++i){
            peak=std::max(peak,(s[i]>>16)&255u);
            if(peak>=248)break;
        }
        const int level=peak ? std::max(1,int((peak+8)/16)) : 0;
        if(level==16 || level>light || !level){
            reset();
            return false;
        }
        if(!age)complete=c;
        light=level;frame=now;++age;
        hits.pieces.clear();
        std::transform(complete.begin(),complete.end(),c.begin(),
                       [level](uint32_t color){return fade(color,level);});
        return true;
    }
};

inline bool compose(LedgerExit& exit,NamePrompt& prompt,viewer_shop::Ram ram,uint64_t frame,Screen upper,Screen s,
                    const DrawData& d,Canvas& c,Layout& hits){
    if(!upper || !s || !d.assets || !d.assets->font.ok()){exit.reset();prompt.reset();return false;}
    const int rows=keyboard_rows(s,ram);
    if(!rows)prompt.reset();
    const int light=rows?0:records_light(s);
    if(!rows && !light && !exit.light && !strip_only(s))return false;
    // Do not hide the separate upper ledger on the Auction House visit.
    if(std::any_of(upper,upper+256*192,[](uint32_t p){return (p&0xffffffu)!=0;})){
        exit.reset();
        prompt.reset();
        return false;
    }
    if(!rows && exit.dim(s,c,hits,frame))return true;
    exit.reset();
    if(rows)prompt.draw(c,d,s,rows,hits,ram);
    else if(light){
        records(s,light,d,c,hits);
        if(!hits.pieces.empty())exit.ready(frame);
    }else if(strip_only(s)){
        hits.pieces.clear();c.assign(width*height,0);
    }else return false;
    return true;
}
} // namespace viewer_wide_sheets
