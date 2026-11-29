// Title crest recognition (runtime/dev_title_crest.hpp). Check-pixel values are
// the six samples measured on the native lower screen of 961-74, Wood Village
// test save, frames 1250-1460 (title shimmer) — see the ws6 dev log entry.
#include "dev_title_crest.hpp"
#include <cstdio>
#include <cstdlib>
#include <vector>
#define CHECK(x) do{if(!(x)){std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#x);std::exit(1);}}while(0)

static const std::array<uint32_t,6> signature={0x7daa7d,0x61b282,0x55967d,0x145565,0x0c556d,0x6da686};

static int level(std::array<uint32_t,6> s){
    std::vector<uint32_t> lower(256*192,0x203040);
    for(size_t i=0;i<s.size();++i)lower[static_cast<size_t>(title_crest::sample[i])]=s[i];
    return title_crest::level(lower.data(),signature);
}

int main(){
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
