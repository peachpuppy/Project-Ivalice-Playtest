// The Weak / Half Damage / Immune / Absorb band beside the attack preview (runtime/dev_window_weak.hpp).
// Authored pictures only: bars stand for words, coloured blocks for elements.
#include "dev_window_weak.hpp"
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do{if(!(x)){std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#x);std::exit(1);}}while(0)
using namespace viewer_weak;
using Screen=std::vector<uint32_t>;
constexpr int W=342;
static void box(Screen& s,int x,int y,int w,int h,uint32_t c){for(int j=y;j<y+h;++j)for(int i=x;i<x+w;++i)s[static_cast<size_t>(j*256+i)]=c;}
struct Field {int x,word,elements;};                     // the word's first column, its width, how many elements
using Fields=std::array<Field,4>;
constexpr uint32_t dark=0x101008,rim=0x591c49;            // the element of darkness is nearly black
static uint32_t coat(int n){return n==0?dark:0x2060f0u+static_cast<uint32_t>(n)*0x1a0802u;}
static Screen page(const Fields& f,bool teal=false){
    Screen s(256*192,0x206971);
    const uint32_t ground=teal?0x79bab2:0xc3a271,letter=teal?0x283049:0x793818,edge=teal?0x000000:0xa26941;
    box(s,4,67,246,30,teal?0x181828:0x382810);box(s,6,68,242,28,ground);box(s,6,69,1,1,teal?0x415969:0x8a6941); // the box, its frame, a round corner
    for(int k=0;k<4;++k){
        const Field& q=f[static_cast<size_t>(k)];const int y=k&1?83:69;
        box(s,q.x,y+2,q.word-3,8,letter);box(s,q.x+2,y+4,q.word-8,2,edge);                 // letters
        box(s,q.x+q.word-1,y+4,1,1,letter);box(s,q.x+q.word-1,y+8,1,1,letter);             // the colon
        for(int n=0;n<q.elements;++n){const int x=q.x+q.word+3+n*9; // down to the last row, like the game's
            box(s,x,y+1,8,11,rim);box(s,x+1,y+2,6,9,coat(n));}
    }
    return s;
}
constexpr Fields english={{{32,25,1},{12,46,3},{133,33,0},{134,32,1}}},spanish={{{8,45,1},{15,38,2},{130,40,1},{133,37,0}}};
static Band full(const Screen& s){Band b;for(int i=0;i<12;++i)b.update(s.data(),true);return b;}
static uint32_t dim(uint32_t c,uint32_t part){uint32_t o=0;for(int s=0;s<24;s+=8)o|=((c>>s&255u)*part/100u)<<s;return o;}
constexpr uint32_t field=0x6090c0;

static void check_read(){
    for(const bool teal:{false,true})for(const Fields& f:{english,spanish}){
        const Screen s=page(f,teal);const Table t=read(s.data());
        const Field order[4]={f[0],f[1],f[2],f[3]};
        for(size_t k=0;k<4;++k){
            CHECK(static_cast<int>(t.rows[k].elements.size())==order[k].elements);
            if(!order[k].elements)continue;
            CHECK(t.rows[k].word_w==order[k].word && t.rows[k].at(0,3)==2 && t.rows[k].at(3,4)==1 && t.rows[k].at(order[k].word-1,4)==2);
            for(int n=0;n<order[k].elements;++n){
                const Element& e=t.rows[k].elements[static_cast<size_t>(n)];
                CHECK(e.has(0,1) && !e.has(8,1) && !e.has(0,0) && e.px[1*9]==rim && e.px[5*9+4]==coat(n));}
        }
    }
    const Screen none(256*192,0x206971);CHECK(read(none.data()).lines()==0);
}
static void check_place(){
    // Every number of rows and elements: clear of the damage number (to row 138), of the arrow's tip (column 225)
    // and of the attacker's nameplate, whose right side runs from column 124 (row 144) to 112 (row 189).
    for(int word:{25,46,48})for(int rows=1;rows<=4;++rows)for(int n=1;n<=(rows==4?5:7);++n){
        Fields f=english;for(int k=0;k<4;++k)f[static_cast<size_t>(k)]={k&2?128:6,k&2?33:word,k<rows?(k==0?n:1):0};
        const Screen s=page(f);const Table t=read(s.data());const Place p=place(t,W);
        CHECK(t.lines()==rows+(n>4) && p.width>0 && p.top>138 && p.bottom<=(t.lines()>4?191:188));
        CHECK(p.first+t.lines()*p.pitch<=p.bottom+2);
        for(int y=p.top;y<=p.bottom;++y)CHECK(p.right(y)<=228 && p.left(y)>124-(y-144)*12/45);
        // Words and elements lie on the band with their whole outline, the last row's too (five lines, review).
        Screen out(static_cast<size_t>(W*192),0xffffffu);full(s).paint(out.data(),W);int outlines=0;
        for(int y=0;y<192;++y)for(int x=0;x<W;++x){const uint32_t c=out[static_cast<size_t>(y*W+x)];
            CHECK((y>=p.top && y<=p.bottom && x>=p.left(y) && x<p.right(y)) || c==0xffffffu);
            outlines+=c==element_line && y==p.first+(t.lines()-1)*p.pitch+12;}
        CHECK(outlines>=8);
    }
    CHECK(place(Table{},W).width==0);
}
static void check_paint(){
    const Screen s=page(english);const Band b=full(s);CHECK(b.level()==fade_steps);
    Screen out(static_cast<size_t>(W*192),field);b.paint(out.data(),W);
    const Place p=place(b.shown(),W);const auto at=[&](int x,int y){return out[static_cast<size_t>(y*W+x)];};
    for(int y=0;y<192;++y)for(int x=0;x<W;++x)if(y<p.top || y>p.bottom || x<p.left(y) || x>=p.right(y))CHECK(at(x,y)==field); // nothing outside
    CHECK(at(p.left(p.top)+1,p.top)==dim(field,75) && at(p.left(p.top+1)+1,p.top+1)==dim(field,60)); // soft first and last rows, no frame
    CHECK(at(p.left(p.bottom)+1,p.bottom)==dim(field,75) && at(p.left(160)+1,160)==dim(field,45));
    // Row by row: the word right-aligned to the longest one, the elements in their own colours, one outline around all.
    int line=0;
    for(const size_t k:{0u,1u,3u}){
        const Row& r=b.shown().rows[k];const int y=p.first+line*p.pitch,x=p.left(y+5)+4+p.label-r.word_w;
        CHECK(at(x,y+1+3)==ink && at(x+3,y+1+4)==soft && at(x-1,y+1+3)==word_line);
        for(size_t n=0;n<r.elements.size();++n){
            const int ex=p.left(y+5)+4+p.label+word_gap+static_cast<int>(n)*element_step;
            CHECK(at(ex,y+1)==rim && at(ex+4,y+5)==coat(static_cast<int>(n)) && at(ex-1,y+5)==element_line && at(ex+8,y+5)==element_line);
        }
        ++line;
    }
    // Drawn twice as large (sharper sprites): the same picture, every pixel doubled.
    Screen big(static_cast<size_t>(W*2*384),field);b.paint(big.data(),W,2);
    for(int y=0;y<384;++y)for(int x=0;x<W*2;++x)CHECK(big[static_cast<size_t>(y*W*2+x)]==at(x/2,y/2));
    // The game's own fade to black takes the words along.
    Screen night(static_cast<size_t>(W*192),0u);b.paint(night.data(),W,1,0);for(const uint32_t c:night)CHECK(c==0);
    // Five elements: the fifth stands under the first.
    Fields many=english;many[1].elements=5;const Band c=full(page(many));Screen two(static_cast<size_t>(W*192),field);c.paint(two.data(),W);
    const Place q=place(c.shown(),W);const int y=q.first+2*q.pitch,ex=q.left(y+5)+4+q.label+word_gap;
    CHECK(c.shown().lines()==4 && two[static_cast<size_t>((y+5)*W+ex+4)]==coat(4));
}
static void check_fade(){
    const Screen a=page(english),b=page(spanish),none(256*192,0x206971);
    Band t;int before=0;
    const auto step=[&](const Screen& s,bool on){t.update(s.data(),on);CHECK(t.level()-before<=1 && before-t.level()<=fade_away);before=t.level();return before;}; // never a jump
    CHECK(step(a,true)==0);                                     // one reading alone shows nothing yet
    for(int i=1;i<=fade_steps;++i)CHECK(step(a,true)==i);
    CHECK(step(a,true)==fade_steps);
    // Half faded is really half: between the picture and the finished band.
    Band h;for(int i=0;i<1+fade_steps/2;++i)h.update(a.data(),true);
    Screen half(static_cast<size_t>(W*192),field);h.paint(half.data(),W);const Place p=place(h.shown(),W);
    CHECK(h.level()==fade_steps/2 && half[static_cast<size_t>(160*W+p.left(160)+1)]==dim(field,73));
    // Another target: the old words fade out whole, then the new ones come in. Never a mix.
    const Table old=t.shown();int gone=0;
    for(int i=0;i<30;++i){step(b,true);if(t.level()==0)gone=1;CHECK(gone?t.level()==0 || t.shown()==read(b.data()):t.shown()==old);}
    CHECK(gone && t.level()==fade_steps);
    // The preview ends: out softly with its last words, although the box is gone from the DS screen.
    for(int i=fade_steps-fade_away;i>=0;i-=fade_away)CHECK(step(none,false)==i);
    // It comes back while fading: on from there.
    for(int i=0;i<12;++i)step(a,true);
    step(none,false);step(none,false);
    const int low=t.level();CHECK(low>0 && step(a,true)>=low && step(a,true)>low);
    t.reset();before=0;CHECK(t.level()==0 && t.shown().lines()==0);
    // A target without any element: no band.
    Fields zero=english;for(auto& q:zero)q.elements=0;const Screen z=page(zero);for(int i=0;i<9;++i)CHECK(step(z,true)==0);
}
int main(){check_read();check_place();check_paint();check_fade();std::puts("dev_window_weak_test ok");}
