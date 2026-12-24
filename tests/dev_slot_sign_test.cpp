// The gold sign of a finished game on the Save and Load cards (runtime/dev_system_slots.hpp).
// Also: the message over a darkened page ("Select a slot to save Game Complete data.") leaves the cards in place.
// Every picture here is authored: plain blocks and rings in the page's colours, no game art.
#include "dev_system_transition.hpp"
#include "slot_page_memory.hpp"
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);std::exit(1);}}while(0)
namespace slots=viewer_system_slots;
namespace fade=viewer_system_transition;
using Canvas=slots::Canvas;
enum class Shape { none, words, low_words, star };
struct Look { Shape sign[2]{Shape::none,Shape::none}; int selected=-1,drop[2]{0,0}; bool long_name=false,long_heading=false; };
constexpr uint32_t dark=0x141414,tab=0x864534,ground=0xbe653c;
static Canvas page(const Look& l){
    Canvas p(256*192,0x558e86);
    const auto fill=[&](int x,int y,int w,int h,uint32_t v){for(int j=y;j<y+h;++j)for(int i=x;i<x+w;++i)p[j*256+i]=v;};
    fill(4,5,248,18,0x964534);fill(4,23,248,1,dark);fill(0,31,4,1,0x204d55);fill(0,169,4,1,0x79ba9e);
    for(int n=0;n<2;++n){
        const int sy=70*n+l.drop[n];const bool chosen=n==l.selected;
        if(chosen){fill(13,34+sy,230,62,dark);fill(14,35+sy,228,60,0xff9e0c);fill(16,37+sy,224,56,tab);}
        else fill(16,37+sy,225,56,dark);
        fill(17,38+sy,223,54,ground);fill(17,38+sy,223,1,0xc78655);
        fill(17,chosen?37+sy:38+sy,l.long_heading?113:77,chosen?14:13,tab);
        fill(20,41+sy,l.long_heading?57:31,6,0x4d1c24);                    // heading
        fill(l.long_heading?97:63,40+sy,28,8,0x2ccfe7);                   // difficulty
        fill(166,40+sy,60,8,0x4d1c24);fill(22,58+sy,14,8,0xffcf55);        // time, level
        fill(60,58+sy,l.long_name?100:20,9,0xdfd7cf);
        fill(33,76+sy,9,9,0xe7e7ae);fill(126,76+sy,9,9,0xe7e7ae);          // both icons
        fill(112,79+sy,6,6,0xffffe7);fill(226,79+sy,6,6,0xffffe7);
        if(chosen)for(int j=0;j<11;++j)for(int i=0;i<11;++i){
            const int a=2*i-11,b=2*j-9,far=a*a+b*b;
            if(far<146 && !(a>0 && far>82))p[(35+sy+j)*256+5+i]=far<=10?0xffefbe:far<=18?0xff9e0c:far<=34?0xff6500:far<=82?0xff9e0c:far<=98?0xbe5d24:dark;
            else if(a>0 || far==146)p[(35+sy+j)*256+5+i]=far==146?0xca8761:j<10?0xff9e0c:dark; // two corners the unsigned card copies along
        }
        if(l.sign[n]==Shape::words || l.sign[n]==Shape::low_words){
            const int top=30+(l.sign[n]==Shape::low_words)+sy,letters=l.sign[n]==Shape::words?12:9;
            fill(9,top-1,7*letters+1,10,dark);
            for(int k=0;k<letters;++k){
                fill(10+7*k,top,6,2,0xff9e0c);fill(10+7*k,top+2,6,3,0xffc765);fill(10+7*k,top+5,6,2,0xffefbe);fill(10+7*k,top+7,6,1,0x7d3c1c);
                fill(12+7*k,top+3,2,2,dark);
            }
            if(l.sign[n]==Shape::low_words){fill(9,top+8,4,2,dark);fill(10,top+7,2,2,0x7d3c1c);} // one letter hangs lower
        }
        if(l.sign[n]==Shape::star){
            fill(3,33+sy,16,8,dark);fill(3,41+sy,5,3,dark);fill(14,41+sy,5,3,dark);
            fill(9,30+sy,4,3,dark);fill(10,31+sy,2,3,0xffc765);
            fill(4,34+sy,14,5,0xffc765);fill(7,34+sy,6,3,0xffefbe);fill(4,38+sy,14,1,0x7d3c1c);
        }
    }
    return p;
}
// Our page, and the picture that was on the screens last.
struct Seen : slots::State {
    Canvas last_lower;
    Canvas last_wide;
};
// Our page after this picture. Memory is one picture ahead: when it changes, the screens still show the last one.
static void see(Seen& s,const SlotPageMemory& memory,const Canvas& lower,const Canvas* wide=nullptr){
    const auto show=[&](const Canvas& narrow_one,const Canvas& wide_one){
        const bool has_wide=!wide_one.empty();
        slots::update(s,narrow_one.data(),has_wide?wide_one.data():nullptr,has_wide?342:0,memory.view());
    };
    const Canvas new_wide=wide?*wide:Canvas{};
    if(s.last_lower.empty())show(lower,new_wide);
    else show(s.last_lower,s.last_wide);
    show(lower,new_wide);
    s.last_lower=lower;
    s.last_wide=new_wide;
}
static SlotPageMemory load_page(const Look& l){return SlotPageMemory(viewer_slot_pages::Kind::load,l.selected);}
// The game's window whose inside is this box.
static MessageWindow window_of(int x,int y,int w,int h,bool answers,uint32_t phase){
    return {{x-2,y-2,w+4,h+4},viewer_prompt::full,answers,phase};
}
static Canvas cards(const Look& l){
    const Canvas p=page(l);
    Seen s;see(s,load_page(l),p);
    CHECK(slots::active(s) && s.stage==slots::Stage::pick && s.selected==l.selected);
    Canvas c;viewer_clan::Layout hits;
    slots::compose(s,nullptr,p.data(),c,nullptr,{},hits);
    return c;
}
// The game darkens the page in one step and opens a box over it; the words come some pictures later.
static void message_over_dark_page(){
    constexpr int width=viewer_clan::width,stride=342;
    Look look;look.selected=1;look.sign[1]=Shape::words;
    const Canvas bright=page(look);
    CHECK(slots::dim(0x964534)==0x451c18 && slots::dim(0x966d5d)==0x453028 && slots::dim(0x382c28)==0x181410);
    Canvas wide(stride*192,0);
    for(int y=172;y<192;++y)for(int x=stride-24;x<stride;++x)wide[y*stride+x]=x<stride-20 || y<174?0x652c0c:0xe7a634; // B button
    Seen s;viewer_clan::Layout hits;
    Canvas dark_page=bright;for(auto& v:dark_page)v=slots::dim(v);
    auto memory=load_page(look);
    // The game's window whose inside is this box: it darkens the page.
    const auto dark_window=[](int x,int y,int w,int h,uint32_t phase,int size=viewer_prompt::full){
        MessageWindow window=window_of(x,y,w,h,false,phase);
        window.size=size;
        window.darkens_page=true;
        return window;
    };
    // Without a page seen before, the parts under the box are unknown: the game's own picture stays.
    memory.open({dark_window(31,66,193,20,2)});
    see(s,memory,dark_page,&wide);CHECK(!slots::active(s));
    memory.open({});
    see(s,memory,bright,&wide);CHECK(slots::active(s) && !s.dimmed && s.selected==1);
    Canvas before;slots::compose(s,nullptr,bright.data(),before,nullptr,{},hits,wide.data(),stride);
    Canvas dark_wide=wide;for(auto& v:dark_wide)v=slots::dim(v);
    const auto step=[&](const MessageWindow& window,const Canvas& lower,const Canvas& plane){
        memory.open({window});
        see(s,memory,lower,&plane);
        CHECK(slots::active(s) && s.dimmed && s.stage==slots::Stage::message && s.selected==1);
        Canvas c;slots::compose(s,nullptr,lower.data(),c,nullptr,{},hits,plane.data(),stride);return c;
    };
    const auto box=[&](Canvas p,int w,int x,int y,int bw,int bh,bool words){
        for(int j=y;j<y+bh;++j)for(int i=x;i<x+bw;++i)p[j*w+i]=0x963c2c;
        for(int line=0;words && line<bh/16;++line)for(int i=x+5;i<x+bw-5;++i)if(i%3)p[(y+8+16*line)*w+i]=0xdfd7cf;
        return p;
    };
    const auto same_page=[&](const Canvas& c,int from,int to){ // darkened, but for the rail's rows
        for(int y=0;y<viewer_clan::height;++y)for(int x=0;x<width;++x)
            if(y<from || y>=to || x<15 || x>=369)if(c[y*width+x]!=slots::dim(before[y*width+x]))return false;
        return true;
    };
    CHECK(same_page(step(dark_window(31,66,193,20,0,1536),box(dark_page,256,100,72,40,8,false),dark_wide),0,0)); // it opens
    CHECK(same_page(step(dark_window(31,66,193,20,0),box(dark_page,256,31,66,193,20,false),dark_wide),0,0)); // still empty
    Canvas c=step(dark_window(31,66,193,20,2),box(dark_page,256,31,66,193,20,true),dark_wide);
    CHECK(s.dialog.w==193 && !s.wide_message && same_page(c,142,170));
    int words=0;for(int x=16;x<368;++x)words+=c[154*width+x]==0xdfd7cf;
    CHECK(words==122 && c[145*width+20]==0x48695e);
    // Another language may need two lines, nearly as wide as the DS picture.
    c=step(dark_window(4,66,248,36,2),box(dark_page,256,4,66,248,36,true),box(dark_wide,stride,47,66,248,36,true));
    CHECK(s.dialog.w==248 && s.wide_message && same_page(c,137,175));
    for(int line:{0,1}){words=0;for(int x=16;x<368;++x)words+=c[(145+16*line)*width+x]==0xdfd7cf;CHECK(words==158 || words==159);}
    const auto closing=dark_window(4,66,248,36,2,1792);
    CHECK(same_page(step(closing,box(dark_page,256,60,70,130,12,false),dark_wide),0,0));
    // "Saving data", two lines over the bright page; the chosen slot may keep its dot meanwhile.
    for(int selected:{1,-1}){
        memory.open({});
        see(s,memory,bright,&wide);CHECK(slots::active(s));
        Look writing=look;writing.selected=selected;
        const Canvas lower=box(page(writing),256,10,66,237,36,true),plane=box(wide,stride,53,66,237,36,true);
        memory.open({window_of(10,66,237,36,false,2)});
        see(s,memory,lower,&plane);
        CHECK(slots::active(s) && !s.dimmed && s.stage==slots::Stage::message && s.wide_message && s.selected==1);
        slots::compose(s,nullptr,lower.data(),c,nullptr,{},hits,plane.data(),stride);
        CHECK(std::equal(c.begin(),c.begin()+137*width,before.begin()));
    }
    memory.open({});
    see(s,memory,bright,&wide);CHECK(slots::active(s) && !s.dimmed && s.stage==slots::Stage::pick);
    slots::compose(s,nullptr,bright.data(),c,nullptr,{},hits,wide.data(),stride);CHECK(c==before && !hits.pieces.empty());
}
int main(){
    message_over_dark_page();
    constexpr int width=viewer_clan::width;
    int looks=0;
    for(Shape shape:{Shape::words,Shape::low_words,Shape::star})for(int where:{1,2,3})for(int selected:{0,1})
    for(int drop:{-1,0,1})for(bool long_name:{false,true})for(bool long_heading:{false,true}){
        Look bare;bare.selected=selected;bare.drop[0]=drop==1;bare.drop[1]=drop==-1?-1:0;bare.long_name=long_name;bare.long_heading=long_heading;
        Look with=bare;for(int n=0;n<2;++n)if(where>>n&1)with.sign[n]=shape;
        const Canvas a=cards(bare),b=cards(with),source=page(with);
        // The card with the sign is the same card in every pixel, and on it stands the whole sign.
        const int w=shape==Shape::words?85:shape==Shape::low_words?64:16,h=shape==Shape::words?10:shape==Shape::low_words?11:14;
        const int from_x=shape==Shape::star?3:9,from_y=shape==Shape::words?29:30;
        for(int y=0;y<viewer_clan::height;++y)for(int x=0;x<width;++x){
            uint32_t want=a[y*width+x];
            for(int n=0;n<2;++n)if(where>>n&1){
                const int i=x-((n?195:15)+(shape==Shape::star?-6:23)),j=y-46,sy=70*n+bare.drop[n];
                if(i<0 || j<0 || i>=w || j>=h)continue;
                const uint32_t v=source[(from_y+sy+j)*256+from_x+i];
                const bool own=shape==Shape::words || (shape==Shape::low_words && (j<10 || i<4)) ||
                    (shape==Shape::star && (j<3?i>5 && i<10:j<11 || i<5 || i>10));
                if(own)want=v;
            }
            if(b[y*width+x]!=want){
                std::fprintf(stderr,"shape %d where %d selected %d drop %d long %d %d: %d,%d is %06x, not %06x\n",int(shape),where,selected,drop,
                             long_name,long_heading,x,y,b[y*width+x],want);
                return 1;
            }
        }
        // On a page that fades, the same sign and the same chosen slot; the darkest light mixes the colours.
        for(int light=2;light<16;++light){
            Canvas dim=source;for(auto& v:dim)v=fade::shade(v,light);
            const fade::Restore restore(light);
            for(auto& v:dim)v=restore(v);
            for(int n=0;n<2;++n){
                const auto full=slots::find_sign(source.data(),n,bare.drop[n]);
                CHECK(full.found==bool(where>>n&1) && slots::card_drop(dim.data(),n,n==selected,light)==bare.drop[n]);
                const auto dark_sign=slots::find_sign(dim.data(),n,bare.drop[n],light);
                CHECK(dark_sign.found==full.found && dark_sign.part==full.part);
            }
        }
        // A question covers the middle of the page, in some languages nearly all of it: slot and cards stay.
        for(int left:{82,20}){
            auto memory=load_page(with);
            Seen s;see(s,memory,source);
            Canvas asked=source,c;viewer_clan::Layout hits;
            for(int y=66;y<118;++y)for(int x=left;x<256-left;++x)asked[y*256+x]=0x963c2c;
            memory.open({window_of(left,66,256-2*left,52,true,windows::phase_question)});
            see(s,memory,asked);
            CHECK(slots::active(s) && s.stage==slots::Stage::confirm && s.selected==selected);
            slots::compose(s,nullptr,asked.data(),c,nullptr,{},hits);
            CHECK(std::equal(c.begin(),c.begin()+140*width,b.begin()));
        }
        // "The Slot 2 data is corrupted. ...": three lines and no answers, as high as a question. A question's answers
        // have a dot and a square in front.
        for(int box_w:{160,240}){
            constexpr int stride=342;
            auto memory=load_page(with);
            Seen s;Canvas asked=source,c;viewer_clan::Layout hits;std::vector<uint32_t> wide(stride*192,0x558e86);
            see(s,memory,source,&wide);
            const int bx=(stride-box_w)/2;
            const auto put=[&](int x,int y,int columns,int rows,uint32_t v){
                for(int j=y;j<y+rows;++j)for(int i=x;i<x+columns;++i){
                    wide[j*stride+i]=v;
                    if(i>=43 && i<299)asked[j*256+i-43]=v;
                }
            };
            put(bx,66,box_w,52,0x963c2c);
            for(int n=0;n<3;++n)for(int i=0;i<box_w-20;i+=6)put(bx+4+i,70+16*n,3,9,0xdfd7cf);
            memory.open({window_of(bx-43,66,box_w,52,false,2)});
            see(s,memory,asked,&wide);
            CHECK(slots::active(s) && s.stage==slots::Stage::message && s.wide_message && s.dialog.h==52 && s.dialog.w==box_w);
            slots::compose(s,nullptr,asked.data(),c,nullptr,{},hits,wide.data(),stride);
            CHECK(std::equal(c.begin(),c.begin()+136*width,b.begin())); // the cards stay
            const int dx=(width+1-box_w)/2;
            for(int n=0;n<3;++n)for(int i=0;i<box_w-20;i+=6)for(int j=0;j<9;++j)for(int k=0;k<3;++k)
                CHECK(c[(137+4+16*n+j)*width+dx+4+i+k]==0xdfd7cf); // every letter of the three lines, unbroken
        }
        // A message that closes: its empty box shrinks to the middle. The page keeps both cards, its rail is empty.
        {
            auto memory=load_page(with);
            Seen s;see(s,memory,source);
            for(int step=1;step<5;++step){
                Canvas closing=source,c;viewer_clan::Layout hits;
                for(int y=66+6*step;y<118-6*step;++y)for(int x=50+18*step;x<206-18*step;++x)closing[y*256+x]=0x963c2c;
                auto window=window_of(50,66,156,52,false,2);
                window.size-=step*768;
                memory.open({window});
                see(s,memory,closing);
                CHECK(slots::active(s) && s.stage==slots::Stage::message && s.selected==selected);
                slots::compose(s,nullptr,closing.data(),c,nullptr,{},hits);
                CHECK(std::equal(c.begin(),c.begin()+140*width,b.begin()));
                for(int y=149;y<164;++y)for(int x=20;x<364;++x)CHECK(c[y*width+x]==c[149*width+20]);
            }
            memory.open({});
            see(s,memory,source);CHECK(slots::active(s) && s.stage==slots::Stage::pick);
        }
        // After the credits, B asks "If you return to the title screen without saving, Game Complete data will be lost."
        // The lines and answers of the game's text in columns: English, French, Spanish. Every column of them is shown.
        struct Asked { int line[3],answer[2],lines; };
        for(const Asked& q:{Asked{{211,136,0},{95,112},2},Asked{{215,197,0},{126,146},2},Asked{{199,202,120},{139,62},3}}){
            auto memory=load_page(with);
            Seen s;Canvas asked=source,c;viewer_clan::Layout hits;
            see(s,memory,source);
            const int box_w=std::max({q.line[0],q.line[1],q.line[2]})+12,box_h=36+16*q.lines,bx=(256-box_w)/2;
            const auto put=[&](int x,int y,int columns,int rows,uint32_t v){for(int j=y;j<y+rows;++j)for(int i=x;i<x+columns;++i)asked[j*256+i]=v;};
            put(bx,66,box_w,box_h,0x963c2c);
            // Each text in its own colour, so that it can be counted.
            const auto tone=[](int n){return 0xd0d000u+uint32_t(n);};
            int row=71,total[5]{};
            for(int n=0;n<q.lines;++n,row+=16){put(bx+7,row,q.line[n],11,tone(n));total[n]=q.line[n];}
            for(int n=0;n<2;++n,row+=16){
                put(bx+6,row+2,6,6,n?0xff9e34:0x4d1c1c);put(bx+19,row,q.answer[n],11,tone(3+n));total[3+n]=q.answer[n];
            }
            memory.open({window_of(bx,66,box_w,box_h,true,windows::phase_question)});
            see(s,memory,asked);
            CHECK(slots::active(s) && s.stage==slots::Stage::confirm && s.dialog.h==box_h && s.selected==selected);
            slots::compose(s,nullptr,asked.data(),c,nullptr,{},hits);
            CHECK(std::equal(c.begin(),c.begin()+136*width,b.begin()));
            int count[5]{};
            for(int y=138;y<190;++y)for(int x=16;x<368;++x)for(int n=0;n<5;++n)if(c[y*width+x]==tone(n)){
                ++count[n];CHECK(n<3?y<170:y>170 && x<331); // the answers below the line, clear of the B button
            }
            for(int n=0;n<5;++n)CHECK(count[n]==11*total[n]);
        }
        ++looks;
    }
    std::printf("slot sign: %d looks\n",looks);
}
