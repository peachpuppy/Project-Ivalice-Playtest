#pragma once
#include <windows.h>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace viewer_capture {
// Developer review of the exact presented client area. Reads only this window's
// own backing bitmap and only at explicitly named frames; never reads the desktop.
struct ClientFrames {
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
    void after_present(uint64_t frame,HDC source,HDC device,HBITMAP backing,HGDIOBJ original,int w,int h){
        if(pending.empty())return;
        const auto pos=std::find(pending.begin(),pending.end(),frame);
        if(pos==pending.end())return;
        pending.erase(pos);
        const auto path=directory/("window-frame-"+std::to_string(frame)+".bmp");
        std::error_code ec;
        if(std::filesystem::exists(path,ec))return;
        BITMAPINFO info{};
        auto& header=info.bmiHeader;
        header.biSize=sizeof(header);header.biWidth=w;header.biHeight=-h;
        header.biPlanes=1;header.biBitCount=32;header.biCompression=BI_RGB;
        std::vector<uint32_t> pixels(static_cast<size_t>(w)*h);
        GdiFlush();
        SelectObject(source,original);
        const int rows=GetDIBits(device,backing,0,h,pixels.data(),&info,DIB_RGB_COLORS);
        SelectObject(source,backing);
        if(rows!=h){std::fprintf(stderr,"DEV_WINDOW_CAPTURE failed frame=%llu\n",static_cast<unsigned long long>(frame));return;}
        BITMAPFILEHEADER fh{};
        fh.bfType=0x4d42;fh.bfOffBits=sizeof(fh)+sizeof(header);
        fh.bfSize=fh.bfOffBits+static_cast<DWORD>(pixels.size()*4);
        std::ofstream out(path,std::ios::binary);
        out.write(reinterpret_cast<const char*>(&fh),sizeof(fh));
        out.write(reinterpret_cast<const char*>(&header),sizeof(header));
        out.write(reinterpret_cast<const char*>(pixels.data()),static_cast<std::streamsize>(pixels.size()*4));
        out.flush();
        std::fprintf(stderr,"DEV_WINDOW_CAPTURE frame=%llu size=%dx%d saved=%d\n",
                     static_cast<unsigned long long>(frame),w,h,out.good()?1:0);
    }
};
}
