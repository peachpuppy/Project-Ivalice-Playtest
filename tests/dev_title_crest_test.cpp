// Title crest recognition (runtime/dev_title_crest.hpp). Check-pixel values are
// the six samples measured on the native lower screen of 961-74, Wood Village
// test save, frames 1250-1460 (title shimmer) — see the ws6 dev log entry.
#include "dev_title_crest.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#define CHECK(x) do{if(!(x)){std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#x);std::exit(1);}}while(0)

static const std::array<uint32_t,6> signature={0x7daa7d,0x61b282,0x55967d,0x145565,0x0c556d,0x6da686};

static int level(std::array<uint32_t,6> s){
    std::vector<uint32_t> lower(256*192,0x203040);
    for(size_t i=0;i<s.size();++i)lower[static_cast<size_t>(title_crest::sample[i])]=s[i];
    return title_crest::level(lower.data(),signature);
}


// ---- v3 widescreen title (2026-11-29): synthetic screens only ----
static std::vector<uint8_t> v3_file(int w,int h,int tx,int ty,int ts,uint32_t fill){
    std::vector<uint8_t> f(4+9*4+6*4+static_cast<size_t>(w)*h*4,0);
    std::memcpy(f.data(),"IVT3",4);
    const int32_t v[9]={3,w,h,tx,ty,ts,10*256,5*256,256};
    std::memcpy(f.data()+4,v,sizeof(v));
    std::memcpy(f.data()+4+9*4,signature.data(),6*4);
    for(size_t i=0;i<static_cast<size_t>(w)*h;++i)std::memcpy(f.data()+4+9*4+6*4+i*4,&fill,4);
    return f;
}
static void check_v3(){
    const uint32_t teal=0x145d6d,cyan=0x65ffff,orange_fill=0xff5d24,bar=0xe7ff9e,spark=0xffdf7d,copy_letter=0x388292,art_color=0x103040;
    TitleCrest crest;
    CHECK(crest.load_bytes(v3_file(600,420,20,30,2,art_color)));
    CHECK(crest.wide.valid() && crest.loaded() && crest.signature==signature);
    // malformed files leave the ordinary title
    auto bad=v3_file(600,420,20,30,2,art_color);bad.pop_back();CHECK(!TitleCrest{}.load_bytes(bad));
    auto off=v3_file(600,420,400,30,2,art_color);CHECK(!TitleCrest{}.load_bytes(off));   // text block outside the art
    auto far=v3_file(600,420,0x7fffffff,30,2,art_color);CHECK(!TitleCrest{}.load_bytes(far)); // so far that the sum is negative
    // legacy art still loads
    CHECK(TitleCrest{}.load_bytes(std::vector<uint8_t>((6+1024*576)*4,0)));
    std::vector<uint32_t> upper(256*192,teal),lower(256*192,teal);
    auto put=[&](int x0,int x1,int y0,int y1,uint32_t c){for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x)lower[static_cast<size_t>(y*256+x)]=c;};
    put(108,150,101,109,cyan);          // New Game (not selected)
    put(108,131,116,125,orange_fill);   // Load (selected)
    put(131,173,116,125,bar);           // the game's long selection bar
    put(80,104,117,124,0x8b4513);       // sword
    put(40,44,30,34,spark);             // shimmer mote over the logo area
    put(60,200,183,190,copy_letter);    // copyright letters
    put(255,256,0,192,0x000000);        // column 255: black in the widescreen modes
    TitleWide& t=crest.wide;
    t.compose(upper.data(),lower.data(),256);
    CHECK(t.selected==1 && t.label_first==108 && t.label_last==131);
    auto is_text=[&](int x,int y){return t.text[static_cast<size_t>(y*256+x)]!=0;};
    CHECK(is_text(110,104) && is_text(110,120) && is_text(90,120) && is_text(100,186));
    CHECK(!is_text(150,120) && !is_text(41,31) && !is_text(5,5) && !is_text(255,50));
    // lettering is the game's own pixel at text scale; the bar is gone (art + glow, never the bar colour)
    auto px=[&](int dsx,int dsy){return t.frame[static_cast<size_t>(30+dsy*2)*600+20+dsx*2];};
    CHECK(px(110,104)==cyan && px(110,120)==orange_fill);
    CHECK(px(160,120)!=bar && px(5,5)==art_color);
    // glow: full behind the label and just past it, fades within 8 DS px after the core, nothing at the old bar's end
    CHECK(t.glow_alpha(120.f,120.f)>0.85f && t.glow_alpha(135.f,120.f)>0.85f);
    CHECK(t.glow_alpha(143.f,120.f)<0.5f && t.glow_alpha(160.f,120.f)==0.f && t.glow_alpha(172.f,120.f)==0.f);
    CHECK(t.glow_alpha(120.f,104.f)<0.35f); // the next row up only sees the faint halo
    // the shimmer: brighter paper later = light added on the crest (crest maps 1:1 at (10,5))
    upper[50*256+50]=0x5daea0;upper[50*256+51]=0x5daea0;
    for(int i=0;i<3;++i)t.compose(upper.data(),lower.data(),256);
    CHECK(title_crest::channel(t.frame[55u*600+60],1)>title_crest::channel(art_color,1));
    // selection moves to New Game: the glow follows the row and the new label width
    put(108,150,101,109,orange_fill);put(108,131,116,125,cyan);put(131,173,116,125,teal);
    t.compose(upper.data(),lower.data(),256);
    CHECK(t.selected==0 && t.label_first==108 && t.label_last==150);
    // taps map back to the game's lower screen
    int x=0,y=0;CHECK(t.to_ds(20+110*2,30+104*2,x,y) && x==110 && y==104);
    CHECK(!t.to_ds(5,5,x,y));
    // fading: a half-faded frame keeps the same classes
    std::vector<uint32_t> half(lower);for(auto& c:half)c=title_crest::dim(c,128);
    std::vector<uint8_t> before=t.text;t.compose(upper.data(),half.data(),128);
    CHECK(t.text==before && t.selected==0);
    std::puts("dev_title_crest: v3 layers, selection glow, shimmer light, taps, fades PASS");
}

int main(){
    check_v3();
    CHECK(level(signature)==256);
    // The shimmer frames that used to drop the crest (exact match failed).
    CHECK(level({0x7daa7d,0x65be86,0x55967d,0x145565,0x0c556d,0x6da686})>=240); // 1340
    CHECK(level({0x7daa7d,0x8edb96,0x55967d,0x145565,0x0c556d,0x6da686})>=240); // 1370
    CHECK(level({0x7daa7d,0x65cb8a,0x55967d,0x145565,0x0c556d,0x6dbe8a})>=240); // 1400
    CHECK(level({0x79a679,0x65cb8a,0x599e82,0x145565,0x0c556d,0x69a682})>=240); // 1420
    CHECK(level({0x79a679,0x61be86,0x519279,0x145565,0x0c556d,0x69a282})>=240); // 1440
    // 961-90 log: shimmer peak (one pixel ~73 off) keeps the crest.
    CHECK(level({0x7daa7d,0xaaefa2,0x55967d,0x145565,0x0c556d,0x6da686})>=240); // 1040
    CHECK(level({0x7daa7d,0xaef3a6,0x55967d,0x145565,0x0c556d,0x6da686})>=240); // 1043
    // Save list fading in from black is not a dim title.
    CHECK(level({0x040404,0x100804,0x0c0804,0x080404,0x080c08,0x040808})==0);  // 2032
    CHECK(level({0x04080c,0x1c100c,0x180c08,0x100808,0x101814,0x0c1410})==0);  // 2034
    CHECK(level({0x081010,0x2c1c10,0x24140c,0x180c08,0x18241c,0x101c18})==0);  // 2037
    // Half faded to black: recognised at about half brightness.
    std::array<uint32_t,6> half{};
    for(size_t i=0;i<6;++i)half[i]=title_crest::dim(signature[i],128);
    const int h=level(half);
    CHECK(h>=120 && h<=136);
    // Black screen and an unrelated screen (save list paper / text colours) are not the title.
    CHECK(level({0,0,0,0,0,0})==0);
    CHECK(level({0xd8784f,0xe89060,0xffffff,0x904020,0xd8784f,0xe89060})==0);
    // Two check pixels clearly wrong: not the title.
    CHECK(level({0xffffff,0x000000,0x55967d,0x145565,0x0c556d,0x6da686})==0);
    // Paper is recognised before and during the fade.
    const uint32_t paper=0x5a9a6a; // green-dominant menu paper
    CHECK(title_crest::paper(paper,256));
    CHECK(title_crest::paper(title_crest::dim(paper,128),128));
    CHECK(!title_crest::paper(0xffffff,256));
    std::puts("dev_title_crest: shimmer, fades, other screens PASS");
    return 0;
}
