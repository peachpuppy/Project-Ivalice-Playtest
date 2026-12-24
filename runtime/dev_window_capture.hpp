#pragma once
// Portable twin of dev_window_capture_win32.hpp for the SDL viewer (Linux/SteamOS): the same
// switches (IVALICE_DEV_WINDOW_CAPTURE_DIR + IVALICE_DEV_WINDOW_CAPTURE_FRAMES=n,n,...) and the
// same file name (window-frame-N.bmp, 32-bit top-down BMP). The viewer hands over only its own
// presented picture at the named frames; it never reads the desktop or other windows.
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace viewer_capture {
struct Frames {
    std::filesystem::path directory;
    std::vector<uint64_t> pending;
    void configure(){
        const char* dir=std::getenv("IVALICE_DEV_WINDOW_CAPTURE_DIR");
        const char* frames=std::getenv("IVALICE_DEV_WINDOW_CAPTURE_FRAMES");
        if(!dir || !*dir || !frames || !*frames)return;
        std::error_code ec;
        if(!std::filesystem::is_directory(dir,ec))return;
        directory=dir;
        const std::string list(frames);
        for(size_t start=0;start<list.size() && pending.size()<256;){
            const size_t comma=list.find(',',start);
            const size_t end=comma==std::string::npos?list.size():comma;
            uint64_t n=0;
            auto result=std::from_chars(list.data()+start,list.data()+end,n);
            if(result.ec!=std::errc() || result.ptr!=list.data()+end){pending.clear();break;}
            pending.push_back(n);
            start=end+1;
        }
    }
    bool wants(uint64_t frame)const{
        return !pending.empty() && std::find(pending.begin(),pending.end(),frame)!=pending.end();
    }
    // A frame the viewer holds (the previous picture stays on screen while a menu's next page is not
    // ready) is saved as that previous picture, like the Windows viewer's capture of its kept
    // backing. The viewer keeps a copy of each presented picture only while a requested frame is at
    // most `ahead` frames away, so normal play never reads pixels back.
    std::vector<uint32_t> kept;int kept_w=0,kept_h=0;
    bool is_due_within(uint64_t frame,uint64_t ahead=120)const{
        for(const uint64_t p:pending)if(p>=frame && p-frame<=ahead)return true;
        return false;
    }
    void keep(const uint32_t* pixels,int w,int h){
        if(w<=0 || h<=0)return;
        kept.assign(pixels,pixels+static_cast<size_t>(w)*static_cast<size_t>(h));kept_w=w;kept_h=h;
    }
    // False (and the frame dropped from the list) when no presented picture was kept.
    bool save_kept(uint64_t frame){
        if(kept.empty()){
            const auto pos=std::find(pending.begin(),pending.end(),frame);
            if(pos!=pending.end())pending.erase(pos);
            return false;
        }
        save(frame,kept.data(),kept_w,kept_h);
        return true;
    }
    static void put16(std::vector<uint8_t>& b,size_t at,uint32_t v){b[at]=uint8_t(v);b[at+1]=uint8_t(v>>8);}
    static void put32(std::vector<uint8_t>& b,size_t at,uint32_t v){put16(b,at,v&0xffff);put16(b,at+2,v>>16);}
    // Writes the presented pixels (0x00RRGGBB rows, top-down) of a requested frame once.
    void save(uint64_t frame,const uint32_t* pixels,int w,int h){
        const auto pos=std::find(pending.begin(),pending.end(),frame);
        if(pos==pending.end() || w<=0 || h<=0)return;
        pending.erase(pos);
        const auto path=directory/("window-frame-"+std::to_string(frame)+".bmp");
        std::error_code ec;
        if(std::filesystem::exists(path,ec))return;
        const size_t count=static_cast<size_t>(w)*static_cast<size_t>(h);
        std::vector<uint8_t> head(54,0);
        head[0]='B';head[1]='M';
        put32(head,2,static_cast<uint32_t>(54+count*4));put32(head,10,54);
        put32(head,14,40);put32(head,18,static_cast<uint32_t>(w));put32(head,22,static_cast<uint32_t>(-h)); // negative: top-down
        put16(head,26,1);put16(head,28,32);
        std::ofstream out(path,std::ios::binary);
        out.write(reinterpret_cast<const char*>(head.data()),static_cast<std::streamsize>(head.size()));
        out.write(reinterpret_cast<const char*>(pixels),static_cast<std::streamsize>(count*4));
        out.flush();
        std::fprintf(stderr,"DEV_WINDOW_CAPTURE frame=%llu size=%dx%d saved=%d\n",
                     static_cast<unsigned long long>(frame),w,h,out.good()?1:0);
    }
};
}
