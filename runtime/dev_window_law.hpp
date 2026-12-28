#pragma once
/* Widescreen Judge panel: the battle's objective and law, newly drawn (owner backlog 2f).
 *
 * Presentation only. The DS upper screen shows the objective bar and the law
 * (FORBIDDEN / PRIVILEGE) under the Judge; in the 16:9 window this used to be a
 * cut-out of those 64 rows. The Judge card and the narrow privilege-menu tab
 * (below) draw the same information as new art in the game's own colours and
 * font, with newly drawn X and O law marks and the game's inline element icons.
 * v0.4.3 (decision 3 "Delete"): the older drawn panel (render, 216x76 at DS
 * scale, for the non-widescreen layouts) is gone.
 *
 * Where the values come from (read-only views of ARM9 main RAM):
 *   - u32 0x021264BC: the current battle's script text group; entry 0 is the
 *     objective ("Defeat Klesta!"). Same value at 0x0212EF3C / 0x0212EF4C.
 *   - u8 0x0212D9A6: the Forbidden law (index into the game's Forbidden list, 72);
 *   - u8 0x0212D9A5: the Privilege (index into the Privilege list, 65; 0 = none).
 *   Checked on six RAM dumps of three battles (intro fight, Galerria Deep,
 *   Nazan Mines; docs/DEV_LOG_SINGLE_SCREEN_20261126.md).
 * The two law lists are loaded by the game only to draw the upper screen and
 * then freed, so their names come from a private file made on the player's PC
 * from their own cartridge dump (tools/make_widescreen_assets.py, "IVWA"). Without
 * it, or when anything does not check out, ok() is false and the viewer keeps
 * its previous panel. Text bytes stay in the game's encoding and are decoded
 * with the game's own character list (found in RAM, as the shop panel does). */
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "dev_window_shop.hpp"
#include "dev_game_language.hpp"
#include "dev_game_words.hpp"
#include "dev_jobs_portrait.hpp"
#include "dev_ui_fade.hpp"
#include "dev_window_hud.hpp" // the newly drawn Judge helm (viewer_hud::helm_art)

namespace viewer_law {

using viewer_shop::Ram;

constexpr uint32_t objective_ptr_addr=0x021264BCu,forbidden_addr=0x0212D9A6u,privilege_addr=0x0212D9A5u;
constexpr int forbidden_count=72,privilege_count=65;
constexpr int text_cap=64,label_cap=24; // "Defeat all foes while defending the sky pirates!" has 48 letters

// ---- the private asset file ------------------------------------------------------
// v0.4 (Judge card): the game's own text font, from the asset file ('FNTI'/'FNTC'/'FNTW', made from the
// player's cartridge at Setup; layout in tools/make_widescreen_assets.py). 16-row cells, 2 bits per
// pixel: 1 outline, 2 shadow, 3 ink. The law header's text is this font (fitted pixel for pixel).
struct Font {
    std::vector<uint8_t> image,width;std::vector<uint32_t> chars;
    bool ok() const{return !chars.empty();}
    unsigned u32(size_t o) const{return o+4<=image.size()?static_cast<unsigned>(image[o]|image[o+1]<<8|image[o+2]<<16|static_cast<unsigned>(image[o+3])<<24):0u;}
    bool set(const uint8_t* img,size_t in,const uint8_t* tab,size_t tn,const uint8_t* w,size_t wn){
        image.clear();width.clear();chars.clear();
        if(!img || !tab || !w || in<2 || wn<2 || tn<3)return false;
        const unsigned count=static_cast<unsigned>(img[0]|img[1]<<8);
        if(!count || in<2+4u*count || wn<2u+count)return false;
        std::vector<uint32_t> cps;
        for(size_t k=(tab[0]==0xEF && tab[1]==0xBB && tab[2]==0xBF)?3:0;k<tn;){ // UTF-8 character list
            const uint8_t c=tab[k];
            const int n=c<0x80?1:(c>>5)==6?2:(c>>4)==14?3:0;
            if(!n || k+static_cast<size_t>(n)>tn)return false;
            uint32_t cp=n==1?c:n==2?(c&0x1Fu):(c&0x0Fu);
            for(int i=1;i<n;++i)cp=cp<<6|(tab[k+static_cast<size_t>(i)]&0x3Fu);
            cps.push_back(cp);k+=static_cast<size_t>(n);
        }
        if(cps.size()<count)return false;
        image.assign(img,img+in);width.assign(w+2,w+2+count);cps.resize(count);chars=std::move(cps);
        for(unsigned i=0;i<count;++i){ // every glyph record inside the image
            const size_t o=u32(2+4u*i);
            if(o+4>in || o+image[o]>in || image[o]<4){image.clear();width.clear();chars.clear();return false;}
        }
        return true;
    }
    int index(uint32_t cp) const{for(size_t i=0;i<chars.size();++i)if(chars[i]==cp)return static_cast<int>(i);return -1;}
    int advance(int i) const{return i>=0 && i<static_cast<int>(width.size())?width[static_cast<size_t>(i)]:0;}
    // Pixel level (0 none, 1 outline, 2 shadow, 3 ink) of glyph i at (x, y) in its 16x16 cell.
    int level(int i,int x,int y) const{
        if(i<0 || i>=static_cast<int>(chars.size()) || x<0 || x>=16 || y<0)return 0;
        const unsigned o=u32(2+4u*static_cast<unsigned>(i)),top=image[o+1]>>4,rows=(image[o]-4u)/4u;
        if(static_cast<unsigned>(y)<top || static_cast<unsigned>(y)>=top+rows)return 0;
        return static_cast<int>(u32(o+4+4*(static_cast<unsigned>(y)-top))>>(2*x))&3;
    }
};
// v0.4 (Judge card): the Judge beside the law on the DS upper screen, 32x40 (a 32x32 sprite over a
// 32x8 one), from the asset file ('JDGB' tiles, 'JDGP' palette; the game's Unit Info archive).
struct JudgeArt {
    static constexpr int w=32,h=40,tiles=20;
    std::vector<uint8_t> data;std::array<uint32_t,16> rgb{};
    bool ok() const{return data.size()==static_cast<size_t>(tiles*32);}
    bool set(const uint8_t* t,size_t tn,const uint8_t* pal,size_t pn){
        data.clear();
        if(!t || !pal || tn!=static_cast<size_t>(tiles*32) || pn!=32)return false;
        for(size_t k=0;k<16;++k){
            const unsigned c=static_cast<unsigned>(pal[2*k]|pal[2*k+1]<<8);
            auto ch=[&](int sh){const unsigned v=(c>>sh)&31u;return (v<<3)|(v>>2);};
            rgb[k]=ch(0)<<16|ch(5)<<8|ch(10);
        }
        data.assign(t,t+tn);return true;
    }
    int at(int x,int y) const{ // colour index, 0 = transparent
        if(!ok() || x<0 || y<0 || x>=w || y>=h)return 0;
        const int tile=y<32?(y/8)*4+x/8:16+x/8;
        const uint8_t b=data[static_cast<size_t>(tile*32+(y%8)*4+(x%8)/2)];
        return x&1?b>>4:b&15;
    }
};

// One other language's lines in the asset file (sections 'LAF2', 'LAP2', 'LBL2', 'EQF2' for Spanish, ..3 for French:
// the game's own language numbers). Optional: a file without them keeps the English lines.
struct Translation {
    std::vector<std::string> forbidden,privilege,effects,labels; // labels: the header's two words, already panel text
    std::vector<uint8_t> mvp_plate; // 'MVP2' / 'MVP3': the Unit Info page's plate in this language (dev_unit_monument.hpp)
    std::vector<uint8_t> page_words; // 'UIW2' / 'UIW3': its headings and passive badge (viewer_shop::PageArt::show_words)
    bool laws_ok() const{return static_cast<int>(forbidden.size())==forbidden_count && static_cast<int>(privilege.size())==privilege_count && labels.size()==2;}
};
struct Assets {
    viewer_jobs_portrait::Catalog jobs_portraits;
    std::vector<std::string> forbidden,privilege;
    Translation spanish,french;
    Font font;JudgeArt judge; // v0.4 Judge card (optional: older files have neither)
    viewer_shop::ItemIcons icons; // 'ICON' + 'ICPL' (optional: older files have none)
    viewer_shop::PageArt page_art; // 'UIOB' + 'UIOP': the Unit Info page's sprites (optional)
    viewer_shop::PageBackground page_bg; // 'UIBT' + 'UIBM' + 'UIBP': its background layer (optional, v0.4.3)
    viewer_words::Store words; // the fixed words of our pages: 'WRD2' / 'WRD3', or read from the running game
    std::vector<std::string> effects; // 'EQFX': the equipment effect lines (optional; effect n = effects[n-1])
    bool ok() const{return static_cast<int>(forbidden.size())==forbidden_count && static_cast<int>(privilege.size())==privilege_count;}
    const Translation* translation(dev_game_language::Language l) const{
        return l==dev_game_language::Language::spanish?&spanish:l==dev_game_language::Language::french?&french:nullptr;
    }
    // Once for each picture, before a page of ours is drawn: the fixed words and the word pictures in the game's language.
    dev_game_language::Language pictures=dev_game_language::Language::english; // the language page_art has them in
    void follow(const Ram& r){
        words.update(r);
        const auto now=dev_game_language::read(r.p);
        if(now==pictures)return;
        pictures=now;
        const Translation* t=translation(now);
        page_art.show_words(t?t->page_words:std::vector<uint8_t>{});
    }
    // The effect lines in the game's language, English where the file has no others; null = none at all.
    const std::vector<std::string>* effect_lines(dev_game_language::Language l) const{
        const Translation* t=translation(l);
        if(t && !t->effects.empty() && t->effects.size()==effects.size())return &t->effects;
        return effects.empty()?nullptr:&effects;
    }
    bool parse(const uint8_t* p,size_t n){
        spanish=Translation{};french=Translation{};
        words=viewer_words::Store{};
        forbidden.clear();privilege.clear();effects.clear();icons=viewer_shop::ItemIcons{};page_art=viewer_shop::PageArt{};page_bg=viewer_shop::PageBackground{};
        font=Font{};judge=JudgeArt{};jobs_portraits={};pictures=dev_game_language::Language::english;
        const uint8_t* fi=nullptr;const uint8_t* fc=nullptr;const uint8_t* fw=nullptr;const uint8_t* jb=nullptr;const uint8_t* jp=nullptr;
        size_t fi_n=0,fc_n=0,fw_n=0,jb_n=0,jp_n=0;
        const uint8_t* icon_data=nullptr;const uint8_t* icon_pal=nullptr;size_t icon_n=0,pal_n=0;
        const uint8_t* art_data=nullptr;const uint8_t* art_pal=nullptr;size_t art_n=0,art_pal_n=0;
        const uint8_t* bg_t=nullptr;const uint8_t* bg_m=nullptr;const uint8_t* bg_p=nullptr;size_t bg_tn=0,bg_mn=0,bg_pn=0;
        auto u16=[&](size_t o){return static_cast<unsigned>(p[o]|p[o+1]<<8);};
        auto u32=[&](size_t o){return static_cast<size_t>(u16(o)|static_cast<size_t>(u16(o+2))<<16);};
        if(!p || n<8 || std::memcmp(p,"IVWA",4)!=0 || u16(4)!=1)return false;
        size_t o=8;
        for(unsigned s=0;s<u16(6) && o+8<=n;++s){
            const size_t len=u32(o+4),body=o+8;
            if(body+len>n)return false;
            if(std::memcmp(p+o,"FACE",4)==0)jobs_portraits.set(p+body,len);
            if(std::memcmp(p+o,"ICON",4)==0){icon_data=p+body;icon_n=len;}
            if(std::memcmp(p+o,"ICPL",4)==0){icon_pal=p+body;pal_n=len;}
            if(std::memcmp(p+o,"UIOB",4)==0){art_data=p+body;art_n=len;}
            if(std::memcmp(p+o,"UIOP",4)==0){art_pal=p+body;art_pal_n=len;}
            if(std::memcmp(p+o,"UIBT",4)==0){bg_t=p+body;bg_tn=len;}
            if(std::memcmp(p+o,"UIBM",4)==0){bg_m=p+body;bg_mn=len;}
            if(std::memcmp(p+o,"UIBP",4)==0){bg_p=p+body;bg_pn=len;}
            if(std::memcmp(p+o,"FNTI",4)==0){fi=p+body;fi_n=len;}
            if(std::memcmp(p+o,"FNTC",4)==0){fc=p+body;fc_n=len;}
            if(std::memcmp(p+o,"FNTW",4)==0){fw=p+body;fw_n=len;}
            if(std::memcmp(p+o,"JDGB",4)==0){jb=p+body;jb_n=len;}
            if(std::memcmp(p+o,"JDGP",4)==0){jp=p+body;jp_n=len;}
            std::vector<std::string>* list=std::memcmp(p+o,"LAWF",4)==0?&forbidden:std::memcmp(p+o,"LAWP",4)==0?&privilege:
                                           std::memcmp(p+o,"EQFX",4)==0?&effects:nullptr;
            if(p[o+3]=='2' || p[o+3]=='3'){
                Translation& t=p[o+3]=='2'?spanish:french;
                if(std::memcmp(p+o,"MVP",3)==0)t.mvp_plate.assign(p+body,p+body+len);
                if(std::memcmp(p+o,"UIW",3)==0)t.page_words.assign(p+body,p+body+len);
                list=std::memcmp(p+o,"LAF",3)==0?&t.forbidden:std::memcmp(p+o,"LAP",3)==0?&t.privilege:
                     std::memcmp(p+o,"LBL",3)==0?&t.labels:std::memcmp(p+o,"EQF",3)==0?&t.effects:nullptr;
                if(std::memcmp(p+o,"WRD",3)==0)list=p[o+3]=='2'?&words.spanish_file:&words.french_file;
            }
            if(list && len>=2){
                const unsigned count=u16(body);size_t q=body+2;
                for(unsigned k=0;k<count;++k){
                    if(q+2>body+len)return false;
                    const size_t l=u16(q);q+=2;
                    if(q+l>body+len)return false;
                    list->emplace_back(reinterpret_cast<const char*>(p+q),l);q+=l;
                }
            }
            o=body+len;
        }
        if(icon_data && icon_pal)icons.set(icon_data,icon_n,icon_pal,pal_n);
        if(art_data && art_pal)page_art.set(art_data,art_n,art_pal,art_pal_n);
        if(bg_t && bg_m && bg_p)page_bg.set(bg_t,bg_tn,bg_m,bg_mn,bg_p,bg_pn);
        if(fi && fc && fw)font.set(fi,fi_n,fc,fc_n,fw,fw_n);
        if(jb && jp)judge.set(jb,jb_n,jp,jp_n);
        return ok();
    }
    bool load(const char* path){
        if(!path || !*path)return false;
        FILE* f=nullptr;
#ifdef _WIN32
        if(fopen_s(&f,path,"rb"))f=nullptr;
#else
        f=std::fopen(path,"rb");
#endif
        if(!f)return false;
        std::vector<uint8_t> data;uint8_t buf[4096];size_t got;
        while((got=std::fread(buf,1,sizeof buf,f))>0){
            if(data.size()+got>(4u<<20)){std::fclose(f);return false;}
            data.insert(data.end(),buf,buf+got);
        }
        std::fclose(f);
        return parse(data.data(),data.size());
    }
};

// ---- text ------------------------------------------------------------------------
// Panel characters beyond ASCII: arrows and comparison signs as control bytes,
// inline element icons as 0x10 + element (1 fire .. 8 dark, the shop's order).
constexpr char ch_up=viewer_shop::symbol_up,ch_down=viewer_shop::symbol_down,ch_le=viewer_shop::symbol_le,ch_ge=viewer_shop::symbol_ge;
// Game text bytes -> panel characters. CB nn = inline icon (1x = element x),
// C0 = new line (a space here), other C1+ codes take one argument byte.
inline void decode(const Ram& r,uint32_t charset,const uint8_t* s,size_t n,char* out,int cap){
    int k=0;
    for(size_t i=0;i<n && k<cap-1;++i){
        const uint8_t b=s[i];
        if(!b)break;
        if(b>=0xC0){
            const uint8_t arg=i+1<n?s[i+1]:0;++i;
            if(b==0xC0)out[k++]=' ';
            else if(b==0xCB && arg>=0x11 && arg<=0x18)out[k++]=static_cast<char>(arg); // icon 0x11..0x18 = element 1..8
            continue;
        }
        out[k++]=viewer_shop::charset_char(r,charset,b);
    }
    while(k>0 && out[k-1]==' ')--k;
    out[k]=0;
}
inline bool is_icon(char c){return c>=0x11 && c<=0x18;}

// ---- the battle's state ------------------------------------------------------------
struct State {
    bool ok=false;
    int forbidden=0,privilege=0;
    char objective[text_cap]{},law[text_cap]{},grant[text_cap]{};
    char law_label[label_cap]="FORBIDDEN",grant_label[label_cap]="PRIVILEGE";
    uint64_t key=0;
};
inline bool text_group(const Ram& r,uint32_t g){
    if(!g || (g&1u) || !r.ok(g,12))return false;
    const unsigned count=r.u16(g);
    return count>=1 && count<=4000 && r.u32(g+6)==2u+10u*count && r.ok(g,2u+10u*count);
}
// `seen`: the objective read from the DS upper screen (ScreenLine). It wins as soon as there is one: the text's place in
// memory is used again during a battle and could hold another text that looks just as valid. Memory only before that.
inline State read(const Ram& r,uint32_t charset,const Assets& a,const std::string& seen={}){
    State s;
    if(!r.p || !a.ok())return s;
    const uint32_t g=r.u32(objective_ptr_addr);
    const bool group=seen.empty() && text_group(r,g);
    const uint32_t len=group?r.u32(g+2):0,off=group?r.u32(g+6):0;
    const bool held=len && len<=256 && r.ok(g+off,len);
    if(!held && seen.empty())return s;
    s.forbidden=r.u8(forbidden_addr);s.privilege=r.u8(privilege_addr);
    if(s.forbidden>=forbidden_count || s.privilege>=privilege_count)return s;
    if(held)decode(r,charset,r.at(g+off),len,s.objective,text_cap);
    else std::snprintf(s.objective,sizeof s.objective,"%s",seen.c_str());
    const Translation* t=a.translation(dev_game_language::read(r.p));
    if(t && !t->laws_ok())t=nullptr; // an older file: everything English
    if(t){
        std::snprintf(s.law_label,sizeof s.law_label,"%s",t->labels[0].c_str());
        std::snprintf(s.grant_label,sizeof s.grant_label,"%s",t->labels[1].c_str());
    }
    const std::string& f=(t?t->forbidden:a.forbidden)[static_cast<size_t>(s.forbidden)];
    decode(r,charset,reinterpret_cast<const uint8_t*>(f.data()),f.size(),s.law,text_cap);
    if(s.privilege){
        const std::string& p=(t?t->privilege:a.privilege)[static_cast<size_t>(s.privilege)];
        decode(r,charset,reinterpret_cast<const uint8_t*>(p.data()),p.size(),s.grant,text_cap);
    }
    uint64_t k=1469598103934665603ull;
    for(const char* text:{s.objective,s.law,s.grant}){
        for(;*text;++text){
            k^=static_cast<uint8_t>(*text);
            k*=1099511628211ull;
        }
    }
    s.key=k^static_cast<uint64_t>(s.forbidden)<<8^static_cast<uint64_t>(s.privilege)<<16;
    s.ok=s.objective[0]!=0;
    return s;
}

// ---- drawing ------------------------------------------------------------------------
// Colours sampled from the game's law header (966-82 captures, three battles): the X / O marks.
constexpr uint32_t c_paper_light=0xf3d382,c_mark_shade=0xb29a59;

// Newly drawn marks (DS pixels). '#' = mark, '+' = its shade.
constexpr const char* x_mark[11]={"##.......##","###.....###",".###...###.","..###.###..","...#####...","....###....",
                                  "...#####...","..###.###..",".###...###.","###.....###","##.......##"};
constexpr const char* o_mark[11]={"...#####...","..#######..",".###...###.","###.....###","##.......##","##.......##",
                                  "##.......##","###.....###",".###...###.","..#######..","...#####..."};
// Extra glyphs (5x7) for the law text: arrows and comparisons.
struct Extra {char c;const char* row[7];};
constexpr Extra extra[]={
    {ch_up,  {"..#..",".###.","#.#.#","..#..","..#..","..#..","..#.."}},
    {ch_down,{"..#..","..#..","..#..","..#..","#.#.#",".###.","..#.."}},
    {ch_le,  {"...#.","..#..",".#...","..#..","...#.",".....",".####"}},
    {ch_ge,  {".#...","..#..","...#.","..#..",".#...",".....","####."}},
    {'<',    {".....","...#.","..#..",".#...","..#..","...#.","....."}},
    {'>',    {".....",".#...","..#..","...#.","..#..",".#...","....."}},
    {',',    {".....",".....",".....",".....","..##.","...#.","..#.."}},
    {'\'',   {"..#..","..#..",".#...",".....",".....",".....","....."}},
};

struct Painter {
    uint32_t* out;int pw,ph;
    void put(int x,int y,uint32_t v) const{if(x>=0 && y>=0 && x<pw && y<ph)out[y*pw+x]=v;}
    void box(int x,int y,int w,int h,uint32_t v) const{for(int j=y;j<y+h;++j)for(int i=x;i<x+w;++i)put(i,j,v);}
    void mark(const char* const* rows,int n,int x,int y,uint32_t ink,uint32_t shade) const{
        for(int j=0;j<n;++j)for(int i=0;rows[j][i];++i)if(rows[j][i]=='#')put(x+i+1,y+j+1,shade);
        for(int j=0;j<n;++j)for(int i=0;rows[j][i];++i)if(rows[j][i]=='#')put(x+i,y+j,ink);
    }
    // One character: element icon, extra glyph or the shared font. Returns its width.
    int glyph(int x,int y,char c,uint32_t ink,uint32_t shadow,bool draw) const{
        if(is_icon(c)){
            const viewer_shop::Icon& ic=viewer_shop::element_icon[c-0x10];
            if(draw)for(int j=0;j<7;++j)for(int i=0;ic.row[j][i];++i){
                const char p=ic.row[j][i];
                if(p!='.')put(x+i,y+j,p=='a'?ic.a:p=='b'?ic.b:ic.c);
            }
            return 7;
        }
        for(const Extra& e:extra)if(e.c==c){
            if(draw)for(int pass=0;pass<2;++pass)for(int j=0;j<7;++j)for(int i=0;e.row[j][i];++i)
                if(e.row[j][i]=='#')put(x+i+(pass?0:1),y+j+(pass?0:1),pass?ink:shadow);
            return 5;
        }
        const viewer_shop::Glyph* g=viewer_shop::glyph(c);
        if(draw)for(int pass=0;pass<2;++pass)for(int j=0;j<7 && g && g->row[j];++j)for(int i=0;g->row[j][i];++i)
            if(g->row[j][i]=='#')put(x+i+(pass?0:1),y+j+(pass?0:1),pass?ink:shadow);
        return viewer_shop::glyph_w(g);
    }
    void text(int x,int y,const char* s,uint32_t ink,uint32_t shadow,int right) const{
        for(;s && *s;++s){
            const int w=glyph(x,y,*s,ink,shadow,false);
            if(x+w>right){put(x,y+6,ink);break;}
            glyph(x,y,*s,ink,shadow,true);x+=w+1;
        }
    }
};
// The card's labels in the shared pixel font. One letter more, for the card only: E with a grave accent
// (French), as the game's own label does it: the accent on the free row above the letters, a blank row,
// then an E one row shorter, so all letters stand on the same line. Elsewhere that font has no free row
// above the letters, so there the letter stays a plain E. Rows here start one row above the letters.
constexpr const char* label_e_grave[8]={".##..",".....","#####","#....","####.","#....","#....","#####"};
inline void draw_label(const Painter& p,int x,int y,const char* text,uint32_t c){
    for(;*text;++text){
        const viewer_shop::Glyph* g=viewer_shop::glyph(*text);
        const bool grave=*text=='\xC8';
        const char* const* rows=grave?label_e_grave:g?g->row:nullptr;
        const int n=grave?8:7,top=grave?y-1:y;
        for(int j=0;j<n && rows && rows[j];++j)for(int i=0;rows[j][i];++i)if(rows[j][i]=='#')p.put(x+i,top+j,c);
        x+=viewer_shop::glyph_w(g)+1;
    }
}
// ---- the Judge card (v0.4, owner: option 2) -----------------------------------------
// The game's own law header (DS upper screen rows 0..65) as one rounded card, trimmed to its content
// (the empty paper between the text and the Judge left out), drawn at the battlefield's scale by
// the window. Rows, colours and text places measured on the header (Galerria Deep, 966-83): bar
// rows 0..15 and its dark edge 16..17; FORBIDDEN strip 18..23, its paper 24..39, rule 40..41;
// PRIVILEGE strip 42..47, paper 48..63, rule 64..65. Text in the game's font at the game's places
// and colours (objective 32,0; law 40,24; privilege 40,48; fitted with no pixel off). Newly drawn
// here: the rounded outline, the "!" tab, the FORBIDDEN / PRIVILEGE labels (shared pixel font)
// and the X / O marks. The Judge is the game's sprite (asset file). Pixels left `card_clear` are
// not drawn (the rounded corners), so the battlefield shows there.
constexpr uint32_t card_clear=0xff000000u;
constexpr uint32_t k_bar=0xb23028,k_bar_edge=0x822818,k_strip=0xebd38a,k_paper=0xdbc371,k_rule=0xcbaa59,k_tab=0x922818,
                   k_bang=0xfbcb49,k_bang_shade=0xc37130,k_outline=0x3c1c1c,k_ring=0xe3c379,k_disc=0xe3cb79,
                   k_label_forbid=0xba5951,k_label_grant=0x69828a;
struct Ink {uint32_t outline,shadow,ink;};
constexpr Ink ink_objective{0x712010,0x712010,0xe3c379},ink_law{0xc3aa61,0xcb7151,0x8a0800},ink_grant{0xc3aa61,0x69928a,0x004151};
constexpr int card_text_x=40,card_judge_r=19;
// Newly drawn "!" for the tab (slanted, as the game's), '#' = mark.
constexpr const char* card_bang[13]={"....##.","...###.","...###.","..###..","..###..","..##...",".###...",".##....",".##....",".#.....",".......","##.....","##....."};
// A panel character in the game's font (which has the percent sign and the angle brackets only in their wide form).
inline uint32_t codepoint(char c){
    const uint8_t u=static_cast<uint8_t>(c);
    for(const viewer_shop::PanelByte& p:viewer_shop::panel_bytes)if(p.byte==u)return p.cp;
    return u;
}
// Text in the game's font: outlines, then shadows, then ink over the whole line, as the game layers
// them. Element icons stay the shared 7-pixel icons. Returns the end x.
inline int card_text(const Painter& p,const Font& f,int x,int y,const char* s,const Ink& k,int right){
    int end=x;
    for(int pass=1;pass<=3;++pass){
        int cx=x;
        for(const char* c=s;c && *c;++c){
            if(is_icon(*c)){if(cx+7>right)break;if(pass==3)p.glyph(cx,y+5,*c,0,0,true);cx+=8;continue;}
            const int i=f.index(codepoint(*c)),adv=f.advance(i<0?0:i);
            if(cx+adv>right)break;
            if(i>=0)for(int gy=0;gy<16;++gy)for(int gx=0;gx<16;++gx)
                if(f.level(i,gx,gy)==pass)p.put(cx+gx,y+gy,pass==3?k.ink:pass==2?k.shadow:k.outline);
            cx+=adv;
        }
        end=cx;
    }
    return end;
}
// The objective as the DS upper screen shows it. The game reads the text once, to draw that bar, and some battles then use
// its memory for something else (Asp from the first turn on, the final battle after its opening), so the Judge card had
// nothing to say there. The bar itself stays, drawn in the game's font at 32,0: read back glyph by glyph, every ink pixel
// must fit (like card_text, the other way round). Only when the bar changes; a dimmed or covered bar changes nothing.
struct ScreenLine {
    std::string text;
    void reset(){text.clear();key_=0;}
    void update(const uint32_t* upper,const Font& f){
        if(!upper || !f.ok())return;
        const auto px=[&](int x,int y){return upper[y*256+x]&0xffffffu;};
        const bool teal=viewer_hud::close_to(px(250,1),0x30928au,10); // the page after a broken law (dev_window_broken_law.hpp)
        for(const auto& [x,y]:{std::pair{31,1},std::pair{140,1},std::pair{250,1},std::pair{250,14}}) // the bar in full light
            if(!viewer_hud::close_to(px(x,y),teal?0x30928au:k_bar,10))return;
        std::array<uint16_t,256> ink{};uint64_t k=1469598103934665603ull;int end=0; // one bit per row
        for(int x=first_x;x<252;++x){
            for(int y=0;y<16;++y)if(viewer_hud::close_to(px(x,y),teal?0xaaba9au:0xe3c379u,10))ink[static_cast<size_t>(x)]|=static_cast<uint16_t>(1u<<y);
            if(ink[static_cast<size_t>(x)])end=x+1;
            k=(k^ink[static_cast<size_t>(x)])*1099511628211ull;}
        if(!end || k==key_)return;
        key_=k;
        struct Glyph {char c;int advance;std::array<uint16_t,16> ink;};
        std::vector<Glyph> glyphs;
        for(int c=32;c<256;++c){
            if(is_icon(static_cast<char>(c)))continue;
            const int i=f.index(codepoint(static_cast<char>(c)));if(i<0 || f.advance(i)<=0)continue;
            Glyph g{static_cast<char>(c),std::min(16,f.advance(i)),{}};bool any=false;
            for(int x=0;x<16;++x)for(int y=0;y<16;++y)if(f.level(i,x,y)==3){g.ink[static_cast<size_t>(x)]|=static_cast<uint16_t>(1u<<y);any=true;}
            if(any || c==' ')glyphs.push_back(g);
        }
        std::string out;std::array<bool,256> dead{};
        const auto fit=[&](const auto& self,int x)->bool{
            if(x>=end)return true;
            if(dead[static_cast<size_t>(x)] || static_cast<int>(out.size())>=text_cap-1)return false;
            for(const Glyph& g:glyphs){
                bool same=true;for(int i=0;i<g.advance && same;++i)same=x+i<256 && ink[static_cast<size_t>(x+i)]==g.ink[static_cast<size_t>(i)];
                if(!same)continue;
                out.push_back(g.c);if(self(self,x+g.advance))return true;
                out.pop_back();}
            dead[static_cast<size_t>(x)]=true;return false;
        };
        if(fit(fit,first_x) && !out.empty() && out[0]!=' '){while(!out.empty() && out.back()==' ')out.pop_back();text=out;}
    }
private:
    static constexpr int first_x=32;
    uint64_t key_=0;
};
// The card's corners as on the game's UNIT MENU card (owner: some corners sharper, some rounder): a 1-px
// notch at the top, the 5-px diagonal at the bottom. It rests below the Judge button, away from the
// screen's edge, so it keeps its frame on all four sides.
inline dev_ui_fade::Shape card_shape(int w,int h){
    dev_ui_fade::Shape s;s.w=w;s.h=h;
    s.tl=s.tr=dev_ui_fade::Corner::notch;s.bl=s.br=dev_ui_fade::Corner::chamfer;return s;
}
inline bool card_inside(int x,int y,int w,int h){return dev_ui_fade::shape_inside(card_shape(w,h),x,y,0);}
inline int card_text_width(const Font& f,const char* s){
    int w=0;
    for(;s && *s;++s)w+=is_icon(*s)?8:f.advance(std::max(0,f.index(codepoint(*s))));
    return w;
}
// The rows' text ends this far from the card's right edge: the Judge's disc and the paper round it.
constexpr int card_right_part=(card_judge_r+3)+card_judge_r+2;
// The card is the DS header with its empty paper left out. The DS keeps every law on one row (the paper there is free from x 40
// to the disc at x 214, the longest Spanish law ends at x 201), so for a long line less paper is left out: the
// card is `base` wide, or wider by what the line needs (161 px, the longest, needs 22). English laws all fit `base`; the
// objective in the bar above can be longer (the sky pirates' ends at x 236; the DS bar has room up to x 252).
constexpr int card_extra_max=22,card_goal_x=32,card_goal_end=4,card_goal_extra=34;
inline int card_width(const State& s,const Assets& a,int base){
    if(!s.ok || !a.font.ok())return base;
    const int text=std::max(card_text_width(a.font,s.law),card_text_width(a.font,s.grant));
    const int goal=card_goal_x+card_text_width(a.font,s.objective)+card_goal_end;
    return std::max(std::clamp(card_text_x+text+card_right_part,base,base+card_extra_max),std::min(goal,base+card_goal_extra));
}
inline void render_card(const State& s,const Assets& a,uint32_t* out,int w,int h){
    if(!out || w<=0 || h<=0)return;
    const Painter p{out,w,h};
    p.box(0,0,w,h,card_clear);
    auto row_colour=[&](int y){
        return y<16?k_bar:y<18?k_bar_edge:y<24?k_strip:y<40?k_paper:y<42?k_rule:y<48?k_strip:y<64?k_paper:k_rule;
    };
    for(int y=0;y<h;++y)for(int x=0;x<w;++x)if(card_inside(x,y,w,h))p.put(x,y,row_colour(y));
    // The bar bulges down under the "!" tab, the tab itself a dark disc running off the corner.
    for(int x=0;x<26;++x){
        const double t=x/26.0;const int yb=17+static_cast<int>(6.0*std::sqrt(std::max(0.0,1.0-t*t)));
        for(int y=16;y<yb+2 && y<h;++y)if(card_inside(x,y,w,h))p.put(x,y,y<yb?k_bar:k_bar_edge);
    }
    for(int y=0;y<21;++y)for(int x=0;x<24;++x){
        const int dx=x-10,dy=y-6;
        if(dx*dx+dy*dy<=13*13 && card_inside(x,y,w,h))p.put(x,y,k_tab);
    }
    for(int j=0;j<13;++j)for(int i=0;card_bang[j][i];++i)if(card_bang[j][i]=='#'){p.put(8+i,4+j,k_bang_shade);p.put(7+i,3+j,k_bang);}
    // The Judge in a light disc at the right, over the rows (as the game's medallion).
    const int jx=w-card_judge_r-3,jy=39;
    for(int y=jy-card_judge_r;y<=jy+card_judge_r;++y)for(int x=jx-card_judge_r;x<=jx+card_judge_r;++x){
        const int d=(x-jx)*(x-jx)+(y-jy)*(y-jy);
        if(y>=18 && d<=card_judge_r*card_judge_r && card_inside(x,y,w,h))p.put(x,y,d>=(card_judge_r-2)*(card_judge_r-2)?k_ring:k_disc);
    }
    if(a.judge.ok())for(int y=0;y<JudgeArt::h;++y)for(int x=0;x<JudgeArt::w;++x){
        const int c=a.judge.at(x,y);
        if(c)p.put(jx-16+x,jy-20+y,a.judge.rgb[static_cast<size_t>(c)]);
    }
    // The game's soft edge (owner) on the card's paper and bar, in their own colours.
    auto inside=[&](int x,int y,int k){return dev_ui_fade::shape_inside(card_shape(w,h),x,y,k);};
    dev_ui_fade::apply(out,w,h,k_paper,k_strip,1,inside);
    dev_ui_fade::apply(out,w,h,k_bar,dev_ui_fade::light_of(k_bar),1,inside);
    // Outline (newly drawn, the game's dark panel edge), following the rounded corners.
    for(int y=0;y<h;++y)for(int x=0;x<w;++x)
        if(card_inside(x,y,w,h) && (!card_inside(x-1,y,w,h) || !card_inside(x+1,y,w,h) || !card_inside(x,y-1,w,h) || !card_inside(x,y+1,w,h)))p.put(x,y,k_outline);
    // Text: the game's font at the game's places.
    const int text_right=w-card_right_part;
    if(a.font.ok())card_text(p,a.font,card_goal_x,0,s.objective,ink_objective,w-card_goal_end);
    draw_label(p,26,19,s.law_label,k_label_forbid); // rows 19.., as the game's label (owner: room under the bar)
    p.mark(x_mark,11,22,27,c_paper_light,c_mark_shade);
    if(a.font.ok())card_text(p,a.font,card_text_x,24,s.law,ink_law,text_right);
    if(s.grant[0]){
        draw_label(p,26,43,s.grant_label,k_label_grant);
        p.mark(o_mark,11,22,51,c_paper_light,c_mark_shade);
        if(a.font.ok())card_text(p,a.font,card_text_x,48,s.grant,ink_grant,text_right);
    }
}

// ---- the privilege-menu tab (v0.4.3 gap 6, owner choice B, Dec 8) --------------------------
// Before a battle the game's "Select a clan privilege." list sits in the middle of the 16:9 field and
// the Judge card (222 DS px) does not fit beside it (about 88 DS px free on the right). The same
// objective and Forbidden law restacked as a narrow tab: the card's rows, colours, font, marks,
// corners and soft edge, the text wrapped at spaces (a long objective such as "Defeat the Lord of
// the Flowsand!" takes two lines). No Judge medallion and no privilege row (it is being chosen).
// The paper grows with the law: up to three lines in English ("Targeting Adjacent Units"), four in Spanish.
constexpr int tab_w=100,tab_lines=4,tab_goal_x=28,tab_goal_lines=4;
constexpr int tab_text_margin=3;      // free columns between a line of text and the tab's right edge
constexpr int tab_mark_to_text=18;    // from the left edge of the cross to the law's first letter
// Greedy wrap into at most `lines` lines of at most `width` px, at spaces and after a hyphen ("non-elemental"); the last
// line keeps the rest (card_text cuts it at the edge). Always at least one line.
inline std::vector<std::string> wrap_text(const Font& font, const char* text, int width, int lines) {
    std::vector<std::string> wrapped(1);
    bool needs_space = false;
    for (const char* at = text; at && *at;) {
        const char* end = at;
        while (*end && *end != ' ' && *end != '-') {
            ++end;
        }
        if (*end == '-') {
            ++end;
        }
        const std::string word(at, end);
        std::string& line = wrapped.back();
        const std::string joined = needs_space ? line + " " + word : line + word;
        const bool is_last_line = static_cast<int>(wrapped.size()) >= lines;
        if (line.empty() || is_last_line || card_text_width(font, joined.c_str()) <= width) {
            line = joined;
        } else {
            wrapped.push_back(word);
        }
        needs_space = *end == ' ';
        at = needs_space ? end + 1 : end;
    }
    return wrapped;
}
struct TabRows {
    std::vector<std::string> goal;
    std::vector<std::string> law;
    int law_x = card_text_x;
    int bar = 0;
    int strip = 0;
    int paper = 0;
    int rule = 0;
    int h = 0;
};
// A single word can be wider than the column under FORBIDDEN ("Rapprochements", "convencionales"). The law and its cross
// then begin further left, where the paper is empty.
inline int tab_law_x(const Font& font, const std::vector<std::string>& law, int tab_width) {
    int widest = 0;
    for (const std::string& line : law) {
        widest = std::max(widest, card_text_width(font, line.c_str()));
    }
    const int farthest_left = tab_mark_to_text + tab_text_margin;
    return std::clamp(tab_width - tab_text_margin - widest, farthest_left, card_text_x);
}
inline TabRows tab_rows(const State& s, const Assets& a, int w = tab_w) {
    constexpr int line_rows = 16;
    TabRows rows;
    rows.goal = wrap_text(a.font, s.objective, w - tab_text_margin - tab_goal_x, tab_goal_lines);
    rows.law = wrap_text(a.font, s.law, w - tab_text_margin - card_text_x, tab_lines);
    rows.law_x = tab_law_x(a.font, rows.law, w);
    rows.bar = line_rows * static_cast<int>(rows.goal.size());
    rows.strip = rows.bar + 2;
    rows.paper = rows.strip + 6;
    rows.rule = rows.paper + line_rows * static_cast<int>(rows.law.size());
    rows.h = rows.rule + 2;
    return rows;
}
inline int tab_height(const State& s,const Assets& a){return a.font.ok()?tab_rows(s,a).h:0;}
inline void render_tab(const State& s,const Assets& a,uint32_t* out,int w,int h){
    if(!out || w<=0 || h<=0 || !a.font.ok())return;
    const Painter p{out,w,h};
    p.box(0,0,w,h,card_clear);
    const TabRows t=tab_rows(s,a,w);
    auto row_colour=[&](int y){return y<t.bar?k_bar:y<t.strip?k_bar_edge:y<t.paper?k_strip:y<t.rule?k_paper:k_rule;};
    for(int y=0;y<h;++y)for(int x=0;x<w;++x)if(card_inside(x,y,w,h))p.put(x,y,row_colour(y));
    // The bar's bulge under the "!" tab and the tab itself, as on the card (one bar line lower per extra line).
    for(int x=0;x<26;++x){
        const double u=x/26.0;const int yb=t.bar+1+static_cast<int>(6.0*std::sqrt(std::max(0.0,1.0-u*u)));
        for(int y=t.bar;y<yb+2 && y<h;++y)if(card_inside(x,y,w,h))p.put(x,y,y<yb?k_bar:k_bar_edge);
    }
    for(int y=0;y<21;++y)for(int x=0;x<24;++x){
        const int dx=x-10,dy=y-6;
        if(dx*dx+dy*dy<=13*13 && card_inside(x,y,w,h))p.put(x,y,k_tab);
    }
    for(int j=0;j<13;++j)for(int i=0;card_bang[j][i];++i)if(card_bang[j][i]=='#'){p.put(8+i,4+j,k_bang_shade);p.put(7+i,3+j,k_bang);}
    auto inside=[&](int x,int y,int k){return dev_ui_fade::shape_inside(card_shape(w,h),x,y,k);};
    dev_ui_fade::apply(out,w,h,k_paper,k_strip,1,inside);
    dev_ui_fade::apply(out,w,h,k_bar,dev_ui_fade::light_of(k_bar),1,inside);
    for(int y=0;y<h;++y)for(int x=0;x<w;++x)
        if(card_inside(x,y,w,h) && (!card_inside(x-1,y,w,h) || !card_inside(x+1,y,w,h) || !card_inside(x,y-1,w,h) || !card_inside(x,y+1,w,h)))p.put(x,y,k_outline);
    for(size_t i=0;i<t.goal.size();++i)card_text(p,a.font,tab_goal_x,16*static_cast<int>(i),t.goal[i].c_str(),ink_objective,w-3);
    draw_label(p,26,t.strip+1,s.law_label,k_label_forbid); // the law's label, as on the card
    p.mark(x_mark,11,t.law_x-tab_mark_to_text,t.strip+9,c_paper_light,c_mark_shade);
    for(size_t i=0;i<t.law.size();++i)card_text(p,a.font,t.law_x,t.paper+16*static_cast<int>(i),t.law[i].c_str(),ink_law,w-3);
}

} // namespace viewer_law
