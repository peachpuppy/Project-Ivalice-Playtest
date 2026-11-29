#pragma once
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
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
} // namespace title_crest

struct TitleCrest {
    static constexpr int width=1024, height=576;
    std::array<uint32_t,6> signature{};
    std::vector<uint32_t> art, frame;
    int fade=0, frame_fade=title_crest::full;
#ifdef _WIN32
    void load(){
        wchar_t name[32768]{};
        size_t length=0;
        if(_wgetenv_s(&length,name,32768,L"IVALICE_DEV_TITLE_SKIN") || length<2)return;
        FILE* input=nullptr;
        if(_wfopen_s(&input,name,L"rb") || !input)return;
        art.resize(width*height);
        bool valid=fread(signature.data(),sizeof(uint32_t),signature.size(),input)==signature.size()
            && fread(art.data(),sizeof(uint32_t),art.size(),input)==art.size() && fgetc(input)==EOF;
        fclose(input);
        if(valid)frame=art;
        else art.clear();
    }
#endif
    bool matches(const uint32_t* lower){
        if(frame.empty())return false;
        fade=title_crest::level(lower,signature);
        return fade>0;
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
