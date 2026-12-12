// Widescreen Judge panel (runtime/dev_window_law.hpp): asset file, RAM reads,
// text decoding (inline element icons, arrows) and drawing. Authored data only:
// the law names and the character list below are made up in the game's format.
#include "dev_window_law.hpp"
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

int main(){
    Assets a;const std::vector<uint8_t> file=asset_file();
    CHECK(a.parse(file.data(),file.size()) && a.ok());
    std::vector<uint8_t> bad=file;bad[0]='X';Assets b;CHECK(!b.parse(bad.data(),bad.size()) && !b.ok());
    CHECK(!b.parse(file.data(),file.size()/2));                            // cut short
    CHECK(!a.icons.ok());                                                  // an older file: no icons
    {   // Jobs matches the art already present on the original lower screen.
        std::vector<uint32_t> screen(256*192,0),output(32*32,0);
        viewer_shop::Canvas canvas{output.data(),32,32};
        CHECK(!a.jobs_portraits.draw(screen.data(),canvas,0,32));          // old cache
        std::vector<uint8_t> face={0,0,105,0,24,0,24,0};
        face.resize(520,0);face[10]=31;                                   // colour 1 = red
        face.resize(520+24*24,1);face.back()=0;                           // transparent corner
        std::vector<uint8_t> section={1,0};
        section.insert(section.end(),face.begin(),face.end());
        viewer_jobs_portrait::Catalog portraits;
        CHECK(portraits.set(section.data(),section.size()));
        CHECK(!portraits.match(nullptr) && !portraits.match(screen.data()));
        for(int y=105;y<129;++y)for(int x=0;x<24;++x)screen[y*256+x]=0xff0000;
        CHECK(portraits.draw(screen.data(),canvas,2,30));
        std::vector<uint32_t> wide_screen(342*192);
        for(int y=105;y<129;++y)for(int x=0;x<24;++x)wide_screen[y*342+x]=0xff0000;
        CHECK(portraits.match(wide_screen.data(),342)==portraits.match(screen.data()));
        CHECK(!portraits.match(wide_screen.data(),255));
        CHECK(output[6*32+2]==0xff0000 && output[29*32+25]==0 && output[5*32+2]==0);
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

    constexpr uint32_t charset=0x02300000u,group=0x021CC580u;
    build_charset(charset);
    build_group(group,enc("Defeat Klesta")+"\x73");
    w32(objective_ptr_addr,group);w8(forbidden_addr,10);w8(privilege_addr,0);
    const viewer_shop::Ram r{ram.data()};
    CHECK(viewer_shop::charset_ok(r,charset));
    State s=read(r,charset,a);
    CHECK(s.ok && std::string(s.objective)=="Defeat Klesta!" && std::string(s.law)=="Ranged Weapons" && s.grant[0]==0);
    // Galerria-like: a privilege with the up arrow and a digit.
    w8(privilege_addr,1);s=read(r,charset,a);
    CHECK(s.ok && std::string(s.grant)==std::string("Power")+ch_up+" 1");
    // A law with the game's inline fire icon.
    w8(forbidden_addr,1);s=read(r,charset,a);
    CHECK(s.ok && s.law[0]==0x11 && std::string(s.law+1)==" Fire" && is_icon(s.law[0]));
    const uint64_t key=s.key;w8(forbidden_addr,10);CHECK(read(r,charset,a).key!=key);
    // Nothing invented: out-of-range numbers, a broken group pointer, no assets.
    w8(forbidden_addr,72);CHECK(!read(r,charset,a).ok);w8(forbidden_addr,10);
    w8(privilege_addr,65);CHECK(!read(r,charset,a).ok);w8(privilege_addr,1);
    w32(objective_ptr_addr,group+1);CHECK(!read(r,charset,a).ok);w32(objective_ptr_addr,0x02500000u);CHECK(!read(r,charset,a).ok);
    w32(objective_ptr_addr,group);CHECK(!read(r,charset,Assets{}).ok);
    CHECK(read(r,charset,a).ok);

    // Drawing: the red bar, the law in its colour, the privilege only when there is one.
    std::vector<uint32_t> px(static_cast<size_t>(panel_w)*panel_h,0);
    s=read(r,charset,a);render(s,px.data(),panel_w,panel_h,"J / L3: close");
    auto count=[&](uint32_t c,int y0,int y1){int n=0;for(int y=y0;y<y1;++y)for(int x=0;x<panel_w;++x)n+=px[static_cast<size_t>(y)*panel_w+x]==c;return n;};
    CHECK(count(c_bar,1,15)>1000 && count(c_bang,1,15)>0 && count(c_bar_text,3,13)>20);
    CHECK(count(c_law,28,38)>20 && count(c_forbid,18,27)>20 && count(c_grant,52,62)>10 && count(c_grant_label,42,51)>10);
    CHECK(count(c_hint,66,75)>10);
    w8(privilege_addr,0);s=read(r,charset,a);px.assign(px.size(),0);render(s,px.data(),panel_w,panel_h,nullptr);
    CHECK(count(c_grant,41,64)==0 && count(c_grant_label,41,64)==0 && count(c_hint,66,75)==0);
    // Icons and the extra glyphs have widths; a long objective stops at the panel edge.
    CHECK(text_width("\x11")==8 && text_width("\x01")==6 && text_width("A")==6);
    build_group(group,enc("Defeat the very long list of enemies across the whole map"));
    s=read(r,charset,a);px.assign(px.size(),0);render(s,px.data(),panel_w,panel_h,nullptr);
    CHECK(s.ok && count(c_bar_text,3,13)>20);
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
        std::vector<uint8_t> broken=img;broken[2+4]=0xFF;Font g;CHECK(!g.set(broken.data(),broken.size(),tab.data(),tab.size(),wid.data(),wid.size()) && !g.ok());
        std::vector<uint8_t> tiles(JudgeArt::tiles*32,0),pal(32,0);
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
        CHECK(at(100,0)==k_outline && at(100,8)==k_bar && at(100,20)==k_strip && at(100,30)==k_paper && at(100,40)==k_rule);
        CHECK(at(33,3)==ink_objective.ink && at(32,3)==ink_objective.outline);            // objective in the game's font and colours
        CHECK(at(41,27)==ink_law.ink && at(45,26)==ink_law.shadow);                       // law text, then its up arrow
        CHECK(at(41,51)==ink_grant.ink);
        CHECK(at(4,6)==k_tab || at(4,6)==k_bang || at(4,6)==k_bang_shade);                // the "!" tab
        int judge_px=0;for(int y=0;y<66;++y)for(int x=150;x<222;++x)judge_px+=at(x,y)==0xff0000u;
        CHECK(judge_px==1);                                                              // the Judge drawn from the game's sprite
        cs.grant[0]=0;card.assign(card.size(),0);render_card(cs,ca,card.data(),222,66);
        CHECK(at(41,51)==k_paper);                                                        // no privilege: its row stays paper
        // v0.4.3 gap 6: the narrow privilege-menu tab ('A' 5 px, space 4 px; 69 px for the objective).
        CHECK(wrap_text(f,"AA AA",9,2).size()==2 && wrap_text(f,"",50,2).size()==1 && wrap_text(f,"AA AA AA",9,1).size()==1);
        CHECK(wrap_text(f,"AA AA AA AA AA",69,2).size()==1 && wrap_text(f,"AA AA AA AA AA AA",69,2).size()==2);
        std::memcpy(cs.objective,"AA AA AA AA AA AA",18);
        const int th=tab_height(cs,ca);CHECK(th==58);                                     // two bar lines, one law line
        std::vector<uint32_t> tabpx(static_cast<size_t>(tab_w)*th,0);
        render_tab(cs,ca,tabpx.data(),tab_w,th);
        auto tp=[&](int x,int y){return tabpx[static_cast<size_t>(y)*tab_w+x];};
        CHECK(tp(0,0)==card_clear && tp(tab_w-1,0)==card_clear && tp(0,th-1)==card_clear && tp(tab_w-1,th-1)==card_clear);
        CHECK(tp(90,8)==k_bar && tp(90,24)==k_bar && tp(90,33)==k_bar_edge && tp(90,36)==k_strip && tp(90,45)==k_paper && tp(90,56)==k_rule);
        CHECK(tp(29,3)==ink_objective.ink && tp(29,19)==ink_objective.ink);              // both objective lines
        CHECK(tp(41,43)==ink_law.ink);                                                    // the law under FORBIDDEN
        std::memcpy(cs.objective,"AA",3);CHECK(tab_height(cs,ca)==42);                    // one line: as short as the card's rows
    }
    std::puts("dev_window_law: assets, reads, decoding (icons, arrows), checks, drawing, Judge card PASS");
    return 0;
}
