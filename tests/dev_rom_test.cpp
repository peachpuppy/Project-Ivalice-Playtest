#include "dev_rom.h"
#include <filesystem>
#include <fstream>
#include <array>
#include <chrono>
#include <iostream>
#include <stdexcept>
static void check(bool ok){if(!ok)throw std::runtime_error("read-only ROM adapter check failed");}
int main(){
    const auto parent=std::filesystem::temp_directory_path();
    auto path=parent/("ivalice-authored-rom-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    check(std::filesystem::create_directory(path));const auto file=path/std::filesystem::path(u8"authored-\u00e9.bin");
    std::array<uint8_t,1024> bytes{};for(size_t i=0;i<bytes.size();++i)bytes[i]=static_cast<uint8_t>(i*17+i/256);
    {std::ofstream out(file,std::ios::binary);out.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());check(out.good());}
    auto utf8=file.u8string();std::string name(utf8.begin(),utf8.end());
    auto* rom=dev_rom_open(name.c_str(),bytes.data(),368,bytes.size());check(rom!=nullptr);
    std::array<uint8_t,16> result{};check(dev_rom_read(rom,1008,result.data(),16));
    for(unsigned i=0;i<16;++i)check(result[i]==bytes[1008+i]);
    check(!dev_rom_read(rom,1009,result.data(),16));check(!dev_rom_read(rom,UINT64_MAX,result.data(),16));
    dev_rom_close(rom);check(!dev_rom_open(name.c_str(),bytes.data(),368,bytes.size()+1));
    bytes[0]^=1;check(!dev_rom_open(name.c_str(),bytes.data(),368,bytes.size()));
    bytes[0]^=1;rom=dev_rom_open(name.c_str(),bytes.data(),368,bytes.size());check(rom!=nullptr);
    std::filesystem::resize_file(file,1023);check(!dev_rom_read(rom,0,result.data(),16));dev_rom_close(rom);
    check(!dev_rom_in_ram(rom=dev_rom_open(name.c_str(),bytes.data(),368,1023)) && rom!=nullptr);dev_rom_close(rom);
    {std::ofstream out(file,std::ios::binary);out.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());check(out.good());}
    /* Opt-in RAM snapshot: same bytes and bounds as file mode; later file changes are not seen. */
#ifdef _WIN32
    check(_putenv_s("IVALICE_DEV_ROM_RAM","1")==0);
#else
    check(setenv("IVALICE_DEV_ROM_RAM","1",1)==0);
#endif
    rom=dev_rom_open(name.c_str(),bytes.data(),368,bytes.size());check(rom!=nullptr && dev_rom_in_ram(rom));
    for(uint64_t at=0;at+16<=bytes.size();at+=13){check(dev_rom_read(rom,at,result.data(),16));for(unsigned i=0;i<16;++i)check(result[i]==bytes[at+i]);}
    check(dev_rom_read(rom,1008,result.data(),16));check(!dev_rom_read(rom,1009,result.data(),16));check(!dev_rom_read(rom,UINT64_MAX,result.data(),16));
    check(!dev_rom_read(rom,0,nullptr,16));check(!dev_rom_read(rom,0,result.data(),16385));
    std::filesystem::resize_file(file,1023);check(dev_rom_read(rom,1008,result.data(),16) && result[15]==bytes[1023]);dev_rom_close(rom);
    check(!dev_rom_open(name.c_str(),bytes.data(),368,bytes.size())); /* size binding still enforced at open */
    bytes[0]^=1;check(!dev_rom_open(name.c_str(),bytes.data(),368,1023));bytes[0]^=1; /* header binding too */
#ifdef _WIN32
    check(_putenv_s("IVALICE_DEV_ROM_RAM","")==0);
#else
    check(unsetenv("IVALICE_DEV_ROM_RAM")==0);
#endif
    // The player has moved the game folder: the built-in path is gone and the launcher names the new one.
    {std::ofstream out(file,std::ios::binary);out.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());check(out.good());}
    const auto moved=path/std::filesystem::path(u8"moved-\u00e9.bin");std::filesystem::rename(file,moved);
    check(!dev_rom_open(name.c_str(),bytes.data(),368,bytes.size()));
#ifdef _WIN32
    check(_wputenv_s(L"IVALICE_GAME_FILE",moved.c_str())==0);
#else
    check(setenv("IVALICE_GAME_FILE",moved.c_str(),1)==0);
#endif
    rom=dev_rom_open(name.c_str(),bytes.data(),368,bytes.size());check(rom!=nullptr);
    check(dev_rom_read(rom,1008,result.data(),16) && result[15]==bytes[1023]);dev_rom_close(rom);
    check(!dev_rom_open(name.c_str(),bytes.data(),368,bytes.size()+1)); // size and header still have to fit
    bytes[0]^=1;check(!dev_rom_open(name.c_str(),bytes.data(),368,bytes.size()));bytes[0]^=1;
    check(std::filesystem::remove(moved));check(std::filesystem::remove(path));
    std::cout<<"ROM_PASS bounded authored read-only file checks\n";
}
