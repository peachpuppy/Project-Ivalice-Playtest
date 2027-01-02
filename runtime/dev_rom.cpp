/* Original portable bounded read-only adapter. No filesystem/game parser. */
#include "dev_rom.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>
#include <string>
#include <new>
#include <algorithm>
/* Default (file) mode re-checks the file's size and timestamp on every read, then
 * seeks and reads. On Windows the two metadata queries cost about 90 us per 512-byte
 * card page (measured 2026-11-24), which shows up as dips while the game streams data.
 * Opt-in IVALICE_DEV_ROM_RAM=1 (development, measurement first): the whole cartridge
 * file is read once at open, its size and timestamp are checked again after that
 * read, and every card read is then a bounded copy from that snapshot. Bytes returned
 * are the same file bytes; a file changed later during the run is not noticed (the
 * run keeps the snapshot it verified at open). If the snapshot cannot be made, the
 * adapter stays in file mode. */
struct DevRom {std::ifstream file;std::filesystem::path path;uint64_t size;std::filesystem::file_time_type stamp;std::vector<uint8_t> ram;};
static bool ram_requested(){
#ifdef _MSC_VER
    size_t length=0;char setting[2]{};
    return !getenv_s(&length,nullptr,0,"IVALICE_DEV_ROM_RAM") && length==2 && !getenv_s(&length,setting,sizeof(setting),"IVALICE_DEV_ROM_RAM") && setting[0]=='1';
#else
    const char* setting=std::getenv("IVALICE_DEV_ROM_RAM");return setting && setting[0]=='1' && !setting[1];
#endif
}
extern "C" int dev_rom_read(void* opaque,uint64_t offset,uint8_t* output,size_t size){
    auto* rom=static_cast<DevRom*>(opaque);
    if(!rom || !output || size>16384 || offset>rom->size || size>rom->size-offset)return 0;
    if(!rom->ram.empty()){std::memcpy(output,rom->ram.data()+offset,size);return 1;}
    try{
        if(std::filesystem::file_size(rom->path)!=rom->size || std::filesystem::last_write_time(rom->path)!=rom->stamp)return 0;
        rom->file.clear();rom->file.seekg(static_cast<std::streamoff>(offset));
        rom->file.read(reinterpret_cast<char*>(output),static_cast<std::streamsize>(size));
        return rom->file.good() && static_cast<size_t>(rom->file.gcount())==size;
    }catch(...){return 0;}
}
static void load_snapshot(DevRom* rom){
    try{
        std::vector<uint8_t> all(static_cast<size_t>(rom->size));
        rom->file.clear();rom->file.seekg(0);
        rom->file.read(reinterpret_cast<char*>(all.data()),static_cast<std::streamsize>(all.size()));
        if(!rom->file.good() || static_cast<uint64_t>(rom->file.gcount())!=rom->size)return;
        if(std::filesystem::file_size(rom->path)!=rom->size || std::filesystem::last_write_time(rom->path)!=rom->stamp)return;
        rom->ram.swap(all);
    }catch(...){rom->ram.clear();}
}
static DevRom* open_file(const std::filesystem::path& path,const uint8_t* header,size_t header_size,uint64_t expected_size){
    DevRom* rom=nullptr;
    try{
        rom=new DevRom;
        rom->path=path;
        rom->size=std::filesystem::file_size(rom->path);rom->stamp=std::filesystem::last_write_time(rom->path);
        if(rom->size!=expected_size){delete rom;return nullptr;}
        rom->file.open(rom->path,std::ios::binary|std::ios::in);
        if(ram_requested()){if(rom->size<=SIZE_MAX)load_snapshot(rom);std::fprintf(stderr,"DEV_ROM_RAM requested=1 active=%d bytes=%llu\n",rom->ram.empty()?0:1,static_cast<unsigned long long>(rom->ram.size()));}
        std::vector<uint8_t> actual(header_size);
        if(!dev_rom_read(rom,0,actual.data(),header_size) || !std::equal(actual.begin(),actual.end(),header)){delete rom;return nullptr;}
        return rom;
    }catch(...){delete rom;return nullptr;}
}
// Setup builds the path of the game file into the program. After the player has moved or renamed the game folder, the
// launcher names the file's new place here (tools/play.py).
static std::filesystem::path moved_game_file(){
#if defined(_MSC_VER)
    size_t length=0;
    if(_wgetenv_s(&length,nullptr,0,L"IVALICE_GAME_FILE") || !length)return {};
    std::wstring setting(length,L'\0');
    if(_wgetenv_s(&length,setting.data(),setting.size(),L"IVALICE_GAME_FILE"))return {};
    setting.resize(length-1);
    return setting;
#elif defined(_WIN32)
    const wchar_t* setting=_wgetenv(L"IVALICE_GAME_FILE");
    return setting ? std::filesystem::path(setting) : std::filesystem::path();
#else
    const char* setting=std::getenv("IVALICE_GAME_FILE");
    return setting ? std::filesystem::path(setting) : std::filesystem::path();
#endif
}
extern "C" DevRom* dev_rom_open(const char* name,const uint8_t* header,size_t header_size,uint64_t expected_size){
    if(!name || !header || !header_size || header_size>16384)return nullptr;
    try{
        const std::string utf8(name);
        const std::filesystem::path built_in(std::u8string(utf8.begin(),utf8.end()));
        if(DevRom* rom=open_file(built_in,header,header_size,expected_size))return rom;
        const std::filesystem::path moved=moved_game_file();
        return moved.empty() ? nullptr : open_file(moved,header,header_size,expected_size);
    }catch(...){return nullptr;}
}
extern "C" int dev_rom_in_ram(const DevRom* rom){return rom && !rom->ram.empty();}
extern "C" void dev_rom_close(DevRom* rom){delete rom;}
