#pragma once
/* Widescreen Judge panel: the battle's objective and law, newly drawn (owner backlog 2f).
 *
 * Presentation only. The DS upper screen shows the objective bar and the law
 * (FORBIDDEN / PRIVILEGE) under the Judge; in the 16:9 window this used to be a
 * cut-out of those 64 rows. This panel draws the same information as new art in
 * the game's own colours (sampled from the law header), with the shared pixel
 * font, newly drawn marks (the "!" disc, the X and O law marks) and the game's
 * inline element icons drawn as the shop panel's element icons.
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
#include "dev_jobs_portrait.hpp"
#include "dev_ui_fade.hpp"
#include "dev_window_hud.hpp" // the newly drawn Judge helm (viewer_hud::helm_art)

namespace viewer_law {

using viewer_shop::Ram;

constexpr uint32_t objective_ptr_addr=0x021264BCu,forbidden_addr=0x0212D9A6u,privilege_addr=0x0212D9A5u;
constexpr int forbidden_count=72,privilege_count=65;
constexpr int text_cap=48;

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
            const unsigned o=u32(2+4u*i);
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

struct Assets {
    viewer_jobs_portrait::Catalog jobs_portraits;
    std::vector<std::string> forbidden,privilege;
    Font font;JudgeArt judge; // v0.4 Judge card (optional: older files have neither)
    viewer_shop::ItemIcons icons; // 'ICON' + 'ICPL' (optional: older files have none)
    viewer_shop::PageArt page_art; // 'UIOB' + 'UIOP': the Unit Info page's sprites (optional)
    std::vector<std::string> effects; // 'EQFX': the equipment effect lines (optional; effect n = effects[n-1])
    bool ok() const{return static_cast<int>(forbidden.size())==forbidden_count && static_cast<int>(privilege.size())==privilege_count;}
    bool parse(const uint8_t* p,size_t n){
        forbidden.clear();privilege.clear();effects.clear();icons=viewer_shop::ItemIcons{};page_art=viewer_shop::PageArt{};
        font=Font{};judge=JudgeArt{};jobs_portraits={};
        const uint8_t* fi=nullptr;const uint8_t* fc=nullptr;const uint8_t* fw=nullptr;const uint8_t* jb=nullptr;const uint8_t* jp=nullptr;
        size_t fi_n=0,fc_n=0,fw_n=0,jb_n=0,jp_n=0;
        const uint8_t* icon_data=nullptr;const uint8_t* icon_pal=nullptr;size_t icon_n=0,pal_n=0;
        const uint8_t* art_data=nullptr;const uint8_t* art_pal=nullptr;size_t art_n=0,art_pal_n=0;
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
            if(std::memcmp(p+o,"FNTI",4)==0){fi=p+body;fi_n=len;}
            if(std::memcmp(p+o,"FNTC",4)==0){fc=p+body;fc_n=len;}
            if(std::memcmp(p+o,"FNTW",4)==0){fw=p+body;fw_n=len;}
            if(std::memcmp(p+o,"JDGB",4)==0){jb=p+body;jb_n=len;}
            if(std::memcmp(p+o,"JDGP",4)==0){jp=p+body;jp_n=len;}
            std::vector<std::string>* list=std::memcmp(p+o,"LAWF",4)==0?&forbidden:std::memcmp(p+o,"LAWP",4)==0?&privilege:
                                           std::memcmp(p+o,"EQFX",4)==0?&effects:nullptr;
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
constexpr char ch_up='\x01',ch_down='\x02',ch_le='\x03',ch_ge='\x04';
static_assert(ch_up==viewer_shop::symbol_up && ch_down==viewer_shop::symbol_down,
              "shop ability names use the card font's arrow codes");
inline char from_codepoint(uint32_t cp){
    if(cp>=0x20 && cp<0x7f)return static_cast<char>(cp);
    switch(cp){
    case 0x2191:return ch_up;case 0x2193:return ch_down;
    case 0xFF1C:return '<';case 0xFF1E:return '>';
    case 0x2264:return ch_le;case 0x2265:return ch_ge;
    case 0x2013:case 0x2014:return '-';
    default:return '?';
    }
}
// Code point of character `b` of the game's list (UTF-8; byte 1 = first character).
inline uint32_t charset_cp(const Ram& r,uint32_t charset,uint8_t b){
    if(b>=1 && b<=viewer_shop::charset_head_len)return static_cast<uint8_t>(viewer_shop::charset_head[b-1]);
    if(!charset || !b)return '?';
    uint32_t a=charset;int index=1;
    for(int guard=0;guard<1024 && r.ok(a,1);++guard){
        const uint8_t u=r.u8(a);
        if(!u)break;
        const int size=u<0x80?1:(u>>5)==6?2:(u>>4)==14?3:(u>>3)==30?4:1;
        if(index==b){
            if(size==1)return u;
            if(!r.ok(a,static_cast<uint32_t>(size)))return '?';
            uint32_t cp=u&(0x7Fu>>size);
            for(int k=1;k<size;++k)cp=cp<<6|(r.u8(a+static_cast<uint32_t>(k))&0x3Fu);
            return cp;
        }
        a+=static_cast<uint32_t>(size);++index;
    }
    return '?';
}
inline char panel_character(const Ram& r,uint32_t charset,uint8_t b){
    return from_codepoint(charset_cp(r,charset,b));
}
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
        out[k++]=panel_character(r,charset,b);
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
    uint64_t key=0;
};
inline bool text_group(const Ram& r,uint32_t g){
    if(!g || (g&1u) || !r.ok(g,12))return false;
    const unsigned count=r.u16(g);
    return count>=1 && count<=4000 && r.u32(g+6)==2u+10u*count && r.ok(g,2u+10u*count);
}
inline State read(const Ram& r,uint32_t charset,const Assets& a){
    State s;
    if(!r.p || !a.ok())return s;
    const uint32_t g=r.u32(objective_ptr_addr);
    if(!text_group(r,g))return s;
    const uint32_t len=r.u32(g+2),off=r.u32(g+6);
    if(!len || len>256 || !r.ok(g+off,len))return s;
    s.forbidden=r.u8(forbidden_addr);s.privilege=r.u8(privilege_addr);
    if(s.forbidden>=forbidden_count || s.privilege>=privilege_count)return s;
    decode(r,charset,r.at(g+off),len,s.objective,text_cap);
    const std::string& f=a.forbidden[static_cast<size_t>(s.forbidden)];
    decode(r,charset,reinterpret_cast<const uint8_t*>(f.data()),f.size(),s.law,text_cap);
    if(s.privilege){
        const std::string& p=a.privilege[static_cast<size_t>(s.privilege)];
        decode(r,charset,reinterpret_cast<const uint8_t*>(p.data()),p.size(),s.grant,text_cap);
    }
    uint64_t k=1469598103934665603ull;
    for(const char* t:{s.objective,s.law,s.grant})for(;*t;++t){k^=static_cast<uint8_t>(*t);k*=1099511628211ull;}
    s.key=k^static_cast<uint64_t>(s.forbidden)<<8^static_cast<uint64_t>(s.privilege)<<16;
    s.ok=s.objective[0]!=0;
    return s;
}

// ---- drawing ------------------------------------------------------------------------
// Colours sampled from the game's law header (966-82 captures, three battles).
constexpr uint32_t c_bar=0xb23028,c_bar_dark=0x712010,c_bar_text=0xe3c379,c_disc=0x922818,c_bang=0xfbcb49,
                   c_paper=0xdbc371,c_paper_light=0xf3d382,c_paper_shade=0xc3aa61,c_rule=0xcbaa59,c_edge=0x928241,
                   c_mark_shade=0xb29a59,c_forbid=0xba5951,c_forbid_dark=0x822818,c_law=0x8a0800,c_law_shadow=0xcb7151,
                   c_grant_label=0x69828a,c_grant=0x004151,c_grant_shadow=0x69928a,c_hint=0x7d6531;
constexpr int panel_w=216,panel_h=76;

// Newly drawn marks (DS pixels). '#' = mark, '+' = its shade.
constexpr const char* bang_disc[14]={"....######....","..##########..",".############.",".#####**#####.","######**######","######**######",
                                     "######**######","######**######","######**######","##############",".#####**#####.",".#####**#####.","..##########..","....######...."};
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
inline int text_width(const char* s){
    Painter p{nullptr,0,0};int w=0;
    for(;s && *s;++s)w+=p.glyph(0,0,*s,0,0,false)+1;
    return w;
}

// The whole panel at DS pixel scale (panel_w x panel_h).
inline void render(const State& s,uint32_t* out,int pw,int ph,const char* hint){
    if(!out || pw<=0 || ph<=0)return;
    const Painter p{out,pw,ph};
    p.box(0,0,pw,ph,c_edge);
    p.box(1,1,pw-2,ph-2,c_paper);
    // Objective bar with the "!" disc.
    p.box(1,1,pw-2,15,c_bar);p.box(1,14,pw-2,2,c_bar_dark);
    for(int j=0;j<14;++j)for(int i=0;bang_disc[j][i];++i){
        const char c=bang_disc[j][i];
        if(c=='#')p.put(3+i,1+j,c_disc);else if(c=='*')p.put(3+i,1+j,c_bang);
    }
    p.text(20,5,s.objective,c_bar_text,c_bar_dark,pw-4);
    // FORBIDDEN.
    p.box(2,17,pw-4,1,c_paper_light);
    p.mark(x_mark,11,6,21,c_paper_light,c_mark_shade);
    p.text(22,19,"FORBIDDEN",c_forbid,c_forbid_dark,pw-4);
    // The Judge: the viewer's newly drawn helm at double size in a cream medallion,
    // where the DS shows the Judge beside the law.
    const int jx=pw-36,jy=20,jr=15;
    for(int y=-jr;y<=jr;++y)for(int x=-jr;x<=jr;++x){
        const int d=x*x+y*y;
        if(d<=jr*jr)p.put(jx+jr+x,jy+jr+y,d>=(jr-2)*(jr-2)?c_paper_shade:c_paper_light);
    }
    for(int j=0;j<9;++j)for(int i=0;i<9;++i){
        const char c=viewer_hud::helm_art[j][i];
        const uint32_t v=c=='k'?viewer_hud::c_outline:c=='v'?viewer_hud::c_plume:c=='e'?viewer_hud::c_steel_light:c=='s'?viewer_hud::c_steel:0xffffffffu;
        if(v!=0xffffffffu)p.box(jx+jr-9+2*i,jy+jr-9+2*j,2,2,v);
    }
    const int text_right=jx-3;
    p.text(26,29,s.law,c_law,c_law_shadow,text_right);
    p.box(4,40,jx-6,1,c_rule);
    // PRIVILEGE (none: the row stays empty, as on the DS).
    if(s.grant[0]){
        p.mark(o_mark,11,6,45,c_paper_light,c_mark_shade);
        p.text(22,43,"PRIVILEGE",c_grant_label,c_paper_shade,pw-4);
        p.text(26,53,s.grant,c_grant,c_grant_shadow,text_right);
    }
    // Foot: how to close it (the game's font, quiet colour).
    p.box(4,64,pw-8,1,c_rule);
    if(hint)p.text((pw-text_width(hint))/2,67,hint,c_hint,c_paper_light,pw-4);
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
constexpr int card_radius=4,card_text_x=40,card_judge_r=19;
// Newly drawn "!" for the tab (slanted, as the game's), '#' = mark.
constexpr const char* card_bang[13]={"....##.","...###.","...###.","..###..","..###..","..##...",".###...",".##....",".##....",".#.....",".......","##.....","##....."};
inline uint32_t codepoint(char c){
    switch(c){case ch_up:return 0x2191u;case ch_down:return 0x2193u;case ch_le:return 0x2264u;case ch_ge:return 0x2265u;
    default:return static_cast<unsigned char>(c);}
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
// The card's corners as on the game's UNIT MENU card (owner: some corners sharper, some rounder): a 1-px
// notch at the top, the 5-px diagonal at the bottom. It rests below the Judge button, away from the
// screen's edge, so it keeps its frame on all four sides.
inline dev_ui_fade::Shape card_shape(int w,int h){
    dev_ui_fade::Shape s;s.w=w;s.h=h;
    s.tl=s.tr=dev_ui_fade::Corner::notch;s.bl=s.br=dev_ui_fade::Corner::chamfer;return s;
}
inline bool card_inside(int x,int y,int w,int h){return dev_ui_fade::shape_inside(card_shape(w,h),x,y,0);}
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
    const int text_right=jx-card_judge_r-2;
    if(a.font.ok())card_text(p,a.font,32,0,s.objective,ink_objective,w-4);
    auto label=[&](int x,int y,const char* t,uint32_t c){
        for(;*t;++t){const viewer_shop::Glyph* g=viewer_shop::glyph(*t);
            for(int j=0;j<7 && g && g->row[j];++j)for(int i=0;g->row[j][i];++i)if(g->row[j][i]=='#')p.put(x+i,y+j,c);
            x+=viewer_shop::glyph_w(g)+1;}
    };
    label(26,19,"FORBIDDEN",k_label_forbid); // rows 19.., as the game's label (owner: room under the bar)
    p.mark(x_mark,11,22,27,c_paper_light,c_mark_shade);
    if(a.font.ok())card_text(p,a.font,card_text_x,24,s.law,ink_law,text_right);
    if(s.grant[0]){
        label(26,43,"PRIVILEGE",k_label_grant);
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
constexpr int tab_w=100,tab_lines=2,tab_goal_x=28;
inline int card_text_width(const Font& f,const char* s){
    int w=0;
    for(;s && *s;++s)w+=is_icon(*s)?8:f.advance(std::max(0,f.index(codepoint(*s))));
    return w;
}
// Greedy wrap at spaces into at most `lines` lines of at most `width` px; the last line keeps the rest
// (card_text cuts it at the edge). Always at least one line.
inline std::vector<std::string> wrap_text(const Font& f,const char* s,int width,int lines){
    std::vector<std::string> out(1);
    for(const char* c=s;c && *c;){
        const char* e=c;while(*e && *e!=' ')++e;
        const std::string word(c,e);
        std::string& line=out.back();
        const std::string joined=line.empty()?word:line+" "+word;
        if(line.empty() || card_text_width(f,joined.c_str())<=width || static_cast<int>(out.size())>=lines)line=joined;
        else out.push_back(word);
        c=*e?e+1:e;
    }
    return out;
}
struct TabRows {std::vector<std::string> goal,law;int bar=0,strip=0,paper=0,rule=0,h=0;};
inline TabRows tab_rows(const State& s,const Assets& a,int w=tab_w){
    TabRows t;
    t.goal=wrap_text(a.font,s.objective,w-3-tab_goal_x,tab_lines);
    t.law=wrap_text(a.font,s.law,w-3-card_text_x,tab_lines);
    t.bar=16*static_cast<int>(t.goal.size());t.strip=t.bar+2;t.paper=t.strip+6;
    t.rule=t.paper+16*static_cast<int>(t.law.size());t.h=t.rule+2;
    return t;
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
    int lx=26; // FORBIDDEN in the shared pixel font, as on the card
    for(const char* c="FORBIDDEN";*c;++c){const viewer_shop::Glyph* g=viewer_shop::glyph(*c);
        for(int j=0;j<7 && g && g->row[j];++j)for(int i=0;g->row[j][i];++i)if(g->row[j][i]=='#')p.put(lx+i,t.strip+1+j,k_label_forbid);
        lx+=viewer_shop::glyph_w(g)+1;}
    p.mark(x_mark,11,22,t.strip+9,c_paper_light,c_mark_shade);
    for(size_t i=0;i<t.law.size();++i)card_text(p,a.font,card_text_x,t.paper+16*static_cast<int>(i),t.law[i].c_str(),ink_law,w-3);
}

} // namespace viewer_law
