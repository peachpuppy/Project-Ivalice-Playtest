/* Original adapter for pinned MIT cart_backup.cpp; see THIRD_PARTY_NOTICES.
 * Declared virtual64KiB EEPROM. Coarse1ms program cycle, serial clocks in
 * dev_card. EEPROM page writes wrap at128B; /WP is held high. */
#include "dev_save.h"
#include "dev_snapshot.h"
#include "cart_backup.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
constexpr size_t page_bytes = 128; // the chip takes at most this many bytes in one write

struct DevSave {
    NdsCartBackup chip;
    FILE* file=nullptr;
    uint64_t time=0,deadline=0;
    unsigned position=0,command=0,pending=0;
    uint16_t page=0,pending_page=0;
    uint8_t initial_status=0,pending_status=0;
    bool ignored=false,had_data=false;
    // The disk can refuse a write while the game runs: it is full, the drive was pulled out, a network folder is gone.
    // The chip in memory has the save all the same, so the game goes on, and the next write brings the whole file.
    bool file_is_behind = false;
    bool failure_is_new = false; // the player has not been told yet

    ~DevSave() {
        if (!file) {
            return;
        }
        if (file_is_behind) {
            write_to_file(0);
        }
        std::fclose(file);
    }

    void write_to_file(uint16_t changed_page) {
        const size_t start = file_is_behind ? 0 : changed_page;
        const size_t count = file_is_behind ? chip.sram.size() : page_bytes;
        std::clearerr(file);
        const bool is_written = std::fseek(file, static_cast<long>(start), SEEK_SET) == 0 &&
                                std::fwrite(chip.sram.data() + start, 1, count, file) == count && std::fflush(file) == 0;
        file_is_behind = !is_written;
        failure_is_new = failure_is_new || !is_written;
    }
};
static DevCardResult advance(void* context,uint64_t ticks){
    auto& s=*static_cast<DevSave*>(context);if(ticks<s.time)return DEV_CARD_CLOCK;s.time=ticks;
    if(s.pending && ticks>=s.deadline){
        if (s.pending == 1 && s.file) {
            s.write_to_file(s.pending_page);
        }
        s.pending=0;s.chip.status&=static_cast<uint8_t>(~3u);
    }
    return DEV_CARD_OK;
}
static DevCardResult release(void* context){
    auto& s=*static_cast<DevSave*>(context);
    if(s.position && !s.ignored && (s.command==1 || s.command==2)){
        if(s.had_data){
            if(s.time>UINT64_MAX-33514)return DEV_CARD_CLOCK;
            s.pending=s.command==2?1u:2u;s.pending_page=s.page;
            s.pending_status=s.initial_status;s.deadline=s.time+33514;
            s.chip.status&=static_cast<uint8_t>(~2u);
        }else s.chip.status=static_cast<uint8_t>((s.chip.status&~2u)|(s.initial_status&2u));
    }
    // Full upstream reset also clears WEL: reserve it for power-up only.
    s.position=0;s.command=0;s.ignored=false;s.had_data=false;s.chip.cmd=0;s.chip.addr=0;
    return DEV_CARD_OK;
}
static bool protected_page(uint8_t status,uint16_t address){
    switch((status>>2)&3){case 1:return address>=0xc000;case 2:return address>=0x8000;case 3:return true;default:return false;}
}
static DevCardResult transfer(void* context,uint8_t value,int last,uint8_t* reply){
    auto& s=*static_cast<DevSave*>(context);if(!reply)return DEV_CARD_ACCESS;*reply=0xff;
    if(!s.position){
        s.command=value;s.initial_status=s.chip.status;s.had_data=false;
        s.ignored=s.pending && value!=5;
        if(!s.ignored){
            switch(value){case 1:case 2:case 3:case 4:case 5:case 6:case 0x9f:break;default:return DEV_CARD_SAVE_COMMAND;}
            if((value==1 || value==2) && !(s.initial_status&2))s.ignored=true;
            if(!s.ignored)(void)nds_cart_backup_spi_write(s.chip,value,0,last!=0);
        }
    }else if(!s.ignored){
        if(s.command==5){
            *reply=s.pending?static_cast<uint8_t>(s.pending_status|1u):nds_cart_backup_spi_write(s.chip,value,s.position,last!=0);
        }else if(s.command==4 || s.command==6){/* wait for deselection; high impedance */}
        else if(s.command==1){
            if(s.position==1){
                (void)nds_cart_backup_spi_write(s.chip,value,s.position,last!=0);
                s.chip.status=static_cast<uint8_t>((s.chip.status&0x0d)|(value&0x80));s.had_data=true;
            }
        }else if(s.command==2 && s.position>=3){
            if(!s.had_data){s.page=static_cast<uint16_t>(s.chip.addr&0xff80);s.ignored=protected_page(s.initial_status,s.page);}
            if(!s.ignored){
                s.had_data=true;s.chip.addr=s.page|(s.chip.addr&127u);
                *reply=nds_cart_backup_spi_write(s.chip,value,s.position,last!=0);
            }
        }else *reply=nds_cart_backup_spi_write(s.chip,value,s.position,last!=0);
    }
    if(s.position==UINT32_MAX)return DEV_CARD_ACCESS;
    ++s.position;if(last)return release(context);return DEV_CARD_OK;
}
extern "C" DevSave* dev_save_create_blank(){
    try{
        auto s=std::make_unique<DevSave>();s->chip.config.type=NdsCartridgeSaveType::Eeprom;s->chip.config.size=65536;
        s->chip.sram.assign(65536,0xff);nds_cart_backup_reset_command(s->chip);return s.release();
    }catch(...){return nullptr;}
}
static DevSave* create_file(const char* name,const char* source){
    if(!name || !*name)return nullptr;std::unique_ptr<DevSave> s(dev_save_create_blank());if(!s)return nullptr;
    try{
        std::string utf8(name);std::filesystem::path path(std::u8string(utf8.begin(),utf8.end()));
        if(source){
            if(!*source)return nullptr;
            std::string input_utf8(source);std::filesystem::path input(std::u8string(input_utf8.begin(),input_utf8.end()));
            if(!std::filesystem::is_regular_file(std::filesystem::symlink_status(input)))return nullptr;
            // Read only, before exclusive destination creation. A same-file path,
            // hardlink or existing symlink destination cannot pass the x open.
            FILE* handle=nullptr;
#ifdef _WIN32
            if(_wfopen_s(&handle,input.c_str(),L"rb"))return nullptr;
#else
            handle=std::fopen(input.c_str(),"rb");
#endif
            if(!handle)return nullptr;
            std::unique_ptr<FILE,decltype(&std::fclose)> in(handle,&std::fclose);
            if(std::fread(s->chip.sram.data(),1,65536,in.get())!=65536 ||
               std::fgetc(in.get())!=EOF || std::ferror(in.get()))return nullptr;
        }
#ifdef _WIN32
        if(_wfopen_s(&s->file,path.c_str(),L"w+bx"))return nullptr;
#else
        s->file=std::fopen(path.c_str(),"w+bx");
#endif
        if(!s->file || std::fwrite(s->chip.sram.data(),1,65536,s->file)!=65536 || std::fflush(s->file))return nullptr;
        return s.release();
    }catch(...){return nullptr;}
}
extern "C" DevSave* dev_save_create_file(const char* name){return create_file(name,nullptr);}
extern "C" DevSave* dev_save_create_file_from(const char* source,const char* name){
    return source?create_file(name,source):nullptr;
}
extern "C" DevSave* dev_save_create_run(){
#ifdef _WIN32
    size_t size=0;if(getenv_s(&size,nullptr,0,"IVALICE_DEV_SAVE_FILE") || !size || size>32768)return nullptr;
    std::string path(size,'\0');if(getenv_s(&size,path.data(),path.size(),"IVALICE_DEV_SAVE_FILE"))return nullptr;
    size_t input_size=0;if(getenv_s(&input_size,nullptr,0,"IVALICE_DEV_SAVE_SOURCE") || input_size>32768)return nullptr;
    if(!input_size)return dev_save_create_file(path.c_str());
    std::string input(input_size,'\0');if(getenv_s(&input_size,input.data(),input.size(),"IVALICE_DEV_SAVE_SOURCE"))return nullptr;
    return dev_save_create_file_from(input.c_str(),path.c_str());
#else
    const char* path=std::getenv("IVALICE_DEV_SAVE_FILE");if(!path || !*path)return nullptr;
    const char* source=std::getenv("IVALICE_DEV_SAVE_SOURCE");
    return source?dev_save_create_file_from(source,path):dev_save_create_file(path);
#endif
}
extern "C" DevCardSerial dev_save_interface(DevSave* s){return {s,advance,transfer,release};}
extern "C" void dev_save_destroy(DevSave* s){delete s;}
extern "C" int dev_save_take_failure(DevSave* save) {
    const bool is_new = save->failure_is_new;
    save->failure_is_new = false;
    return is_new;
}
// Developer snapshots (dev_snapshot.h): the chip, the transfer in progress and the bytes of
// the run's save file. The file can lag the chip by one pending 128-byte page program, so
// its bytes are kept separately and written back as they were.
extern "C" int dev_save_owns(DevCardSerial serial){return serial.advance==advance && serial.context!=nullptr;}
// The walk. `file` is the live run's save file (or null); on load, `restore_file` writes the
// stored file bytes back into it.
static void walk_save(DevSave* s,DevSnap* snap,FILE* file,bool restore_file){
    DEV_SNAP(snap,s->chip.config);
    if(s->chip.sram.size()!=65536)dev_snap_fail(snap,"snapshot: save chip size");
    dev_snap_blob(snap,"save.sram",s->chip.sram.data(),s->chip.sram.size());
    DEV_SNAP(snap,s->chip.cmd);DEV_SNAP(snap,s->chip.status);DEV_SNAP(snap,s->chip.addr);DEV_SNAP(snap,s->chip.dirty);
    DEV_SNAP(snap,s->time);DEV_SNAP(snap,s->deadline);DEV_SNAP(snap,s->position);DEV_SNAP(snap,s->command);DEV_SNAP(snap,s->pending);
    DEV_SNAP(snap,s->page);DEV_SNAP(snap,s->pending_page);DEV_SNAP(snap,s->initial_status);DEV_SNAP(snap,s->pending_status);
    DEV_SNAP(snap,s->ignored);DEV_SNAP(snap,s->had_data);
    unsigned char has_file=file!=nullptr;DEV_SNAP(snap,has_file);
    if(has_file!=(file!=nullptr))dev_snap_fail(snap,"snapshot: save file presence differs (use the same --save-scratch setting)");
    if(!file)return;
    std::array<uint8_t,65536> bytes{};
    if(dev_snap_saving(snap)){
        const bool is_read = std::fflush(file) == 0 && std::fseek(file, 0, SEEK_SET) == 0 &&
                             std::fread(bytes.data(), 1, bytes.size(), file) == bytes.size();
        if (!is_read) { // the drive is gone; the chip has what the file should have
            std::clearerr(file);
            std::copy(s->chip.sram.begin(), s->chip.sram.end(), bytes.begin());
        }
    }
    dev_snap_blob(snap,"save.file",bytes.data(),bytes.size());
    if(!dev_snap_saving(snap) && restore_file &&
       (std::fseek(file,0,SEEK_SET) || std::fwrite(bytes.data(),1,bytes.size(),file)!=bytes.size() || std::fflush(file)))
        dev_snap_fail(snap,"snapshot: save file unwritable");
}
extern "C" void dev_save_snapshot(DevSave* s,DevSnap* snap){
    if(dev_snap_saving(snap) || !snap->keep_save){walk_save(s,snap,s->file,true);return;}
    // Player load (F8): the in-game save stays exactly as it is. The chip's 64 KiB and the
    // session save file (which the launcher copies to current.bin at the end) are not
    // replaced; the stored chip is read into a scratch copy and dropped. A page program
    // still in progress is finished now, any transfer in progress is ended, and the chip's
    // clock follows the restored machine.
    DevSave scratch;scratch.chip.sram.assign(65536,0xff);
    walk_save(&scratch,snap,s->file,false);
    if (s->pending == 1 && s->file) {
        s->write_to_file(s->pending_page);
    }
    s->pending=0;s->chip.status&=static_cast<uint8_t>(~3u);
    s->position=0;s->command=0;s->ignored=false;s->had_data=false;s->chip.cmd=0;s->chip.addr=0;
    s->time=scratch.time;s->deadline=scratch.time;
}
