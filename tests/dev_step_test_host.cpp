/* Authored completed-frame producer; no guest CPU, renderer or game inputs. */
#include "dev_step.h"
#include "dev_video.h"
extern "C" {
#include "frame_bmp.h"
}
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <vector>
static uint64_t frame,excluded;
extern "C" void dev_fail(const char* reason){std::fprintf(stderr,"AUTHORED_STEP_STOP %s\n",reason);std::exit(86);}
extern "C" uint64_t dev_video_frames(){return frame;}
extern "C" void dev_video_exclude_host_pause(uint64_t duration){excluded+=duration;}
extern "C" void dev_video_capture_step_pair(const char* directory){
    namespace fs=std::filesystem;const fs::path output(directory);
    if(!fs::create_directory(output))dev_fail("authored capture must be fresh");
    for(unsigned screen=0;screen<2;++screen){
        std::vector<uint8_t> pixels(256*192*4);
        for(size_t i=0;i<pixels.size();i+=4){pixels[i]=static_cast<uint8_t>(frame);pixels[i+1]=static_cast<uint8_t>(screen);pixels[i+2]=7;pixels[i+3]=255;}
        FrameRgba8 image{pixels.data(),pixels.size(),256,192,1024};const auto size=frame_bmp_size(&image);
        if(size.status!=FRAME_BMP_OK)dev_fail("authored BMP size");
        std::vector<uint8_t> encoded(size.size);
        if(frame_bmp_encode(&image,encoded.data(),encoded.size()).status!=FRAME_BMP_OK)dev_fail("authored BMP encode");
        std::ofstream file(output/(screen?"bottom.bmp":"top.bmp"),std::ios::binary);
        file.write(reinterpret_cast<const char*>(encoded.data()),static_cast<std::streamsize>(encoded.size()));
        if(!file)dev_fail("authored BMP write");
    }
}
int main(){
    const int enabled=dev_step_initialize(0);uint32_t buttons=0;
    uint32_t previous=0;DevTouch touch{};bool held=false;
    for(frame=1;frame<10000000;++frame){
        if(!dev_step_frame(frame,&buttons,&touch))break;
        if(buttons!=previous){std::printf("AUTHORED_STEP_INPUT frame=%llu buttons=%u\n",static_cast<unsigned long long>(frame),buttons);previous=buttons;}
        if(bool(touch.down)!=held){
            std::printf("AUTHORED_STEP_TOUCH frame=%llu down=%u x=%u y=%u\n",static_cast<unsigned long long>(frame),
                        unsigned(touch.down),unsigned(touch.x),unsigned(touch.y));held=touch.down!=0;
        }
        if(!enabled && frame==3)break;
    }
    std::printf("AUTHORED_STEP_DONE frame=%llu excluded_ns=%llu buttons=%u\n",static_cast<unsigned long long>(frame),static_cast<unsigned long long>(excluded),buttons);
    dev_step_shutdown();return buttons || touch.down?2:0;
}
