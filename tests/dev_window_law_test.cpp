// Widescreen Judge panel (runtime/dev_window_law.hpp): asset file, RAM reads,
// text decoding (inline element icons, arrows) and drawing. Authored data only:
// the law names and the character list below are made up in the game's format.
#include "dev_window_law.hpp"
#include "dev_window_broken_law.hpp"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#define CHECK(x) do{if(!(x)){std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#x);std::exit(1);}}while(0)
using namespace viewer_law;

static std::vector<uint8_t> ram(0x400000,0);
static void w8(uint32_t a,uint8_t v){ram[a-0x02000000u]=v;}
static void w16(uint32_t a,uint16_t v){w8(a,v&255);w8(a+1,v>>8);}
static void w32(uint32_t a,uint32_t v){w16(a,v&0xffff);w16(a+2,v>>16);}
static std::string enc(const char* s){
    std::string o;
    for(;*s;++s){const char* p=std::strchr(viewer_shop::charset_head,*s);o+=static_cast<char>(p?p-viewer_shop::charset_head+1:0x73);}
    return o;
}
// Asset file: 72 Forbidden and 65 Privilege names (authored).
static std::vector<uint8_t> asset_file(){
    std::vector<std::string> f(72,enc("Unused")),p(65,enc("Unused"));
    f[10]=enc("Ranged Weapons");
    f[1]=std::string("\xCB\x11",2)+enc(" Fire");                 // inline fire icon
    p[1]=enc("Power")+"\x9b"+enc(" ")+"\x68";                   // Power, up arrow, space, digit 1
    std::vector<uint8_t> out={'I','V','W','A',1,0,2,0};
    for(auto pair:{std::make_pair("LAWF",&f),std::make_pair("LAWP",&p)}){
        std::vector<uint8_t> body={static_cast<uint8_t>(pair.second->size()),0};
        for(const std::string& s:*pair.second){body.push_back(static_cast<uint8_t>(s.size()));body.push_back(0);body.insert(body.end(),s.begin(),s.end());}
        out.insert(out.end(),pair.first,pair.first+4);
        const uint32_t n=static_cast<uint32_t>(body.size());
        for(int k=0;k<4;++k)out.push_back(static_cast<uint8_t>(n>>(8*k)));
        out.insert(out.end(),body.begin(),body.end());
    }
    return out;
}
// The game's character list (UTF-8): codes 1..53 = space, A-Z, a-z; 0x67.. digits,
// 0x73 '!', 0x9b up arrow; other codes a filler.
static void build_charset(uint32_t at){
    std::string s=viewer_shop::charset_head;
    for(int code=54;code<=0xa8;++code){
        if(code>=0x67 && code<=0x70)s+=static_cast<char>('0'+code-0x67);
        else if(code==0x73)s+='!';
        else if(code==0x9b)s+="\xE2\x86\x91"; // U+2191
        else s+='~';
    }
    for(size_t i=0;i<s.size();++i)w8(at+static_cast<uint32_t>(i),static_cast<uint8_t>(s[i]));
}
// Battle text group with entry 0 = the objective.
static void build_group(uint32_t g,const std::string& objective){
    const uint16_t count=3;w16(g,count);
    uint32_t off=2+10*count;
    for(int k=0;k<count;++k){
        const std::string s=k==0?objective:enc("Line");
        w32(g+2+10*k,static_cast<uint32_t>(s.size()+1));w32(g+6+10*k,off);w16(g+10+10*k,0);
        for(size_t i=0;i<s.size();++i)w8(g+off+static_cast<uint32_t>(i),static_cast<uint8_t>(s[i]));
        off+=static_cast<uint32_t>(s.size()+1);
    }
}

// Invented palette and indices. Old files, wrong section sizes and a subsequent reload must all be safe.
static void test_menu_wood() {
    Assets assets;
    const auto old = asset_file();
    CHECK(assets.parse(old.data(), old.size()));
    CHECK(!assets.menu_wood.data());
    auto file = old;
    ++file[6]; // section count
    constexpr unsigned palette_bytes = 512;
    constexpr unsigned area = 256 * 192;
    constexpr unsigned size = palette_bytes + area;
    file.insert(file.end(), {'W', 'O', 'O', 'D'});
    const auto length_at = file.size();
    for (int shift = 0; shift < 32; shift += 8) {
        file.push_back(static_cast<uint8_t>(size >> shift));
    }
    const auto first = file.size();
    file.resize(first + size);
    file[first + 2] = 31; // full red
    file[first + 4] = 0xbc; // mixed colour 0x2ebc, like the first parchment probe
    file[first + 5] = 0x2e;
    file[first + palette_bytes + 2] = 2;
    file[first + 511] = 4; // the lowest blue, expanded first to six bits (3), then to eight (12)
    file[first + palette_bytes] = 1;
    file.back() = 255;
    CHECK(assets.parse(file.data(), file.size()));
    const auto* wood = assets.menu_wood.data();
    CHECK(wood && wood[0] == 0xff0000 && wood[1] == 0 && wood[area - 1] == 12);
    CHECK(wood[2] == 0xe7ae5d);
    CHECK(assets.parse(old.data(), old.size()) && !assets.menu_wood.data());
    file[length_at] = 1;
    file.push_back(0);
    CHECK(assets.parse(file.data(), file.size()) && !assets.menu_wood.data());
}

int main(){
    test_menu_wood();
    // The game's own list of characters after the 53 of charset_head, as code points in its order (one list for all its
    // languages). Each goes in as one byte of its own and finds its letter again: a text on our pages never shows '?' for one.
    {
        constexpr uint32_t list[]={
            0xC0,0xC1,0xC2,0xC4,0xC6,0xC7,0xC8,0xC9,0xCA,0xCB,0xCC,0xCD,0xCE,0xCF,0xD1,0xD2,0xD3,0xD4,0xD6,0x152,0xD9,0xDA,0xDB,
            0xDC,0xDF,0xE0,0xE1,0xE2,0xE4,0xE6,0xE7,0xE8,0xE9,0xEA,0xEB,0xEC,0xED,0xEE,0xEF,0xF1,0xF2,0xF3,0xF4,0xF6,0x153,0xF9,
            0xFA,0xFB,0xFC,'0','1','2','3','4','5','6','7','8','9','~','`','!','?','#',0xFF05,'^','&','*','/','_','+','=',',','.',
            ';',':','\\','\'','"',0x201E,'(',')','[',']','{','}','|','-',0x2014,0x2013,0xAB,0xBB,0x348,0xA1,0xBF,0xBA,0x3010,
            0x3011,0x266A,0x2193,0x2190,0x2191,0x2192,0x2122,0xAE,0xA9,0x32A7,0x32A8,0x32A5,0x32A4,0xFF1C,0xFF1E,0x2260,0x2264,0x2265};
        static_assert(sizeof(list)/sizeof(*list)==168-viewer_shop::charset_head_len);
        std::array<bool,256> used{};
        for(const char* c=viewer_shop::charset_head;*c;++c)used[static_cast<uint8_t>(*c)]=true;
        for(uint32_t cp:list){
            const char c=viewer_shop::panel_byte(cp);
            CHECK(c && (c!='?' || cp=='?') && !is_icon(c) && codepoint(c)==cp && !used[static_cast<uint8_t>(c)]);
            used[static_cast<uint8_t>(c)]=true;
        }
        CHECK(viewer_shop::panel_byte(0x100)=='?' && codepoint('e')=='e' && codepoint('?')=='?');
    }
    Assets a;const std::vector<uint8_t> file=asset_file();
    CHECK(a.parse(file.data(),file.size()) && a.ok());
    std::vector<uint8_t> bad=file;bad[0]='X';Assets b;CHECK(!b.parse(bad.data(),bad.size()) && !b.ok());
    CHECK(!b.parse(file.data(),file.size()/2));                            // cut short
    CHECK(!a.icons.ok());                                                  // an older file: no icons
    {   // Dispatch matches the portrait already present on the original lower screen.
        std::vector<uint32_t> screen(256*192,0);
        CHECK(!a.jobs_portraits.match(screen.data()));                     // old cache
        std::vector<uint8_t> face={0,0,105,0,24,0,24,0};
        face.resize(520,0);face[10]=31;                                   // colour 1 = red
        face.resize(520+24*24,1);face.back()=0;                           // transparent corner
        std::vector<uint8_t> section={1,0};
        section.insert(section.end(),face.begin(),face.end());
        viewer_jobs_portrait::Catalog portraits;
        CHECK(portraits.set(section.data(),section.size()));
        CHECK(!portraits.match(nullptr) && !portraits.match(screen.data()));
        for(int y=105;y<129;++y)for(int x=0;x<24;++x)screen[y*256+x]=0xff0000;
        const auto* found=portraits.match(screen.data());
        CHECK(found && found->left==0 && found->top==105 && found->width==24 && found->pixels.back()==0);
        screen[105*256]=0; CHECK(!portraits.match(screen.data()));          // overlay or different unit
        screen[105*256]=0xff0000;
        section[0]=2;section.insert(section.end(),face.begin(),face.end());
        CHECK(portraits.set(section.data(),section.size()) && !portraits.match(screen.data())); // ambiguous
        section.pop_back();
        CHECK(!portraits.set(section.data(),section.size()) && !portraits.match(screen.data()));
    }
    {   // v0.4: 'ICON' + 'ICPL' sections (authored bytes) give the item icons.
        std::vector<uint8_t> with=file;with[6]=4;
        auto section=[&](const char* tag,size_t n,uint8_t fill){
            with.insert(with.end(),tag,tag+4);
            for(int k=0;k<4;++k)with.push_back(static_cast<uint8_t>(n>>(8*k)));
            with.insert(with.end(),n,fill);
        };
        section("ICON",static_cast<size_t>(viewer_shop::icon_count*viewer_shop::icon_bytes),0x21);
        section("ICPL",viewer_shop::icon_palettes*32u,0x00);
        Assets c;CHECK(c.parse(with.data(),with.size()) && c.ok() && c.icons.ok() && c.icons.at(3,0,0)==1 && c.icons.at(3,1,0)==2);
        std::vector<uint8_t> short_pal=file;short_pal[6]=4;with.swap(short_pal);
        section("ICON",static_cast<size_t>(viewer_shop::icon_count*viewer_shop::icon_bytes),0x21);
        section("ICPL",40,0x00);
        Assets d;CHECK(d.parse(with.data(),with.size()) && d.ok() && !d.icons.ok()); // wrong size: laws only
    }
    {   // v0.4 Unit Info: 'UIOB' + 'UIOP' (the page's sprites) and 'EQFX' (effect lines) are optional:
        // an older file has neither (the panel draws its stand-ins and no effect lines).
        CHECK(!a.page_art.ok() && a.effects.empty());
        std::vector<uint8_t> with=file;with[6]=5;
        auto section=[&](const char* tag,const std::vector<uint8_t>& body){
            with.insert(with.end(),tag,tag+4);
            for(int k=0;k<4;++k)with.push_back(static_cast<uint8_t>(body.size()>>(8*k)));
            with.insert(with.end(),body.begin(),body.end());
        };
        section("UIOB",std::vector<uint8_t>(static_cast<size_t>(viewer_shop::page_art_tiles*viewer_shop::page_art_tile_bytes),0x21));
        section("UIOP",std::vector<uint8_t>(viewer_shop::page_art_palettes*32u,0x00));
        const std::string line=enc("Immune");
        std::vector<uint8_t> fx{2,0};                       // two lines
        for(int k=0;k<2;++k){fx.push_back(static_cast<uint8_t>(line.size()));fx.push_back(0);fx.insert(fx.end(),line.begin(),line.end());}
        section("EQFX",fx);
        Assets e;CHECK(e.parse(with.data(),with.size()) && e.ok() && e.page_art.ok() && e.page_art.at(188,16,0,0)==1 && e.effects.size()==2 && e.effects[1]==line);
        // A wrong-sized art section is ignored (the laws still load).
        std::vector<uint8_t> cut=file;cut[6]=4;with.swap(cut);
        section("UIOB",std::vector<uint8_t>(100,0x21));
        section("UIOP",std::vector<uint8_t>(viewer_shop::page_art_palettes*32u,0x00));
        Assets f;CHECK(f.parse(with.data(),with.size()) && f.ok() && !f.page_art.ok());
    }
    {   // The page's word pictures follow the game's language ('UIW2' / 'UIW3', authored tiles), and only they change.
        using viewer_shop::PageArt;
        const size_t whole=static_cast<size_t>(viewer_shop::page_art_tiles*viewer_shop::page_art_tile_bytes);
        std::vector<uint8_t> english(whole),es(640,0x52),with=file;int count=2;
        for(size_t k=0;k<whole;++k)english[k]=static_cast<uint8_t>(k/32*7+k%32);
        for(int k=0;k<20;++k)es[static_cast<size_t>(k*32)]=static_cast<uint8_t>(k);
        auto section=[&](const char* tag,const std::vector<uint8_t>& body){
            with.insert(with.end(),tag,tag+4);
            for(int k=0;k<4;++k)with.push_back(static_cast<uint8_t>(body.size()>>(8*k)));
            with.insert(with.end(),body.begin(),body.end());with[6]=static_cast<uint8_t>(++count);
        };
        section("UIOB",english);section("UIOP",std::vector<uint8_t>(viewer_shop::page_art_palettes*32u,0x00));
        section("UIW2",es);section("UIW3",std::vector<uint8_t>(100,0x63)); // the French ones are not whole
        Assets t;CHECK(t.parse(with.data(),with.size()) && t.page_art.tiles==english && t.spanish.page_words==es);
        const viewer_shop::Ram r{ram.data()};
        auto speak=[&](Assets& of,uint8_t language){w8(dev_game_language::language_addr,language);of.follow(r);};
        speak(t,0);CHECK(t.page_art.tiles==english);
        for(int again=0;again<2;++again){
            speak(t,2);
            for(int n=0;n<viewer_shop::page_art_tiles;++n){
                const bool heading=n>=35 && n<=50,badge=n>=196 && n<=199;
                const auto now=t.page_art.tiles.begin()+n*32;
                CHECK(heading || badge?std::equal(now,now+32,es.begin()+(heading?n-35:n-196+16)*32):std::equal(now,now+32,english.begin()+n*32));
            }
            const auto shown=t.page_art.tiles;speak(t,2);CHECK(t.page_art.tiles==shown);
            speak(t,again?0:3);CHECK(t.page_art.tiles==english);                 // back, and for a language without them
        }
        speak(t,2);CHECK(t.parse(with.data(),with.size()) && t.page_art.tiles==english);
        t.follow(r);CHECK(t.page_art.tiles!=english);                            // a file read again starts again
        std::vector<uint8_t> older=file;with.swap(older);count=2;
        section("UIOB",english);section("UIOP",std::vector<uint8_t>(viewer_shop::page_art_palettes*32u,0x00));
        Assets o;CHECK(o.parse(with.data(),with.size()));speak(o,2);CHECK(o.page_art.tiles==english); // an older file: English
        Assets none;speak(none,2);CHECK(!none.page_art.ok());                    // and no file at all
        w8(dev_game_language::language_addr,0);
    }

    constexpr uint32_t charset=0x02300000u,group=0x021CC580u;
    build_charset(charset);
    build_group(group,enc("Defeat Klesta")+"\x73");
    w32(objective_group_pointer,group);w8(forbidden_law_address,10);w8(privilege_address,0);
    const viewer_shop::Ram r{ram.data()};
    CHECK(viewer_shop::charset_ok(r,charset));
    State s=read(r,charset,a);
    CHECK(s.ok && std::string(s.objective)=="Defeat Klesta!" && std::string(s.law)=="Ranged Weapons" && s.grant[0]==0);
    // Galerria-like: a privilege with the up arrow and a digit.
    w8(privilege_address,1);s=read(r,charset,a);
    CHECK(s.ok && std::string(s.grant)==std::string("Power")+ch_up+" 1");
    // A law with the game's inline fire icon.
    w8(forbidden_law_address,1);s=read(r,charset,a);
    CHECK(s.ok && s.law[0]==0x11 && std::string(s.law+1)==" Fire" && is_icon(s.law[0]));
    const uint64_t key=s.key;w8(forbidden_law_address,10);CHECK(read(r,charset,a).key!=key);
    // Nothing invented: out-of-range numbers, a broken group pointer, no assets.
    w8(forbidden_law_address,72);CHECK(!read(r,charset,a).ok);w8(forbidden_law_address,10);
    w8(privilege_address,65);CHECK(!read(r,charset,a).ok);w8(privilege_address,1);
    w32(objective_group_pointer,group+1);CHECK(!read(r,charset,a).ok);w32(objective_group_pointer,0x02500000u);CHECK(!read(r,charset,a).ok);
    w32(objective_group_pointer,group);CHECK(!read(r,charset,Assets{}).ok);
    CHECK(read(r,charset,a).ok);
    {   // The game's language picks the lines (authored words). The byte is the game's own: 2 Spanish, 3 French, rest English.
        using dev_game_language::Language;
        CHECK(dev_game_language::read(nullptr)==Language::english && dev_game_language::read(ram.data())==Language::english);
        for(int v=0;v<256;++v)CHECK(dev_game_language::from_byte(static_cast<uint8_t>(v))==(v==2?Language::spanish:v==3?Language::french:Language::english));
        std::vector<uint8_t> with=file;int count=2;
        auto section=[&](const char* tag,const std::vector<std::string>& lines){
            std::vector<uint8_t> body={static_cast<uint8_t>(lines.size()),0};
            for(const std::string& line:lines){body.push_back(static_cast<uint8_t>(line.size()));body.push_back(0);body.insert(body.end(),line.begin(),line.end());}
            with.insert(with.end(),tag,tag+4);
            for(int k=0;k<4;++k)with.push_back(static_cast<uint8_t>(body.size()>>(8*k)));
            with.insert(with.end(),body.begin(),body.end());with[6]=static_cast<uint8_t>(++count);
        };
        section("EQFX",{enc("One"),enc("Two")});
        section("LAF2",std::vector<std::string>(72,enc("Zwei")));section("LAP2",std::vector<std::string>(65,enc("Zwo")));
        section("LBL2",{"NEIN","JA"});section("EQF2",{enc("Eins"),enc("Zwei")});
        section("LAF3",std::vector<std::string>(72,enc("Drei")));section("LAP3",std::vector<std::string>(65,enc("Dritte")));
        section("LBL3",{"N\xC8IN","DOCH"});section("EQF3",{enc("Nur eine")});             // one effect line too few
        section("WRD2",{std::string("\x18\0\0\0Nada",8)});section("WRD3",{std::string("\x18\0\0\0Rien",8)}); // 24, 0
        Assets t;CHECK(t.parse(with.data(),with.size()) && t.ok() && t.spanish.laws_ok() && t.french.laws_ok());
        w8(forbidden_law_address,10);w8(privilege_address,1);
        auto lines=[&](const Assets& from,uint8_t language){w8(dev_game_language::language_addr,language);return read(r,charset,from);};
        for(const int language:{2,3,0}){
            w8(dev_game_language::language_addr,static_cast<uint8_t>(language));
            t.follow(r);
            CHECK(std::string(t.words[viewer_words::nothing])==(language==2?"Nada":language==3?"Rien":"None"));
        }
        const State en=lines(t,0),es=lines(t,2),fr=lines(t,3),de=lines(t,1);
        CHECK(en.ok && std::string(en.law)=="Ranged Weapons" && std::string(en.law_label)=="FORBIDDEN" && std::string(en.grant_label)=="PRIVILEGE");
        CHECK(en.key==read(r,charset,a).key && de.key==en.key);            // English as without the other languages
        CHECK(es.ok && std::string(es.law)=="Zwei" && std::string(es.grant)=="Zwo" && std::string(es.law_label)=="NEIN" && std::string(es.grant_label)=="JA");
        CHECK(fr.ok && std::string(fr.law)=="Drei" && std::string(fr.grant)=="Dritte" && std::string(fr.law_label)=="N\xC8IN" && fr.key!=es.key && es.key!=en.key);
        CHECK(viewer_shop::glyph('\xC8')==viewer_shop::glyph('E'));                          // only the card's labels have the accent (below)
        CHECK(std::string(lines(a,3).law)=="Ranged Weapons" && std::string(lines(a,3).law_label)=="FORBIDDEN"); // an older file: English
        Assets part=t;part.french.privilege.pop_back();CHECK(std::string(lines(part,3).law)=="Ranged Weapons"); // never half and half
        CHECK(t.effect_lines(Language::english)==&t.effects && t.effect_lines(Language::spanish)==&t.spanish.effects);
        CHECK(t.effect_lines(Language::french)==&t.effects && !a.effect_lines(Language::french));
        CHECK(t.parse(file.data(),file.size()) && !t.spanish.laws_ok() && !t.french.laws_ok()); // a new file forgets the old one's
        w8(dev_game_language::language_addr,0);
    }

    w8(privilege_address,0);s=read(r,charset,a);CHECK(s.ok && !s.grant[0]); // no privilege: an empty row
    {   // An element icon is 7 pixels wide and high and touches nothing around it.
        std::vector<uint32_t> px(12*12,1);
        Painter{px.data(),12,12}.element_icon(2,3,'\x11');
        int inside=0,outside=0;
        for(int y=0;y<12;++y)for(int x=0;x<12;++x){
            const bool is_inside=x>=2 && x<9 && y>=3 && y<10;
            if(px[static_cast<size_t>(y*12+x)]!=1)++(is_inside?inside:outside);
        }
        CHECK(inside>10 && outside==0);
    }
    build_group(group,enc("Defeat the very long list of enemies across the whole map"));
    s=read(r,charset,a);CHECK(s.ok);
    {   // v0.4 Judge card: a tiny font in the asset layout ('A' and the up arrow), the Judge sprite, the card.
        std::vector<uint8_t> img,tab={0xEF,0xBB,0xBF,' ','A',0xE2,0x86,0x91},wid={3,0,4,5,6};
        auto put16=[&](std::vector<uint8_t>& v,unsigned x){v.push_back(static_cast<uint8_t>(x));v.push_back(static_cast<uint8_t>(x>>8));};
        auto put32=[&](std::vector<uint8_t>& v,unsigned x){put16(v,x&0xFFFFu);put16(v,x>>16);};
        put16(img,3);const unsigned base=2+4*3;put32(img,base);put32(img,base+4);put32(img,base+4+12);
        img.insert(img.end(),{4,0x30,0,0});                       // space: no rows
        img.insert(img.end(),{12,0x30,1,0});put32(img,0x3Du);put32(img,0x00u); // 'A': rows 3,4: ink, outline, ink
        img.insert(img.end(),{8,0x20,2,0});put32(img,0x2u);      // up arrow: row 2, shadow
        Font f;
        CHECK(f.set(img.data(),img.size(),tab.data(),tab.size(),wid.data(),wid.size()) && f.ok());
        CHECK(f.index(' ')==0 && f.index('A')==1 && f.index(0x2191u)==2 && f.index('B')==-1 && f.advance(1)==5);
        CHECK(f.level(1,0,3)==1 && f.level(1,1,3)==3 && f.level(1,2,3)==3 && f.level(1,0,4)==0 && f.level(1,0,2)==0);
        CHECK(f.level(2,0,2)==2 && codepoint(ch_up)==0x2191u);
        std::vector<uint8_t> broken=img;broken[2+4]=0xFF;Font broken_font;CHECK(!broken_font.set(broken.data(),broken.size(),tab.data(),tab.size(),wid.data(),wid.size()) && !broken_font.ok());
        // A place so near the end of the numbers that place + 4 is small again.
        std::vector<uint8_t> wrapped = img;
        std::fill_n(wrapped.begin() + 2 + 4, 4, uint8_t{0xff});
        Font wrapped_font;
        CHECK(!wrapped_font.set(wrapped.data(), wrapped.size(), tab.data(), tab.size(), wid.data(), wid.size()));
        for(size_t at=6;at<10;++at)broken[at]=0xFF; // the last place that 32 bits can name
        CHECK(!broken_font.set(broken.data(),broken.size(),tab.data(),tab.size(),wid.data(),wid.size()) && !broken_font.ok());
        std::vector<uint8_t> tiles(JudgeArt::tile_count*32,0),pal(32,0);
        tiles[3*32]=0x02;pal[4]=0xFF;pal[5]=0x77;                   // sword tip (tile 3, top-left pixel) in colour 2
        tiles[16*32]=0x01;pal[2]=0x1F;                              // the lower 32x8 part, colour 1 = red
        JudgeArt j;CHECK(j.set(tiles.data(),tiles.size(),pal.data(),pal.size()) && j.at(24,0)==2 && j.at(0,32)==1 && j.at(1,0)==0);
        CHECK(j.rgb[1]==0xff0000u && !JudgeArt{}.ok());
        Assets ca=a;ca.font=f;ca.judge=j;
        State cs;cs.ok=true;std::memcpy(cs.objective,"AA",3);std::memcpy(cs.law,"A\x01",3);std::memcpy(cs.grant,"A",2);
        std::vector<uint32_t> card(static_cast<size_t>(222)*66,0);
        render_card(cs,ca,card.data(),222,66);
        auto at=[&](int x,int y){return card[static_cast<size_t>(y)*222+x];};
        CHECK(at(0,0)==card_clear && at(221,0)==card_clear && at(0,65)==card_clear && at(221,65)==card_clear); // rounded corners
        CHECK(at(100,0)==outline_colour && at(100,8)==bar_colour && at(100,20)==strip_colour && at(100,30)==paper_colour && at(100,40)==rule_colour);
        CHECK(at(33,3)==ink_objective.ink && at(32,3)==ink_objective.outline);            // objective in the game's font and colours
        CHECK(at(41,27)==ink_law.ink && at(45,26)==ink_law.shadow);                       // law text, then its up arrow
        CHECK(at(41,51)==ink_privilege.ink);
        {   // The objective read back from the DS bar, for battles whose memory no longer holds it (Asp).
            const auto bar=[&](const char* text,uint32_t red){std::vector<uint32_t> ds(256*192,red);card_text(Painter{ds.data(),256,192},f,32,0,text,ink_objective,252);return ds;};
            ScreenLine l;l.update(bar("AA A AAA",bar_colour).data(),f);CHECK(l.text=="AA A AAA");
            l.update(bar("AAAA",0x581814).data(),f);CHECK(l.text=="AA A AAA");              // faded: nothing new
            auto odd=bar("AA",bar_colour);odd[5*256+60]=ink_objective.ink;l.update(odd.data(),f);CHECK(l.text=="AA A AAA"); // no letter fits: not half a line
            l.update(bar("A A",bar_colour).data(),f);CHECK(l.text=="A A");
            std::vector<uint8_t> second_ram(viewer_shop::ram_size,0);Ram second_memory{second_ram.data()};               // no text group in memory
            CHECK(!read(second_memory,0,a).ok);
            const State from_bar=read(second_memory,0,a,l.text);
            CHECK(from_bar.ok && !std::strcmp(from_bar.objective,"A A"));
            {   // After a broken law the bar is teal and its letters are pale; the card there is as wide as the line needs.
                std::vector<uint32_t> ds(256*192,viewer_broken::bar_colour);card_text(Painter{ds.data(),256,192},f,32,0,"A AA",viewer_broken::ink_objective,252);
                l.update(ds.data(),f);CHECK(l.text=="A AA");
                const std::string t(40,'A');CHECK(viewer_broken::card_width("A AA",f,222)==222 && viewer_broken::card_width(t.c_str(),f,222)==236);
                std::vector<uint32_t> px(236u*80u,0);viewer_broken::render({},t.c_str(),f,px.data(),236,80);
                CHECK(px[3u*236u+32u+199u-2u]==viewer_broken::ink_objective.ink);
            }
            l.reset();CHECK(l.text.empty() && !read(second_memory,0,a,l.text).ok);
            // Another text that looks valid in the same place: the bar wins, memory counts only before the bar was read.
            const auto w32=[&](uint32_t address,uint32_t v){for(int i=0;i<4;++i)second_ram[address-0x02000000u+static_cast<uint32_t>(i)]=static_cast<uint8_t>(v>>(8*i));};
            w32(objective_group_pointer,0x02200000u);second_ram[0x200000]=1;w32(0x02200002u,2);w32(0x02200006u,12);second_ram[0x20000C]=2;second_ram[0x20000D]=3; // "AB"
            CHECK(!std::strcmp(read(second_memory,0,a).objective,"AB"));
            CHECK(!std::strcmp(read(second_memory,0,a,"A A").objective,"A A"));
        }
        CHECK(at(4,6)==tab_colour || at(4,6)==exclamation_colour || at(4,6)==exclamation_shade_colour);                // the "!" tab
        int judge_px=0;for(int y=0;y<66;++y)for(int x=150;x<222;++x)judge_px+=at(x,y)==0xff0000u;
        CHECK(judge_px==1);                                                              // the Judge drawn from the game's sprite
        cs.grant[0]=0;card.assign(card.size(),0);render_card(cs,ca,card.data(),222,66);
        CHECK(at(41,51)==paper_colour);                                                        // no privilege: its row stays paper
        {   // A long law: less of the DS header's empty paper is left out, up to 22 px ('A' 5 px; 139 px fit the card).
            State ls;ls.ok=true;std::memcpy(ls.objective,"A",2);
            auto width=[&](int law,int grant){
                std::snprintf(ls.law,sizeof ls.law,"%s",std::string(static_cast<size_t>(law),'A').c_str());
                std::snprintf(ls.grant,sizeof ls.grant,"%s",std::string(static_cast<size_t>(grant),'A').c_str());
                return card_width(ls,ca,222);
            };
            CHECK(width(1,0)==222 && width(27,27)==222 && width(28,0)==223 && width(1,29)==228 && width(40,0)==244);
            {   // A long objective ("Defeat all foes while defending the sky pirates!") widens the card too and is never cut.
                State g;g.ok=true;std::string t(40,'A');std::snprintf(g.objective,sizeof g.objective,"%s",t.c_str()); // 200 px
                CHECK(card_width(g,ca,222)==236);std::vector<uint32_t> px(236u*66u,0);render_card(g,ca,px.data(),236,66);
                CHECK(px[3u*236u+32u+199u-2u]==ink_objective.ink);
                std::snprintf(g.objective,sizeof g.objective,"%s","AAAAAAAAAA AAAAAAAAAA AAAAAAAAAA AAAAAAAAAA");CHECK(tab_rows(g,ca).goal.size()==4);
            }
            CHECK(card_width(State{},ca,222)==222 && card_width(ls,a,222)==222);             // nothing read, no font
            const int lw=width(32,0);CHECK(lw==243);
            std::vector<uint32_t> wide(static_cast<size_t>(lw)*66,0);render_card(ls,ca,wide.data(),lw,66);
            auto wp=[&](int x,int y){return wide[static_cast<size_t>(y)*lw+x];};
            CHECK(wp(196,27)==ink_law.ink && wp(202,27)==paper_colour);                           // the last letter, clear of the Judge's disc
            CHECK(wp(0,0)==card_clear && wp(lw-1,0)==card_clear && wp(100,8)==bar_colour && wp(100,40)==rule_colour);
            int judge=0;for(int y=0;y<66;++y)for(int x=lw-72;x<lw;++x)judge+=wp(x,y)==0xff0000u;
            CHECK(judge==1);
            // The labels are the state's words.
            State nl=ls;std::memcpy(nl.law_label,"I",2);std::vector<uint32_t> other(wide.size(),0);render_card(nl,ca,other.data(),lw,66);
            int more=0,less=0;for(int y=18;y<26;++y)for(int x=26;x<90;++x){more+=wp(x,y)==forbidden_label_colour;less+=other[static_cast<size_t>(y)*lw+x]==forbidden_label_colour;}
            CHECK(less>0 && more>less);
            {   // E with a grave accent (the privilege label): the accent on the free row above, a blank row, a 6-row E.
                State gl=ls;std::memcpy(gl.grant,"A",2);std::memcpy(gl.grant_label,"HEH",4);
                std::vector<uint32_t> plain(wide.size(),0),grave(wide.size(),0);render_card(gl,ca,plain.data(),lw,66);
                gl.grant_label[1]='\xC8';render_card(gl,ca,grave.data(),lw,66);
                auto row=[&](const std::vector<uint32_t>& v,int y){std::string pattern;for(int x=32;x<37;++x)pattern+=v[static_cast<size_t>(y)*lw+x]==privilege_label_colour?'#':'.';return pattern;};
                CHECK(row(plain,42)=="....." && row(plain,43)=="#####" && row(plain,46)=="####." && row(plain,49)=="#####");
                CHECK(row(grave,42)==".##.." && row(grave,43)=="....." && row(grave,44)=="#####" && row(grave,46)=="####." && row(grave,49)=="#####");
                int outside=0;for(int y=0;y<66;++y)for(int x=0;x<lw;++x)if(x<32 || x>=37 || y<42 || y>49){const size_t i=static_cast<size_t>(y)*lw+x;outside+=plain[i]!=grave[i];}
                CHECK(outside==0);                                                            // the rule above and the other letters stay
            }
            {   // The narrow tab: a law gets as many lines as it needs, in English too ("Targeting Adjacent Units" lost its "s").
                std::snprintf(ls.law, sizeof ls.law, "AA AA AA AA AA AA AA AA AA");
                CHECK(tab_height(ls, ca) == 74);
                CHECK(tab_rows(ls, ca).law_x == card_text_x);
                // A word wider than the column ("Rapprochements"): law and cross begin further left, nothing is cut.
                std::snprintf(ls.law, sizeof ls.law, "AAAAAAAAAAAAA"); // 65 px, the column has 57
                const TabRows wide_word = tab_rows(ls, ca);
                CHECK(wide_word.law.size() == 1 && wide_word.law_x == tab_w - tab_text_margin - 65);
                const int height = tab_height(ls, ca);
                std::vector<uint32_t> pixels(static_cast<size_t>(tab_w) * static_cast<size_t>(height), 0);
                render_tab(ls, ca, pixels.data(), tab_w, height);
                const auto has_ink = [&](int first_x, int last_x) {
                    for (int y = wide_word.paper; y < wide_word.rule; ++y) {
                        for (int x = first_x; x <= last_x; ++x) {
                            if (pixels[static_cast<size_t>(y * tab_w + x)] == ink_law.ink) {
                                return true;
                            }
                        }
                    }
                    return false;
                };
                CHECK(has_ink(wide_word.law_x, wide_word.law_x + 4) && has_ink(tab_w - 8, tab_w - 4));
            }
        }
        // v0.4.3 gap 6: the narrow privilege-menu tab ('A' 5 px, space 4 px; 69 px for the objective).
        CHECK(wrap_text(f,"AA AA",9,2).size()==2 && wrap_text(f,"",50,2).size()==1 && wrap_text(f,"AA AA AA",9,1).size()==1);
        CHECK(wrap_text(f,"AA AA AA AA AA",69,2).size()==1 && wrap_text(f,"AA AA AA AA AA AA",69,2).size()==2);
        {   // A line also ends after a hyphen, and a hyphen never gets a space.
            const std::vector<std::string> hyphen = wrap_text(f, "AA-AA", 19, 3);
            CHECK(hyphen.size() == 2 && hyphen[0] == "AA-" && hyphen[1] == "AA");
            CHECK(wrap_text(f, "AA-AA", 90, 3)[0] == "AA-AA");
        }
        std::memcpy(cs.objective,"AA AA AA AA AA AA",18);
        const int th=tab_height(cs,ca);CHECK(th==58);                                     // two bar lines, one law line
        std::vector<uint32_t> tabpx(static_cast<size_t>(tab_w)*th,0);
        render_tab(cs,ca,tabpx.data(),tab_w,th);
        auto tp=[&](int x,int y){return tabpx[static_cast<size_t>(y)*tab_w+x];};
        CHECK(tp(0,0)==card_clear && tp(tab_w-1,0)==card_clear && tp(0,th-1)==card_clear && tp(tab_w-1,th-1)==card_clear);
        CHECK(tp(90,8)==bar_colour && tp(90,24)==bar_colour && tp(90,33)==bar_edge_colour && tp(90,36)==strip_colour && tp(90,45)==paper_colour && tp(90,56)==rule_colour);
        CHECK(tp(29,3)==ink_objective.ink && tp(29,19)==ink_objective.ink);              // both objective lines
        CHECK(tp(41,43)==ink_law.ink);                                                    // the law under FORBIDDEN
        std::memcpy(cs.objective,"AA",3);CHECK(tab_height(cs,ca)==42);                    // one line: as short as the card's rows
    }
    std::puts("dev_window_law: assets, reads, decoding (icons, arrows), checks, drawing, Judge card PASS");
    return 0;
}
