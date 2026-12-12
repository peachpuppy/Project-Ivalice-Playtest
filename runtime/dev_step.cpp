#include "dev_step.h"
#include "dev_video.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif
namespace {
namespace fs=std::filesystem;
using Clock=std::chrono::steady_clock;
struct Session {
    bool enabled=false,started=false,closed=false,pressed=false,released=false;
    unsigned seq=0,maximum=256,wait_seconds=600,mask=0,hold=0,settle=0;
    uint64_t first=0,press=0,release=0,end=0;
    DevTouch contact{};
    fs::path root;
} session;
void require(bool okay,const char* reason){if(!okay)dev_fail(reason);}
std::string setting(const char* name){
#ifdef _WIN32
    size_t length=0;require(!getenv_s(&length,nullptr,0,name) && length<=32768,"step environment invalid");
    if(!length)return {};
    std::vector<char> value(length);require(!getenv_s(&length,value.data(),value.size(),name),"step environment invalid");
    return value.data();
#else
    const char* value=std::getenv(name);return value?value:"";
#endif
}
bool number(const std::string& text,uint64_t& value){
    if(text.empty())return false;
    value=0;
    for(char digit:text){
        if(digit<'0' || digit>'9' || value>(UINT64_MAX-static_cast<unsigned>(digit-'0'))/10u)return false;
        value=value*10u+static_cast<unsigned>(digit-'0');
    }
    return true;
}
uint64_t environment_number(const char* name,uint64_t fallback,uint64_t low,uint64_t high){
    const std::string text=setting(name);uint64_t value=fallback;
    require(text.empty() || number(text,value),"step numeric setting invalid");
    require(value>=low && value<=high,"step numeric setting out of bounds");return value;
}
void checked_path(const fs::path& path){
    for(fs::path part=fs::absolute(path);!part.empty();){
        std::error_code error;const auto info=fs::symlink_status(part,error);
        require(!error || error==std::errc::no_such_file_or_directory,"step path inspection failed");
        require(!fs::is_symlink(info),"step redirected path refused");
#ifdef _WIN32
        const DWORD attributes=GetFileAttributesW(part.c_str());
        require(attributes==INVALID_FILE_ATTRIBUTES || !(attributes&FILE_ATTRIBUTE_REPARSE_POINT),"step redirected path refused");
#endif
        const fs::path parent=part.parent_path();if(parent==part)break;part=parent;
    }
}
std::string numbered(const char* prefix,unsigned seq,const char* extension){
    char name[64];std::snprintf(name,sizeof(name),"%s%04u%s",prefix,seq,extension);return name;
}
void snapshot(uint64_t frame){
    const fs::path base=session.root/"snapshots";
    const fs::path slot=base/("slot-"+std::to_string(session.seq%2));
    checked_path(base);checked_path(slot);
    if(fs::exists(slot)){
        require(fs::is_directory(slot),"step snapshot slot is not a directory");
        unsigned count=0;
        // Validate the entire slot before deleting either owned BMP; never recurse.
        for(const auto& child:fs::directory_iterator(slot)){
            checked_path(child.path());
            require((child.path().filename()=="top.bmp" || child.path().filename()=="bottom.bmp") &&
                    child.is_regular_file(),"step snapshot slot contains unrelated data");++count;
        }
        require(count==2 && fs::is_regular_file(slot/"top.bmp") && fs::is_regular_file(slot/"bottom.bmp"),"step snapshot pair incomplete");
        require(fs::remove(slot/"top.bmp") && fs::remove(slot/"bottom.bmp") && fs::remove(slot),"step snapshot rotation failed");
    }
    require(dev_video_frames()==frame,"step framebuffer is not current");
    dev_video_capture_step_pair(slot.string().c_str());
}
void publish(uint64_t frame,const char* status,const char* reason,bool captured,bool transitions){
    const fs::path output=session.root/numbered("state-",session.seq,".json");
    const fs::path temporary=session.root/numbered("state-",session.seq,".tmp");
    checked_path(session.root);checked_path(output);checked_path(temporary);
    require(!fs::exists(output) && !fs::exists(temporary),"step acknowledgement must be fresh");
    std::ostringstream text;
    text<<"{\"seq\":"<<session.seq<<",\"status\":\""<<status<<"\",\"reason\":\""<<reason
        <<"\",\"frame\":"<<frame<<",\"mask\":"<<session.mask<<",\"hold\":"<<session.hold
        <<",\"settle\":"<<session.settle<<",\"press_frame\":";
    if(transitions)text<<session.press;else text<<"null";
    text<<",\"release_frame\":";if(transitions)text<<session.release;else text<<"null";
    if(session.seq==0)text<<",\"supports_touch\":true";
    if(session.contact.down)text<<",\"x\":"<<unsigned(session.contact.x)<<",\"y\":"<<unsigned(session.contact.y);
    text<<",\"capture_dir\":";
    if(captured)text<<"\"snapshots/slot-"<<session.seq%2<<"\"";else text<<"null";
    text<<"}\n";
    {std::ofstream file(temporary,std::ios::binary);require(bool(file),"step acknowledgement open failed");
     file<<text.str();file.flush();require(bool(file),"step acknowledgement write failed");}
    fs::rename(temporary,output);
    std::printf("DEV_STEP_STATE seq=%u frame=%llu status=%s\n",session.seq,static_cast<unsigned long long>(frame),status);
    std::fflush(stdout);
}
bool close(uint64_t frame,const char* reason){
    ++session.seq;session.contact={};session.mask=session.hold=session.settle=0;session.closed=true;
    publish(frame,"closed",reason,false,false);return false;
}
bool command(uint64_t frame){
    const fs::path path=session.root/"commands"/numbered("command-",session.seq+1,".txt");
    checked_path(path);
    if(!fs::is_regular_file(path))return close(frame,"invalid_command");
    std::ifstream file(path,std::ios::binary);char bytes[129];file.read(bytes,sizeof(bytes));
    const auto size=file.gcount();if(size<=0 || size>128 || file.bad())return close(frame,"invalid_command");
    std::istringstream input(std::string(bytes,static_cast<size_t>(size)));
    std::vector<std::string> tokens;std::string token;
    while(input>>token){tokens.push_back(token);if(tokens.size()>6)return close(frame,"invalid_command");}
    uint64_t seq=0,mask=0,hold=0,settle=0;
    if(tokens.empty() || !number(tokens[0],seq) || seq!=session.seq+1)return close(frame,"invalid_command");
    if(tokens.size()==2 && tokens[1]=="close")return close(frame,"closed");
    DevTouch contact{};
    if(tokens.size()==6 && tokens[1]=="touch"){
        uint64_t x,y;
        if(!number(tokens[2],x) || x>=256 || !number(tokens[3],y) || y>=192)return close(frame,"invalid_command");
        contact={1,static_cast<uint8_t>(x),static_cast<uint8_t>(y)};
    }else if(tokens.size()!=4 || !number(tokens[1],mask) || mask>4095)return close(frame,"invalid_command");
    const bool tap=mask || contact.down;
    if(!number(tokens[tokens.size()-2],hold) || !number(tokens.back(),settle) ||
       hold>600 || settle<1 || settle>3600 || (tap?hold<1:hold!=0))return close(frame,"invalid_command");
    const uint64_t duration=(tap?1u+hold:0u)+settle;
    if(frame>UINT64_MAX-duration)return close(frame,"frame_overflow");
    session.mask=static_cast<unsigned>(mask);session.hold=static_cast<unsigned>(hold);session.settle=static_cast<unsigned>(settle);
    session.contact=contact;session.press=tap?frame+1:0;session.release=tap?session.press+hold:0;
    session.end=frame+duration;session.pressed=session.released=false;return true;
}
bool wait(uint64_t frame){
    const auto begin=Clock::now();bool okay=false;
    const fs::path path=session.root/"commands"/numbered("command-",session.seq+1,".txt");
    while(true){
        if(fs::exists(path)){okay=command(frame);break;}
        if(Clock::now()-begin>=std::chrono::seconds(session.wait_seconds)){okay=close(frame,"wait_timeout");break;}
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    const auto paused=std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-begin).count();
    dev_video_exclude_host_pause(static_cast<uint64_t>(paused));
    return okay;
}
}
void dev_step_shutdown(){session={};}
int dev_step_initialize(uint64_t final_replay_frame){
    session={};const std::string directory=setting("IVALICE_DEV_STEP_DIR");if(directory.empty())return 0;
    session.first=environment_number("IVALICE_DEV_STEP_AT",0,1,UINT64_MAX);
    require(session.first>=final_replay_frame,"step handoff precedes replay end");
    session.wait_seconds=static_cast<unsigned>(environment_number("IVALICE_DEV_STEP_WAIT_SECONDS",600,1,1800));
    session.maximum=static_cast<unsigned>(environment_number("IVALICE_DEV_STEP_MAX_COMMANDS",256,1,2048));
    session.root=fs::path(directory);checked_path(session.root);
    require(fs::is_directory(session.root.parent_path()),"step parent directory unavailable");
    require(fs::create_directory(session.root),"step directory must be fresh");
    require(fs::create_directory(session.root/"commands") && fs::create_directory(session.root/"snapshots"),"step subdirectory creation failed");
    session.enabled=true;return 1;
}
int dev_step_frame(uint64_t frame,uint32_t* buttons,DevTouch* touch){
    if(!session.enabled)return 1;
    require(buttons && touch,"step input output unavailable");
    if(session.closed){*buttons=0;*touch={};return 0;}
    if(!session.started){
        if(frame<session.first)return 1;
        require(frame==session.first,"step initial frame skipped");session.started=true;
        snapshot(frame);publish(frame,"paused","ready",true,false);
        const bool okay=wait(frame);if(!okay){*buttons=0;*touch={};}return okay?1:0;
    }
    if(session.hold && !session.pressed && frame>=session.press){
        require(frame==session.press,"step press frame skipped");*buttons=session.mask;*touch=session.contact;session.pressed=true;
    }
    if(session.hold && !session.released && frame>=session.release){
        require(frame==session.release,"step release frame skipped");*buttons=0;*touch={};session.released=true;
    }
    if(frame>=session.end){
        require(frame==session.end,"step completion frame skipped");*buttons=0;*touch={};++session.seq;
        snapshot(frame);
        const bool finished=session.seq==session.maximum;
        publish(frame,finished?"closed":"paused",finished?"command_limit":"ready",true,session.hold!=0);
        if(finished){session.closed=true;return 0;}
        return wait(frame)?1:0;
    }
    return 1;
}
