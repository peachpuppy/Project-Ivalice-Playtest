// Widescreen placement card (runtime/dev_window_roster.hpp) and its reader of the DS upper screen
// (runtime/dev_window_strip.hpp). Authored pictures only: plain blocks stand for figures and letters.
#include "dev_window_roster.hpp"
#include "dev_window_hud.hpp"
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do{if(!(x)){std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#x);std::exit(1);}}while(0)
using namespace viewer_roster;
using viewer_strip::Bits;

using Screen=std::vector<uint32_t>;
static void box(Screen& s,int x,int y,int w,int h,uint32_t c){
    for(int j=y;j<y+h;++j)for(int i=x;i<x+w;++i)if(i>=0 && i<256 && j>=0 && j<192)s[static_cast<size_t>(j*256+i)]=c;
}
// Checked cells in two colours, so a doubled figure is recognised by its 2 x 2 blocks and not by flat areas.
static void figure(Screen& s,int middle,int bottom,int w,int h,int scale8,uint32_t a,uint32_t b){
    const int W=w*scale8/8,H=h*scale8/8;
    for(int j=0;j<H;++j)for(int i=0;i<W;++i){
        const int cx=i*8/scale8,cy=j*8/scale8;
        const uint32_t c=(cx*7+cy*3)%5<2?a:((cx+cy)&1?b:a^0x000101);
        box(s,middle-W/2+i,bottom-H+1+j,1,1,c);
    }
}
constexpr uint32_t ink=0x712010,law_ink=0x8a0800;
struct Scene {
    int objective=60,law=40;          // text widths
    int objective_h=12,law_h=12;
    bool badges=true,tab=true,affinity=false;
    int shift=0,ring_scale=16;        // strip offset (DS px); 16 = doubled, 8 = small
    int marks_right=6;
    uint32_t ring=0x3040c0;
    int from=0,wide=0;                // the end figures: first column left of the slot, columns (0: the usual ones)
};
static void words(Screen& s,int x,int y,int w,int h,uint32_t c){for(int i=0;i<w;i+=6)box(s,x+i,y,std::min(5,w-i),h,c);}
static Screen page(const Scene& p){
    Screen s(256*192,viewer_strip::k_cream);
    for(int y=92;y<192;++y)for(int x=0;x<256;++x)box(s,x,y,1,1,viewer_strip::ground(x,y).rgb);
    box(s,0,0,256,16,c_bar);box(s,0,16,256,2,c_bar_edge);
    words(s,32,15-p.objective_h,p.objective,p.objective_h,ink);
    if(p.law){
        box(s,14,24,242,16,c_paper);box(s,14,40,242,2,c_rule);
        words(s,25,19,56,6,viewer_strip::k_label);
        box(s,20,26,14,14,c_mark);
        words(s,40,39-p.law_h,p.law,p.law_h,law_ink);
    }
    box(s,20,40,1,1,0x928241);
    const int slot[7]={17,47,77,128,179,209,239};
    if(p.affinity){
        box(s,8,68,240,31,usual_box.fill);box(s,8,98,240,1,usual_box.line);box(s,8,99,240,1,usual_box.shade);
        words(s,33,72,25,8,0x7a3010);box(s,61,71,8,11,0xe04020);   // Weak: fire
        words(s,12,86,46,8,0x7a3010);                              // Half Damage: nothing
        words(s,137,86,31,8,0x7a3010);box(s,171,84,8,12,0x8020f0); // Absorb: one
    }
    if(p.tab){
        box(s,130,97,110,1,0x102051);box(s,129,98,112,21,0x102051);box(s,130,98,110,21,0x79cbd3);
        box(s,130,119,110,1,0x102051);box(s,130,120,110,1,0x184182);
        words(s,136,99,24,6,0x182028);words(s,168,107,36,10,0x182038);
    }
    for(int i=0;i<7;++i)if(i!=3)figure(s,slot[i]+p.shift,180,16+i,28+i%3,8,0xc04040u+static_cast<uint32_t>(i)*0x1010,0x40a0c0);
    if(p.wide)for(int i:{0,2,4,6}){ // ink in the first and the last column
        const int x=slot[i]+p.shift-p.from;const uint32_t c=0xe000e0u+static_cast<uint32_t>(i);
        for(int y=140;y<169;++y)for(int k=-14;k<15;++k)if(slot[i]+k<256)s[static_cast<size_t>(y*256+slot[i]+k)]=viewer_strip::ground(slot[i]+k,y).rgb;
        box(s,x,150,p.wide,17,c);box(s,x+p.wide/2-4,167,8,14,c);
    }
    figure(s,128+p.shift,p.ring_scale>8?173:180,20,28,p.ring_scale,p.ring,0xd0d0f0);
    if(p.badges)for(int x:{96,144}){
        box(s,x,169,16,12,0x101008);box(s,x+1,170,13,8,0xfbfbeb);box(s,x+6,171,2,5,0x101008);
    }
    words(s,121,177,12,6,viewer_strip::k_number);
    box(s,125,184,8,8,0x2059c3);box(s,126,185,6,7,0x00e3fb);
    for(int i=0;i<p.marks_right;++i)box(s,133+8*i,i<4?186:189,7,6,0x2059c3);
    return s;
}
static uint32_t px(const Canvas& c,int x,int y){return c.px[static_cast<size_t>(y*grid_w+x)];}
static int drawn_rows(const Canvas& c){int last=-1;for(int y=0;y<grid_h;++y)for(int x=0;x<box_x-2;++x)if(px(c,x,y)!=clear)last=y;return last+1;}
static int seen(const Canvas& c,uint32_t rgb){int n=0;for(uint32_t v:c.px)n+=v==rgb;return n;}
static Card opened(const Screen& s){Card c;for(unsigned i=0;i<slide_frames+2;++i)c.update(s.data(),true);return c;}

int main(){
    {   // The reader: header parts, badges, number, marks, tab and seven figures, the ring's at its small size.
        const Screen s=page({});
        const auto h=viewer_strip::read_header(s.data());
        CHECK(h.ok && h.objective.w==59 && h.objective.h==12 && h.law.w==40 && h.label.h==6 && !h.mark.empty());
        const auto t=viewer_strip::read_strip(s.data());
        CHECK(t.ok && t.left && t.right && t.tab.shown && t.tab.fill==0x79cbd3u && !t.tab.level.empty() && t.tab.job.w==35);
        CHECK(!t.number.empty() && t.number.y==177 && t.marks.h==8 && t.units.size()==7);
        CHECK(t.units[3].big && t.units[3].px.w==20 && t.units[3].px.h==28);
        for(size_t i=0;i<7;++i)CHECK(i==3 || (!t.units[i].big && t.units[i].px.w==16+static_cast<int>(i)));
        Screen other(256*192,0x204060);
        CHECK(!viewer_strip::read_header(other.data()).ok && !viewer_strip::read_strip(other.data()).ok);
        CHECK(!viewer_strip::read_strip(nullptr).ok);
    }
    {   // Two layers doubled on different pixel grids both come out exact at half size.
        Bits b;b.w=b.h=21;b.px.assign(441,0);
        for(int y=0;y<20;++y)for(int x=0;x<20;++x)b.px[static_cast<size_t>(y*21+x)]=0xff000000u|static_cast<uint32_t>(1+(x/2)*13+(y/2)*7);
        for(int y=5;y<21;++y)for(int x=5;x<21;++x)b.px[static_cast<size_t>(y*21+x)]=0xff000000u|static_cast<uint32_t>(0x900000+((x-5)/2)*13+((y-5)/2)*7);
        const Bits h=viewer_strip::halve(b);
        CHECK(h.w==10 && h.h==10);
        CHECK(h.get(0,0)==(0xff000000u|1) && h.get(1,1)==(0xff000000u|(1+13+7)) && h.get(4,4)==(0xff000000u|(0x900000+2*13+2*7)) && h.get(9,3)==(0xff000000u|(0x900000+7*13+7)));
    }
    {   // Size: above the game's question boxes (row 73), between the badge (75) and the Judge button (323).
        Scene p;const Card one=opened(page(p));Card c=one;const Canvas& k=c.draw();
        CHECK(c.slide==slide_frames && drawn_rows(k)==card_h && card_h<=73);
        for(int y=0;y<grid_h;++y)for(int x=0;x<grid_w;++x)if(x<78 || x>=322)CHECK(px(k,x,y)==clear);
        // Nothing of FORBIDDEN (or its outline) touches the top edge: two free rows.
        for(int x=in_x;x<in_x+in_w;++x)for(int y=0;y<2;++y)CHECK(px(k,x,y)==c_bar || px(k,x,y)==c_paper);
        CHECK(seen(k,viewer_strip::k_label)==6*47 && seen(k,viewer_strip::k_number)==6*10);
        CHECK(!header_look(c.header).rows);
        // The longest objective with the longest law: two rows, every letter there, the same card size.
        p.objective=208;p.law=161;Card l=opened(page(p));const Canvas& m=l.draw();
        CHECK(header_look(l.header).rows && drawn_rows(m)==card_h);
        int objective=0,law=0;
        for(uint32_t v:page(p)){objective+=v==ink;law+=v==law_ink;}
        CHECK(seen(m,ink)==objective && seen(m,law_ink)==law && seen(m,viewer_strip::k_label)==6*47);
        // The badges stand free of the unit (26 columns), the widest job name (67) keeps its tab clear of the figures.
        CHECK(2*badge_gap>=26 && ring_x+badge_gap<=tab_x && tab_x+std::max(tab_w,67+4)<=card_slot[5]-13 && card_slot[3]+11<=ring_x-badge_gap-16);
        // Tall accents on both rows still fit.
        p.objective_h=14;p.law_h=13;Card a=opened(page(p));const Canvas& q=a.draw();
        objective=law=0;for(uint32_t v:page(p)){objective+=v==ink;law+=v==law_ink;}
        CHECK(seen(q,ink)==objective && seen(q,law_ink)==law && drawn_rows(q)==card_h);
        // A battle without a law: the bar alone.
        p=Scene{};p.law=0;Card n=opened(page(p));CHECK(seen(n.draw(),c_paper)==0);
    }
    {   // The figures at both ends and beside the badge and the name stand whole, first and last column included, with a
        // column of the card's ground at its edges: the widest recorded (13 left, 10 right) and one wider than that.
        for(const auto& [from,wide]:{std::pair<int,int>{13,24},{13,27},{14,26}}){
            Scene p;p.from=from;p.wide=wide;const Screen s=page(p);Card c=opened(s);const Canvas& k=c.draw();
            CHECK(!c.moving && c.strip.units.size()==7);
            for(int i:{0,2,4,6}){
                const uint32_t v=0xe000e0u+static_cast<uint32_t>(i);int on_ds=0,here=0,x0=999,x1=-1;
                for(uint32_t q:s)on_ds+=q==v;
                for(int y=0;y<grid_h;++y)for(int x=0;x<grid_w;++x)if(px(k,x,y)==v){++here;x0=std::min(x0,x-in_x);x1=std::max(x1,x-in_x);}
                if(i==6 || (i==0 && wide==24))CHECK(here==on_ds && x1-x0+1==wide); // (a wider first one goes behind its neighbour)
                CHECK(x0>=1 && x1<=in_w-2 && (i!=2 || x1<ring_x-badge_gap-viewer_strip::badge_w) && (i!=4 || x0>=tab_x+tab_w));
            }
        }
    }
    {   // The L / R badges and the tab are there exactly when the DS shows them.
        Scene p;Card c=opened(page(p));const int with=seen(c.draw(),0xfbfbeb);CHECK(with>150);
        p.badges=false;c.update(page(p).data(),true);CHECK(seen(c.draw(),0xfbfbeb)==0);
        CHECK(seen(c.draw(),0x79cbd3)>500);
        p.tab=false;c.update(page(p).data(),true);CHECK(seen(c.draw(),0x79cbd3)==0);
    }
    {   // The ring's unit grows on the DS and stays small here; its size on the card never changes.
        Scene p;p.tab=false;p.badges=false;p.ring_scale=8;Card c=opened(page(p));c.draw();
        auto ring=[&](){for(const auto& u:c.strip.units)if(std::abs(u.center-256)<=28)return u.px.h;return -1;};
        CHECK(ring()==28);
        for(int scale:{10,12,14,16,16,16}){p.ring_scale=scale;c.update(page(p).data(),true);CHECK(ring()==28 && c.strip.units.size()==7);}
        // A new pose is taken over only once the doubled figure has stood for a frame (its last growing frame
        // can look doubled already).
        p.ring_scale=14;c.update(page(p).data(),true);p.ring_scale=16;p.ring=0x20a020;
        auto is=[&](uint32_t v){for(const auto& u:c.strip.units)if(std::abs(u.center-256)<=28)for(uint32_t q:u.px.px)if((q&0xffffff)==v)return true;return false;};
        c.update(page(p).data(),true);CHECK(is(0x3040c0) && !is(0x20a020));
        c.update(page(p).data(),true);CHECK(is(0x20a020) && !is(0x3040c0));
        p.ring=0x3040c0;
        // Seen for the first time half grown: not drawn, never a stretched figure.
        p.ring_scale=13;Card d=opened(page(p));for(const auto& u:d.strip.units)CHECK(u.px.h<=30);
    }
    {   // A scrolling strip scrolls in proportion, without a figure lost or a jump past its neighbour's place.
        Scene p;p.ring_scale=8;p.badges=false;p.tab=false;Card c=opened(page(p));c.draw();
        for(int s=2;s<=10;s+=2){p.shift=-s;c.update(page(p).data(),true);CHECK(c.strip.units.size()==7);
            for(size_t i=1;i<7;++i)CHECK(c.strip.units[i].center>c.strip.units[i-1].center);}
        for(int x=-26;x<540;++x)CHECK(slot_x(x+1)>=slot_x(x) && slot_x(x+1)-slot_x(x)<=2);
        for(size_t i=1;i+1<ds_slot.size();++i)CHECK(slot_x(2*ds_slot[i])==2*card_slot[i] && settled_slot(2*ds_slot[i])==static_cast<int>(i));
    }
    {   // Browsing (measured, final battle 10480-10485): the row runs a place in five frames and the unit that leaves the
        // ring runs faster, past the middle between two places and into its neighbour. Every unit the DS shows stands on
        // the card once in every frame, and no figure of one unit stands in the place of another.
        struct At {int unit,middle,scale8;};
        const auto colour=[](int u){return 0x209000u+static_cast<uint32_t>(u)*0x180009u;};
        const auto row=[&](const std::vector<At>& all){
            Scene p;p.badges=false;p.tab=false;Screen s=page(p);
            for(int y=100;y<177;++y)for(int x=0;x<256;++x)box(s,x,y,1,1,viewer_strip::ground(x,y).rgb);
            for(int y=177;y<182;++y)for(int x=0;x<256;++x)if(x<120 || x>134)box(s,x,y,1,1,viewer_strip::ground(x,y).rgb);
            for(const At& a:all)figure(s,a.middle,a.scale8>8?173:180,16+a.unit%3*3,26+a.unit%4,a.scale8,colour(a.unit),colour(a.unit)+0x40);
            return s;
        };
        const std::vector<std::vector<At>> frames{
            {{0,17,8},{1,47,8},{2,77,8},{3,128,16},{4,179,8},{5,209,8},{6,239,8}},
            {{0,23,8},{1,53,8},{2,94,8},{3,148,14},{4,186,8},{5,216,8}},
            {{0,29,8},{1,59,8},{2,115,8},{3,170,11},{4,192,8},{5,222,8}},
            {{0,35,8},{1,65,8},{2,126,8},{3,179,8},{4,197,8},{5,228,8}},
            {{0,41,8},{1,71,8},{2,126,8},{3,179,8},{4,203,8},{5,234,8}},
            {{0,47,8},{1,77,8},{2,128,16},{3,179,8},{4,209,8},{5,239,8}},
            {{0,73,8},{1,110,8},{2,176,8},{3,205,8},{4,235,8}}, // almost a whole place in one frame
        };
        Card c=opened(row(frames[0]));
        for(const auto& f:frames){
            c.update(row(f).data(),true);
            for(const At& a:f){
                int here=0;for(const auto& u:c.strip.units){int n=0;for(uint32_t v:u.px.px)n+=(v&0xffffff)==colour(a.unit);here+=n>40;}
                CHECK(here==1);
            }
            CHECK(c.strip.units.size()==f.size());
        }
    }
    {   // The unit that leaves the ring for the left (measured, 9544-9551) runs into its neighbour and stops beside it: from
        // left to right the card's figures are the DS's in every picture, and the leaving one is on its way at once.
        struct At {int unit,middle,scale8;};
        const auto colour=[](int u){return 0x209000u+static_cast<uint32_t>(u)*0x180009u;};
        const auto row=[&](const std::vector<At>& all){
            Scene p;p.badges=false;p.tab=false;Screen s=page(p);
            for(int y=100;y<182;++y)for(int x=0;x<256;++x)if(y<177 || x<120 || x>134)box(s,x,y,1,1,viewer_strip::ground(x,y).rgb);
            for(const At& a:all)figure(s,a.middle,a.scale8>8?173:180,16+a.unit%3*3,26+a.unit%4,a.scale8,colour(a.unit),colour(a.unit)+0x40);
            return s;
        };
        const std::vector<std::vector<At>> frames{
            {{2,17,8},{3,48,8},{4,78,8},{5,130,14},{6,180,8},{7,208,8}},
            {{2,14,8},{3,45,8},{4,75,8},{5,117,14},{6,170,8},{7,205,8}},
            {{3,42,8},{4,72,8},{5,107,14},{6,160,8},{7,202,8}},
            {{3,39,8},{4,69,8},{5,98,13},{6,150,8},{7,199,8}},
            {{3,36,8},{4,66,8},{5,90,12},{6,140,8},{7,196,8}},
            {{3,33,8},{4,63,8},{5,81,10},{6,130,8},{7,193,8}},
            {{3,30,8},{4,60,8},{5,78,8},{6,129,8},{7,190,8}},
            {{3,27,8},{4,57,8},{5,77,8},{6,128,8},{7,187,8}},
        };
        const std::vector<At> small{{2,17,8},{3,48,8},{4,78,8},{5,128,8},{6,180,8},{7,208,8}};
        Card c=opened(row(small));c.update(row(small).data(),true);
        for(const auto& f:frames){
            c.update(row(f).data(),true);c.draw();
            int last=-1,n=0;
            for(const auto& u:c.strip.units){
                int who=-1;for(const At& a:f){int k=0;for(uint32_t v:u.px.px)k+=(v&0xffffff)==colour(a.unit);if(k>40)who=a.unit;}
                if(who<0)continue;
                CHECK(who>last);last=who;++n;
                for(const At& a:f)if(a.unit==who && a.unit==5)CHECK(std::abs(u.center/2-a.middle)<=12);
            }
            CHECK(n==static_cast<int>(f.size()));
        }
    }
    {   // One that comes into the ring from the right passes behind the name until it stands in the ring: the name's panel is
        // whole in every picture (9805, 9903: for one picture the figure stood over it).
        Scene p;p.ring_scale=8;Card c=opened(page(p));const int whole=seen(c.draw(),0x79cbd3);CHECK(whole>500);
        for(int s=3;s<=51;s+=3){p.shift=-s;c.update(page(p).data(),true);CHECK(seen(c.draw(),0x79cbd3)==whole);}
        for(int s=48;s>=0;s-=3){p.shift=-s;c.update(page(p).data(),true);CHECK(seen(c.draw(),0x79cbd3)==whole);}
    }
    {   // The row slides in from the right (measured, final battle 9715-9744, 10 columns a frame): a figure is first seen cut
        // by the screen's edge, then partly over the one behind it. It is whole on the card as soon as it is on the DS, on
        // its way too. (The first picture used to stay until the row rested.) The same for one that comes in at the left.
        struct At {int middle,w,h;uint32_t main,line;};
        const auto row=[&](const std::vector<At>& all){
            Scene p;p.badges=false;p.tab=false;Screen s=page(p);
            for(int y=100;y<182;++y)for(int x=0;x<256;++x)if(y<177 || x<120 || x>134)box(s,x,y,1,1,viewer_strip::ground(x,y).rgb);
            for(const At& a:all)if(a.middle-a.w/2<256 && a.middle+a.w/2>=0)figure(s,a.middle,180,a.w,a.h,8,a.main,a.line);
            return s;
        };
        const auto width_near=[](const Card& c,int middle){int best=99,w=0;
            for(const auto& u:c.strip.units)if(std::abs(u.center-2*middle)<2*best){best=std::abs(u.center-2*middle)/2;w=u.px.w;}
            return best<=8?w:0;};
        for(const int from:{1,-1}){
            const At one{0,22,29,0x2090c0,0x205080},two{0,20,31,0xc09020,0x805020};
            const auto at=[&](int step,int behind){return from>0?258+behind-10*step:-2-behind+10*step;};
            Card c;int seen=0;
            for(int step=0;step<12;++step){
                At a=one,b=two;a.middle=at(step,0);b.middle=at(step,14+std::min(step,8)*2);
                At rest{from>0?17:239,16,27,0x40a040,0x206020};
                c.update(row({b,a,rest}).data(),true);
                const bool clear_of_b=std::abs(a.middle-b.middle)>22;
                if(step>=3 && clear_of_b){CHECK(width_near(c,a.middle)==viewer_strip::read_strip(row({a,rest}).data()).units[from>0?1:0].px.w);++seen;}
            }
            CHECK(seen>=5);
        }
    }
    {   // Position marks: every column of the DS row has a place, the far ones give up only an empty column.
        CHECK(mark_x(125)==in_w/2-3 && mark_x(132)==in_w/2+4);
        int lost=0;for(int x=9;x<249;++x){const int to=mark_x(x);if(to<0)++lost;else CHECK(to<in_w);}
        CHECK(lost==14);
        CHECK(mark_x(255)==in_w-1 && mark_x(1)==0);   // it runs out at the card's inner edges, as at the DS screen's
        CHECK(mark_x(0)>=-1 && mark_x(255)<in_w+4);
    }
    {   // The Weak / Absorb box stands under the Judge button, only with the lines that name something.
        Scene p;p.affinity=true;Card c=opened(page(p));const Canvas& k=c.draw();
        CHECK(c.side==slide_frames && c.affinity.lines[1].icons.empty() && c.affinity.lines[2].icons.empty() && !c.affinity.lines[0].icons.empty() && !c.affinity.lines[3].icons.empty());
        CHECK(px(k,box_x,box_y+4)==usual_box.line && px(k,box_x+2,box_y+1)==usual_box.fill && px(k,box_x+30,box_y-1)==clear);
        CHECK(affinity_height(c.affinity)==5+14+14); // both beside their label
        CHECK(seen(k,0xe04020)==8*11 && seen(k,0x8020f0)==8*12 && c.strip.units.size()==7);
        // One icon stands beside the longest label, a group under it, eight elements in two rows; none is cut.
        for(int n:{1,2,6,8}){
            Affinity a;Bits& word=a.lines[1].label;word.w=47;word.h=8;word.px.assign(47*8,0xff7a3010u);
            Bits& b=a.lines[1].icons;b.w=9*n-1;b.h=11;b.px.assign(static_cast<size_t>(b.w*b.h),0u);
            for(int y=0;y<11;++y)for(int x=0;x<b.w;++x)if(x%9!=8)b.px[static_cast<size_t>(y*b.w+x)]=0xffe04020u;
            CHECK(affinity_height(a)==(n==1?19:n<=6?30:43));
            Canvas o;o.ox=box_x;o.oy=box_y;draw_affinity(o,a);
            CHECK(seen(o,0xe04020)==n*8*11 && seen(o,0x7a3010)==47*8);
            for(int y=0;y<grid_h;++y)CHECK(px(o,box_x,y)!=0xe04020 && px(o,grid_w-1,y)!=0xe04020);
        }
        p.affinity=false;for(unsigned i=1;i<=slide_frames;++i){c.update(page(p).data(),true);CHECK(c.side==slide_frames-i);}
    }
    {   // Opening and closing: one step a frame; an unknown picture never makes a half card.
        Scene p;const Screen s=page(p);Screen dark(256*192,0),other(256*192,0x204060);Card c;
        c.update(other.data(),true);CHECK(!c.visible());
        c.update(s.data(),false);CHECK(!c.visible());
        int last=0;for(unsigned i=1;i<=slide_frames;++i){c.update(s.data(),true);CHECK(c.slide==i);const int r=drawn_rows(c.draw());CHECK(r>=last);last=r;}
        CHECK(last==card_h);
        const int gold_was=seen(c.draw(),ink);
        c.update(other.data(),true);CHECK(c.slide==slide_frames-1 && c.strip.units.size()==7 && seen(c.draw(),ink)==gold_was); // the last whole picture leaves
        for(unsigned i=0;i<slide_frames;++i)c.update(s.data(),true,true);
        CHECK(!c.visible()); // the Judge card (J) takes its place
        c=opened(s);
        Screen half=s;for(uint32_t& v:half)v=(((v>>16)&255)/2)<<16|(((v>>8)&255)/2)<<8|((v&255)/2);
        c.update(half.data(),true);CHECK(c.slide==slide_frames && c.light>120 && c.light<136);
        // A card on its way out goes on leaving while the page darkens: no part of it waits for the black screen.
        for(unsigned i=1;i<slide_frames;++i){c.update(half.data(),false);CHECK(c.slide==slide_frames-i);}
        c.update(half.data(),false);CHECK(!c.visible());
        c=opened(s);c.update(half.data(),true);
        c.update(dark.data(),false);CHECK(!c.visible());
    }
    {   // The game's own state decides; without its memory the "Unit(s)" badge does.
        CHECK(placing(0x01020000u,false) && !placing(0x01060000u,true) && !placing(0x01000000u,true) && !placing(0x01020001u,true));
        CHECK(placing(0,true) && !placing(0,false) && !placing(0x55aa0000u,true));
    }
    {   // Nothing under the card takes a touch; beside it the field does.
        const Card c=opened(page({}));
        const auto r=c.cover(1920,1080);
        CHECK(r[0]==(viewer_layout::Rect{390,0,1220,365}) && r[1].w==0);
        const auto t=c.cover(1280,800);CHECK(t[0].y==40 && t[0].h==73*720/216);
        viewer_hud::Plan p;p.wide={0,0,1920,1080};p.base.main={240,0,1440,1080};viewer_hud::UiLayout ui;ui.extra=43;ui.valid=true;
        CHECK(viewer_hud::to_stacked(p,960,200,&ui).x>=0);
        p.panels=r;
        CHECK(viewer_hud::to_stacked(p,960,200,&ui).x<0 && viewer_hud::to_stacked(p,960,500,&ui).x>=0 && !viewer_hud::refused_point(p,960,200,&ui));
    }
    std::puts("dev_window_roster_test: ok");
}
