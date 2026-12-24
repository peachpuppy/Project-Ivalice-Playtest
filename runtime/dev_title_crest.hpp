#pragma once
#include <algorithm>
#include <array>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <cstdint>

// Private preview artwork is supplied by its launcher. A missing or malformed
// pack leaves the ordinary title and every other screen available.
//
// Recognising the title (ws6, 2026-11-28): the game's title background has a
// moving light shimmer and fades in/out through black. An exact match of the
// six check pixels dropped the crest for ~100 frames at a time (961-74 window,
// frames 1340-1440: the old 4:3 title popped back in). Now: the fade level is
// estimated from the check pixels (median ratio to the stored colours), and the
// title counts as shown when at least 4 of the 6 pixels are within a small
// tolerance of the stored colour at that level and none is far off. The crest is drawn at the same
// fade level, so it fades with the game instead of popping in afterwards.
namespace title_crest {
constexpr int sample[]={32*256+52,68*256+117,81*256+235,158*256+16,169*256+229,102*256+192};
constexpr int full=256;     // fade level of a fully lit picture
constexpr int tolerance=14; // per colour channel, 8-bit: "close"
constexpr int shimmer=64;   // the shimmer moves at most two check pixels by up to ~45
inline int channel(uint32_t c,int k){return static_cast<int>((c>>(8*k))&255u);}
// Fade level 1..256 of the title on `lower`, or 0 when it is not the title.
inline int level(const uint32_t* lower,const std::array<uint32_t,6>& signature){
    std::array<int,6> ratio{};
    for(size_t i=0;i<signature.size();++i){
        int got=0,want=0;
        for(int k=0;k<3;++k){got+=channel(lower[sample[i]],k);want+=channel(signature[i],k);}
        ratio[i]=want?std::min(got*full/want,2*full):0;
    }
    std::array<int,6> sorted=ratio;std::sort(sorted.begin(),sorted.end());
    const int fade=std::min((sorted[2]+sorted[3])/2,full);
    if(fade<16)return 0; // (nearly) black: nothing to recognise
    // ws6 (961-90 log): the shimmer's peak moves one check pixel ~73 off (frames
    // 1040-1047 dropped the crest), so one far-off pixel is allowed; a dark
    // fade-in of another screen (save list, frames 2032-2035) matched a dim title,
    // so a close pixel must also keep the title's hue (green not below red).
    int close=0,off=0;
    for(size_t i=0;i<signature.size();++i){
        const uint32_t got=lower[sample[i]];
        int worst=0;
        for(int k=0;k<3;++k)worst=std::max(worst,std::abs(channel(got,k)-channel(signature[i],k)*fade/full));
        off+=worst>shimmer;
        const bool hue=channel(signature[i],1)<channel(signature[i],2) || channel(got,1)>=channel(got,2);
        close+=worst<=tolerance && hue;
    }
    return close>=4 && off<=1?fade:0;
}
inline uint32_t dim(uint32_t c,int fade){
    if(fade>=full)return c&0xffffffu;
    uint32_t out=0;
    for(int k=0;k<3;++k)out|=static_cast<uint32_t>(channel(c,k)*fade/full)<<(8*k);
    return out;
}
// The game's menu "paper" (where the crest shows through), tested on the colour
// before the fade so fading paper keeps showing the (faded) crest.
inline bool paper(uint32_t color,int fade){
    const auto lit=[&](int k){return std::min(255,channel(color,k)*full/std::max(fade,1));};
    const int red=lit(2),green=lit(1),blue=lit(0);
    return green>=50 && green<230 && green-red>=23 && green-red<=95 && green-blue>=-36 && green-blue<=60;
}

// ---- Widescreen title v3 (2026-11-29) ------------------------------------
// A v3 art file holds a 16:9 background + crest picture only. The game's own
// lower screen supplies the logo, lettering, menu, sword and copyright: every
// lower-screen pixel that is not crest "paper" is drawn on top at text_scale.
// The game's book shimmer is kept by moving its light (game pixel minus the
// unlit paper under it) onto the art's crest, which is registered to the
// game's stacked screens. The game's long selection bar is paper-coloured, so
// it drops out; one short glow is drawn behind the selected label instead.
// Colours are tested before the fade (unfade) so fading never changes a class.
// Measured on 24 headless title frames (966, Wood Village test save, 1300-1700).
constexpr int menu_rows[5][2]={{97,112},{112,128},{128,143},{143,158},{158,174}}; // DS y bands
constexpr int label_left=105, label_right=240; // label columns; the sword sits left of 105
constexpr int copyright_top=179;
inline uint32_t unfade(uint32_t c,int fade){
    if(fade>=full)return c&0xffffffu;
    uint32_t out=0;
    for(int k=0;k<3;++k)out|=static_cast<uint32_t>(std::min(255,channel(c,k)*full/std::max(fade,1)))<<(8*k);
    return out;
}
// Crest colours: the title's teal ramp, or the yellow-green light added to it
// by the shimmer and by the old selection bar.
inline bool paper_v3(uint32_t c){
    const int r=channel(c,2),g=channel(c,1),b=channel(c,0);
    const bool teal=g>=50 && g-r>=23 && g-r<=110 && g-b>=-36;
    const bool lit=g>=0xa0 && g>=r-8 && g-b>=0x18;
    const bool warm=g>=0x60 && g>=r && g-b>=0x18; // dark crest under the warm shimmer ring (olive)
    return teal || lit || warm;
}
// The copyright line's light blue-grey letters (blue above green) look like dark paper otherwise.
inline bool copyright_letter(uint32_t c){return channel(c,2)>=0x30 && channel(c,0)>=channel(c,1);}
// Warm light motes of the shimmer (never a menu colour outside the selected row).
inline bool sparkle(uint32_t c){return channel(c,2)>channel(c,1) && channel(c,1)>=0x90;}
// Fill colour of the selected label.
inline bool orange(uint32_t c){
    const int r=channel(c,2),g=channel(c,1),b=channel(c,0);
    return r>=0xd0 && g>0x50 && g<0xc0 && b<0x80;
}
} // namespace title_crest

// Per-frame state of the v3 title (portable: no window-system calls).
struct TitleWide {
    static constexpr int ds_w=256, ds_h=192;
    int w=0,h=0,text_x=0,text_y=0,text_scale=3;
    int crest_x=0,crest_y=0,crest_scale=0;           // art = crest + ds_stacked * scale, all x256
    std::vector<uint32_t> art,dimmed,frame;
    int dimmed_fade=-1;
    std::vector<uint8_t> text=std::vector<uint8_t>(ds_w*ds_h,0);        // 1 = drawn from the game
    std::vector<uint8_t> base=std::vector<uint8_t>(ds_w*ds_h*2*3,255);  // unlit paper, stacked screens
    std::vector<uint8_t> base_ok=std::vector<uint8_t>(ds_w*ds_h*2,0);
    std::vector<float> light=std::vector<float>(ds_w*ds_h*2*3,0.f);
    std::vector<uint8_t> mask=std::vector<uint8_t>(ds_w*ds_h*2,0);                  // scratch: light known here
    std::vector<float> sat=std::vector<float>(static_cast<size_t>(ds_w+1)*(ds_h*2+1)*4,0.f); // scratch: area sums
    std::vector<float> row_light=std::vector<float>(ds_w*3,0.f);                    // scratch: one art row
    std::vector<int> col_ix;std::vector<float> col_fx;                               // art column -> DS column
    int selected=-1,label_first=0,label_last=0;
    uint64_t ticks=0;
    static constexpr float light_gain=0.9f;
    bool valid()const{return w>0 && art.size()==static_cast<size_t>(w)*h;}
    void reset(){std::fill(base_ok.begin(),base_ok.end(),uint8_t{0});selected=-1;}
    // Header after the 4-byte magic: version, w, h, text x/y/scale, crest x/y/scale (x256), then 6 check values.
    bool parse(const std::vector<uint8_t>& file,std::array<uint32_t,6>& signature){
        const size_t head=4+9*4+6*4;
        if(file.size()<head || std::memcmp(file.data(),"IVT3",4)!=0)return false;
        int32_t v[9];std::memcpy(v,file.data()+4,sizeof(v));
        if(v[0]!=3 || v[1]<256 || v[1]>4096 || v[2]<192 || v[2]>4096 || v[5]<1 || v[5]>8 || v[8]<64)return false;
        if(v[3]<0 || v[4]<0 || v[3]>v[1]-ds_w*v[5] || v[4]>v[2]-ds_h*v[5])return false;
        if(file.size()!=head+static_cast<size_t>(v[1])*v[2]*4)return false;
        w=v[1];h=v[2];text_x=v[3];text_y=v[4];text_scale=v[5];crest_x=v[6];crest_y=v[7];crest_scale=v[8];
        std::memcpy(signature.data(),file.data()+4+9*4,6*4);
        art.resize(static_cast<size_t>(w)*h);std::memcpy(art.data(),file.data()+head,art.size()*4);
        for(auto& p:art)p&=0xffffffu;
        frame=art;dimmed=art;dimmed_fade=title_crest::full;
        col_ix.assign(static_cast<size_t>(w),-1);col_fx.assign(static_cast<size_t>(w),0.f);
        for(int x=0;x<w;++x){
            const float dx=(x*256.f-crest_x)/crest_scale;
            if(dx>=0.f && dx<ds_w-1){col_ix[static_cast<size_t>(x)]=static_cast<int>(dx);col_fx[static_cast<size_t>(x)]=dx-static_cast<int>(dx);}
        }
        return true;
    }
    // Lower-screen DS pixel under an art pixel (mouse taps on the menu), or false.
    bool to_ds(int ax,int ay,int& x,int& y)const{
        if(!valid() || ax<text_x || ay<text_y)return false;
        x=(ax-text_x)/text_scale;y=(ay-text_y)/text_scale;
        return x<ds_w && y<ds_h;
    }
    // Which lower-screen pixels are the game's own lettering/menu/sword/copyright,
    // which row is selected and where its label starts and ends (DS x, end exclusive).
    void classify(const uint32_t* lower,int fade){
        using namespace title_crest;
        int counts[5]{};
        for(int r=0;r<5;++r)for(int y=menu_rows[r][0];y<menu_rows[r][1];++y)for(int x=label_left;x<label_right;++x)
            counts[r]+=orange(unfade(lower[y*ds_w+x],fade));
        selected=-1;int best=7;
        for(int r=0;r<5;++r)if(counts[r]>best){best=counts[r];selected=r;}
        for(int y=0;y<ds_h;++y)for(int x=0;x<ds_w;++x){
            const uint32_t u=unfade(lower[y*ds_w+x],fade);
            bool paper=paper_v3(u);
            if(y>=copyright_top && paper && copyright_letter(u))paper=false;
            const bool band=in_selected_band(x,y);
            // Column 255 is an edge column, not lettering. (Before v0.4.7 the widescreen modes left it black.)
            text[static_cast<size_t>(y*ds_w+x)]=x<ds_w-1 && !paper && !(sparkle(u) && !band);
        }
        // The label: text columns from its first one on, letters at most 4 columns apart. Anything
        // further right in the row (shimmer specks, bits of the old bar) is not drawn.
        label_first=label_right;label_last=label_left;
        if(selected>=0){
            auto column=[&](int x){for(int y=menu_rows[selected][0];y<menu_rows[selected][1];++y)if(text[static_cast<size_t>(y*ds_w+x)])return true;return false;};
            int x=label_left;while(x<label_right && !column(x))++x;
            label_first=x;
            for(int gap=0;x<label_right && gap<=4;++x){if(column(x)){label_last=x+1;gap=0;}else ++gap;}
            for(int y=menu_rows[selected][0];y<menu_rows[selected][1];++y)
                for(int xx=std::max(label_last,label_left);xx<label_right;++xx)text[static_cast<size_t>(y*ds_w+xx)]=0;
        }
        if(label_last<=label_first)selected=-1;
    }
    bool in_selected_band(int x,int y)const{
        return selected>=0 && y>=title_crest::menu_rows[selected][0] && y<title_crest::menu_rows[selected][1] && x>=60 && x<title_crest::label_right;
    }
    // Shimmer light on both screens (stacked 256 x 384), unlit paper learned as a slowly rising minimum.
    void shimmer(const uint32_t* upper,const uint32_t* lower,int fade){
        using namespace title_crest;
        ++ticks;
        const bool relax=ticks%8==0, learn=fade>=192;
        for(int i=0;i<ds_w*ds_h*2;++i){
            const bool bottom=i>=ds_w*ds_h;
            const int j=bottom?i-ds_w*ds_h:i;
            const uint32_t u=unfade((bottom?lower:upper)[j],fade);
            const bool band=bottom && in_selected_band(j%ds_w,j/ds_w);
            const bool is_text=bottom && text[static_cast<size_t>(j)];
            const bool paper=paper_v3(u) && !is_text;
            uint8_t* b=&base[static_cast<size_t>(i)*3];
            if(relax && base_ok[i])for(int k=0;k<3;++k)b[k]=static_cast<uint8_t>(std::min(255,b[k]+1));
            if(paper && learn && !band){
                if(!base_ok[i]){for(int k=0;k<3;++k)b[k]=static_cast<uint8_t>(channel(u,k));base_ok[i]=1;}
                else for(int k=0;k<3;++k)b[k]=static_cast<uint8_t>(std::min<int>(b[k],channel(u,k)));
            }
            const bool lit=base_ok[i] && !band && !is_text;
            mask[static_cast<size_t>(i)]=lit;
            for(int k=0;k<3;++k)light[static_cast<size_t>(i)*3+k]=lit?static_cast<float>(std::max(0,channel(u,k)-b[k])):0.f;
        }
        // Holes (letters, the selected row) take the average light around them.
        constexpr int r=10;const int W=ds_w,H=ds_h*2;
        auto at=[&](int x,int y,int k)->float&{return sat[(static_cast<size_t>(y)*(W+1)+x)*4+k];};
        for(int y=0;y<H;++y)for(int x=0;x<W;++x)for(int k=0;k<4;++k){
            const size_t i=static_cast<size_t>(y*W+x);
            const float v=k<3?light[i*3+k]:static_cast<float>(mask[i]);
            at(x+1,y+1,k)=v+at(x,y+1,k)+at(x+1,y,k)-at(x,y,k);
        }
        for(int y=0;y<H;++y)for(int x=0;x<W;++x){
            const size_t i=static_cast<size_t>(y*W+x);
            if(mask[i])continue;
            const int x0=std::max(0,x-r),x1=std::min(W,x+r+1),y0=std::max(0,y-r),y1=std::min(H,y+r+1);
            auto sum=[&](int k){return at(x1,y1,k)-at(x0,y1,k)-at(x1,y0,k)+at(x0,y0,k);};
            const float n=sum(3);
            for(int k=0;k<3;++k)light[i*3+k]=n>0.5f?sum(k)/n:0.f;
        }
    }
    void compose(const uint32_t* upper,const uint32_t* lower,int fade){
        using namespace title_crest;
        if(!valid())return;
        if(fade!=dimmed_fade){for(size_t i=0;i<art.size();++i)dimmed[i]=dim(art[i],fade);dimmed_fade=fade;frame=dimmed;}
        classify(lower,fade);
        shimmer(upper,lower,fade);
        // Area this frame can touch: the crest over the stacked screens and the text block.
        const float s=crest_scale/256.f,cx=crest_x/256.f,cy=crest_y/256.f;
        const int x0=std::max(0,std::min(static_cast<int>(cx),text_x)),y0=std::max(0,std::min(static_cast<int>(cy),text_y));
        const int x1=std::min(w,std::max(static_cast<int>(cx+ds_w*s)+2,text_x+ds_w*text_scale));
        const int y1=std::min(h,std::max(static_cast<int>(cy+2*ds_h*s)+2,text_y+ds_h*text_scale));
        for(int y=y0;y<y1;++y)std::memcpy(&frame[static_cast<size_t>(y)*w+x0],&dimmed[static_cast<size_t>(y)*w+x0],static_cast<size_t>(x1-x0)*4);
        // 1) the game's shimmer light on the crest (rows interpolated once, then per-column tables)
        const float gain=light_gain*fade/full;
        for(int y=y0;y<y1;++y){
            const float dy=(y-cy)/s;
            if(dy<0.f || dy>=2*ds_h-1)continue;
            const int iy=static_cast<int>(dy);const float fy=dy-iy;
            const float* a=&light[static_cast<size_t>(iy)*ds_w*3];const float* b=a+ds_w*3;
            bool any=false;
            for(int i=0;i<ds_w*3;++i){row_light[static_cast<size_t>(i)]=(a[i]+(b[i]-a[i])*fy)*gain;any|=row_light[static_cast<size_t>(i)]>=0.5f;}
            if(!any)continue;
            uint32_t* out=&frame[static_cast<size_t>(y)*w];
            for(int x=x0;x<x1;++x){
                const int ix=col_ix[static_cast<size_t>(x)];
                if(ix<0)continue;
                const float fx=col_fx[static_cast<size_t>(x)];const float* l=&row_light[static_cast<size_t>(ix)*3];
                const int r=static_cast<int>(l[2]+(l[5]-l[2])*fx),g=static_cast<int>(l[1]+(l[4]-l[1])*fx),bl=static_cast<int>(l[0]+(l[3]-l[0])*fx);
                if((r|g|bl)==0)continue;
                const uint32_t c=out[x];
                out[x]=static_cast<uint32_t>(std::min(255,static_cast<int>(c>>16&255)+r))<<16|static_cast<uint32_t>(std::min(255,static_cast<int>(c>>8&255)+g))<<8
                      |static_cast<uint32_t>(std::min(255,static_cast<int>(c&255)+bl));
            }
        }
        // 2) one short soft yellow-green glow behind the selected label, fading just past its last letter
        if(selected>=0)glow(fade);
        // 3) the game's own lettering, menu, sword and copyright on top
        for(int y=0;y<ds_h;++y)for(int x=0;x<ds_w;++x){
            if(!text[static_cast<size_t>(y*ds_w+x)])continue;
            const uint32_t c=lower[y*ds_w+x]&0xffffffu;
            for(int j=0;j<text_scale;++j){
                uint32_t* row=&frame[static_cast<size_t>(text_y+y*text_scale+j)*w+text_x+x*text_scale];
                for(int i=0;i<text_scale;++i)row[i]=c;
            }
        }
    }
    // Glow geometry in DS units (anchored to the row and the label's measured width,
    // then mapped with the same transform as the text, so scaling cannot misalign it).
    float glow_alpha(float dsx,float dsy)const{
        if(selected<0)return 0.f;
        const float mid=(title_crest::menu_rows[selected][0]+title_crest::menu_rows[selected][1])*0.5f;
        const float first=static_cast<float>(label_first),last=static_cast<float>(label_last);
        const float d=std::fabs(dsy-mid);
        const float core_x=std::clamp((dsx-(first-3.f))/3.f,0.f,1.f)*std::clamp(1.f-(dsx-(last+8.f))/8.f,0.f,1.f);
        const float core_y=d<3.f?1.f:std::exp(-((d-3.f)/1.6f)*((d-3.f)/1.6f));
        const float halo_x=std::clamp((dsx-(first-8.f))/6.f,0.f,1.f)*std::clamp(1.f-(dsx-(last+8.f))/16.f,0.f,1.f);
        const float halo=halo_x*std::exp(-(d/6.f)*(d/6.f))*0.30f;
        return std::max(core_x*core_y*0.88f,halo);
    }
    void glow(int fade){
        const uint32_t color=title_crest::dim(0xecfca0u,fade); // soft yellow-green
        const float mid=(title_crest::menu_rows[selected][0]+title_crest::menu_rows[selected][1])*0.5f;
        const int gx0=std::max(0,text_x+(label_first-8)*text_scale),gx1=std::min(w,text_x+(label_last+25)*text_scale);
        const int gy0=std::max(0,text_y+static_cast<int>((mid-14.f)*text_scale)),gy1=std::min(h,text_y+static_cast<int>((mid+14.f)*text_scale));
        for(int y=gy0;y<gy1;++y)for(int x=gx0;x<gx1;++x){
            const float a=glow_alpha((x-text_x+0.5f)/text_scale,(y-text_y+0.5f)/text_scale);
            if(a<=0.f)continue;
            uint32_t& out=frame[static_cast<size_t>(y)*w+x];uint32_t sum=0;
            for(int k=0;k<3;++k){
                const int o=title_crest::channel(out,k),g=title_crest::channel(color,k);
                sum|=static_cast<uint32_t>(o+static_cast<int>((g-o)*a))<<(8*k);
            }
            out=sum;
        }
    }
};

struct TitleCrest {
    static constexpr int width=1024, height=576;   // legacy (v1/v2) art: the 4:3 menu at 3x in a 16:9 picture
    std::array<uint32_t,6> signature{};
    std::vector<uint32_t> art, frame;
    int fade=0, frame_fade=title_crest::full;
    TitleWide wide;      // v3 art (valid() when loaded)
    bool shown=false;    // title recognised on the last presented frame
    int missed=0;
    bool loaded()const{return !frame.empty() || wide.valid();}
    // Legacy file: 6 check values + 1024x576 BGRX. v3 file: "IVT3" header (TitleWide::parse).
    bool load_bytes(const std::vector<uint8_t>& file){
        art.clear();frame.clear();wide=TitleWide{};
        if(wide.parse(file,signature))return true;
        if(file.size()!=(signature.size()+static_cast<size_t>(width)*height)*4)return false;
        std::memcpy(signature.data(),file.data(),signature.size()*4);
        art.resize(static_cast<size_t>(width)*height);
        std::memcpy(art.data(),file.data()+signature.size()*4,art.size()*4);
        frame=art;
        return true;
    }
#ifdef _WIN32
    void load(){
        wchar_t name[32768]{};
        size_t length=0;
        if(_wgetenv_s(&length,name,32768,L"IVALICE_DEV_TITLE_SKIN") || length<2)return;
        FILE* input=nullptr;
        if(_wfopen_s(&input,name,L"rb") || !input)return;
        std::vector<uint8_t> file;uint8_t chunk[65536];size_t got=0;
        while((got=fread(chunk,1,sizeof(chunk),input))>0 && file.size()<(64u<<20))file.insert(file.end(),chunk,chunk+got);
        fclose(input);
        load_bytes(file);
    }
#else
    // Linux/SteamOS (SDL viewer): the same IVALICE_DEV_TITLE_SKIN file, UTF-8 path.
    void load(){
        const char* name=std::getenv("IVALICE_DEV_TITLE_SKIN");
        if(!name || !name[0] || !name[1])return;
        FILE* input=std::fopen(name,"rb");
        if(!input)return;
        std::vector<uint8_t> file;uint8_t chunk[65536];size_t got=0;
        while((got=std::fread(chunk,1,sizeof(chunk),input))>0 && file.size()<(64u<<20))file.insert(file.end(),chunk,chunk+got);
        std::fclose(input);
        load_bytes(file);
    }
#endif
    bool matches(const uint32_t* lower){
        if(!loaded())return false;
        fade=title_crest::level(lower,signature);
        return fade>0;
    }
    // Once per game frame: recognise the title; v3 also composes the frame here.
    bool present(const uint32_t* upper,const uint32_t* lower){
        shown=matches(lower);
        if(wide.valid()){
            if(shown){missed=0;wide.compose(upper,lower,fade);}
            else if(++missed>30)wide.reset(); // another screen: learn the paper again next time
        }
        return shown;
    }
    void menu_region(const uint32_t* lower,int left,int top,int right,int bottom){
        for(int y=top;y<bottom;++y)for(int x=left;x<right;++x){
            const uint32_t color=lower[y*256+x]&0xffffff;
            const bool paper=title_crest::paper(color,fade);
            const int origin=3*y*width+128+3*x;
            for(int j=0;j<3;++j)for(int i=0;i<3;++i){
                const int at=origin+j*width+i;
                frame[at]=paper?title_crest::dim(art[at],fade):color;
            }
        }
    }
    void update(const uint32_t* lower){
        if(fade!=frame_fade){ // whole picture at the game's fade level
            for(size_t i=0;i<art.size();++i)frame[i]=title_crest::dim(art[i],fade);
            frame_fade=fade;
        }
        menu_region(lower,67,96,187,178);
        menu_region(lower,47,179,209,192);
    }
};
