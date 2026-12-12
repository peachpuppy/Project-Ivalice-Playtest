#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace menu_sprite {
constexpr int width=32,height=40,frame_count=5;
inline uint16_t color15(uint32_t v){
    return static_cast<uint16_t>(0x8000u|((v>>19)&31u)|((v>>6)&0x3e0u)|((v<<7)&0x7c00u));
}
inline uint32_t rgb(uint16_t v){
    const auto channel=[](unsigned c){return (c<<3)|(c>>2);};
    return 0xff000000u|(channel(v&31u)<<16)|(channel((v>>5)&31u)<<8)|channel((v>>10)&31u);
}
struct Sample {int x,y;uint16_t color;};
struct Frame {
    std::array<uint16_t,width*height> original{};
    std::vector<uint16_t> art;
    std::vector<Sample> samples;
    int min_x=0,max_x=0,min_y=0,max_y=0;
    bool prepare(unsigned scale){
        samples.clear();
        std::array<unsigned,32768> counts{};
        for(int y=0;y<height;++y)for(int x=0;x<width;++x){
            const uint16_t c=original[y*width+x];
            if(c&0x8000){samples.push_back({x,y,c});++counts[c&0x7fff];}
        }
        if(samples.size()<24)return false;
        std::stable_sort(samples.begin(),samples.end(),[&](const Sample& a,const Sample& b){
            return counts[a.color&0x7fff]<counts[b.color&0x7fff];
        });
        const int w=width*static_cast<int>(scale),h=height*static_cast<int>(scale);
        min_x=w;min_y=h;max_x=max_y=-1;
        for(int y=0;y<h;++y)for(int x=0;x<w;++x)if(art[y*w+x]&0x8000){
            min_x=std::min(min_x,x);max_x=std::max(max_x,x);
            min_y=std::min(min_y,y);max_y=std::max(max_y,y);
        }
        return max_x>=0;
    }
};
struct Match {int frame=-1,x=0,y=0,factor=1;bool mirror=false;};
struct Pack {
    unsigned scale=0;
    std::vector<Frame> frames;
    bool load(const char* path,unsigned expected){
        std::FILE* f=std::fopen(path,"rb");if(!f)return false;
        uint32_t head[4]{};
        bool ok=std::fread(head,sizeof(head),1,f)==1 && !std::memcmp(head,"IVMS",4) &&
                head[1]==1 && head[2]>=2 && head[2]<=expected && expected<=4 && head[3]==frame_count;
        std::vector<Frame> read;
        if(ok)read.resize(frame_count);
        for(auto& item:read){
            item.art.resize(width*height*head[2]*head[2]);
            if(std::fread(item.original.data(),2,item.original.size(),f)!=item.original.size() ||
               std::fread(item.art.data(),2,item.art.size(),f)!=item.art.size() || !item.prepare(head[2])){ok=false;break;}
        }
        ok=ok && std::fgetc(f)==EOF;std::fclose(f);
        if(ok){frames.swap(read);scale=head[2];}
        return ok;
    }
    // The HUD already removes the surrounding ring, label and shadow. Match the
    // remaining palette-specific pixels. A clipped or covered image must still
    // supply at least three quarters of the original picture and no wrong color.
    template<class Sprite>
    Match match(const Sprite& s)const{
        if(s.empty())return {};
        for(size_t fi=0;fi<frames.size();++fi){
            const auto& f=frames[fi];
            for(int factor:{1,2})for(bool mirror:{false,true}){
              const auto sx=[&](int x){return mirror?width-1-x:x;};
              for(size_t ai=0;ai<std::min<size_t>(4,f.samples.size());++ai){
                const auto& anchor=f.samples[ai];
                for(int ay=0;ay<s.h;++ay)for(int ax=0;ax<s.w;++ax){
                    const auto value=s.get(ax,ay);
                    if(!value || color15(value)!=anchor.color)continue;
                    const int ox=ax-sx(anchor.x)*factor,oy=ay-anchor.y*factor;
                    unsigned seen=0;bool wrong=false;
                    for(const auto& point:f.samples){
                        const int x=ox+sx(point.x)*factor,y=oy+point.y*factor;
                        if(x<0 || x>=s.w || y<0 || y>=s.h)continue;
                        const auto pixel=s.get(x,y);
                        if(!pixel)continue;
                        if(color15(pixel)!=point.color){wrong=true;break;}
                        ++seen;
                    }
                    if(!wrong && seen*4>=f.samples.size()*3)
                        return {static_cast<int>(fi),ox,oy,factor,mirror};
                }
              }
            }
        }
        return {};
    }
    uint32_t sample(const Match& m,int x,int y,int zoom)const{
        const int dx=x-m.x*zoom,dy=y-m.y*zoom,unit=zoom*m.factor;
        if(dx<0 || dy<0 || dx>=width*unit || dy>=height*unit)return 0;
        int fx=dx*static_cast<int>(scale)/unit;const int fy=dy*static_cast<int>(scale)/unit;
        if(m.mirror)fx=width*static_cast<int>(scale)-1-fx;
        const uint16_t v=frames[m.frame].art[fy*width*scale+fx];
        return v&0x8000?rgb(v):0;
    }
};
}
