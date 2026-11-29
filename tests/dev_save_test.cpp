#include "dev_save.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <filesystem>
#include <fstream>
#include <chrono>
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){std::fprintf(stderr,"save check failed line%d\n",__LINE__);std::exit(1);}}while(0)
struct Bus {
    DevCard card{};DevSave* save;uint64_t tick=0;unsigned baud=0;
    explicit Bus(DevSave* value=dev_save_create_blank()):save(value){CHECK(save);dev_card_reset(&card);CHECK(dev_card_bind_serial(&card,dev_save_interface(save))==DEV_CARD_OK);CHECK(dev_card_owner(&card,1)==DEV_CARD_OK);}
    ~Bus(){dev_save_destroy(save);}
    uint32_t read(uint32_t a,unsigned width=2){uint32_t value=0;CHECK(dev_card_read(&card,1,a,width,&value)==DEV_CARD_OK);return value;}
    uint8_t byte(uint8_t value,bool hold){
        CHECK(dev_card_write(&card,1,0x040001a0,2,0xa000|(hold?0x40:0)|baud)==DEV_CARD_OK);
        CHECK(dev_card_write(&card,1,0x040001a2,2,0xaa00|value)==DEV_CARD_OK);
        CHECK((read(0x040001a0)&0x80)!=0);CHECK(dev_card_owner(&card,0)==DEV_CARD_BUSY);
        uint64_t delay=64ull<<baud;CHECK(dev_card_advance(&card,tick+delay-1)==DEV_CARD_OK);CHECK(read(0x040001a0)&0x80);
        tick+=delay;CHECK(dev_card_advance(&card,tick)==DEV_CARD_OK);CHECK(!(read(0x040001a0)&0x80));CHECK(dev_card_irq(&card,1)==0);
        return static_cast<uint8_t>(read(0x040001a2));
    }
    uint8_t status(){byte(5,true);return byte(0,false);}
    void send(std::initializer_list<uint8_t> data){unsigned n=0;for(uint8_t b:data)byte(b,++n<data.size());}
    void settle(){tick+=33514;CHECK(dev_card_advance(&card,tick)==DEV_CARD_OK);}
    uint8_t memory(unsigned address){byte(3,true);byte(static_cast<uint8_t>(address>>8),true);byte(static_cast<uint8_t>(address),true);return byte(0,false);}
};
static void environment(const char* name,const char* value){
#ifdef _WIN32
    CHECK(_putenv_s(name,value?value:"")==0);
#else
    CHECK((value?setenv(name,value,1):unsetenv(name))==0);
#endif
}
int main(){
    for(unsigned baud=0;baud<4;++baud){Bus b;b.baud=baud;CHECK(b.status()==0);CHECK(b.memory(0x1234)==0xff);b.send({6});CHECK(b.status()==2);CHECK(b.status()==2);b.send({4});CHECK(b.status()==0);}
    {
        Bus b;b.send({1,0x0c});b.settle();CHECK(b.status()==0);
        b.send({2,0,0x20,0x55});b.settle();CHECK(b.memory(0x20)==0xff);
        b.send({6});CHECK(b.status()==2);b.send({2,0,0x7e,0x11,0x22,0x33,0x44});
        CHECK(b.status()==3);CHECK(b.memory(0x7e)==0xff);b.settle();CHECK(b.status()==0);
        CHECK(b.memory(0x7e)==0x11 && b.memory(0x7f)==0x22 && b.memory(0)==0x33 && b.memory(1)==0x44 && b.memory(0x80)==0xff);
        b.send({6});b.send({2,0xff,0xff,0x66});b.settle();
        b.byte(3,true);b.byte(0xff,true);b.byte(0xff,true);CHECK(b.byte(0,true)==0x66);CHECK(b.byte(0,false)==0x33);
        b.send({6});b.send({1,4});CHECK(b.status()==3);b.settle();CHECK(b.status()==4);
        b.send({6});b.send({2,0xc0,0,0x77});CHECK(b.status()==6);b.settle();CHECK(b.memory(0xc000)==0xff);
        b.send({2,0,2,0x88});b.settle();CHECK(b.memory(2)==0x88 && b.status()==4);
        b.send({6});b.send({1,0x80});b.settle();CHECK(b.status()==0x80);b.send({6});b.send({1,0});b.settle();CHECK(b.status()==0);
        b.send({6});b.send({2,0,3});CHECK(b.status()==2); // truncated write retains WEL
        b.byte(6,true);CHECK(dev_card_write(&b.card,1,0x040001a0,2,0)==DEV_CARD_OK);CHECK(b.status()==2);
        b.byte(0x9f,true);for(unsigned i=0;i<4;++i)CHECK(b.byte(0,i!=3)==0xff);
        CHECK(dev_card_advance(&b.card,b.tick-1)==DEV_CARD_CLOCK);
    }
    {
        const auto path=std::filesystem::temp_directory_path()/("ivalice-save-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        CHECK(std::filesystem::create_directory(path));const auto file=path/std::filesystem::path(u8"authored-\u00e9.sav");
        const auto utf8=file.u8string();std::string name(utf8.begin(),utf8.end());
        {
            Bus b(dev_save_create_file(name.c_str()));CHECK(std::filesystem::file_size(file)==65536);CHECK(!dev_save_create_file(name.c_str()));
            b.send({6});b.send({2,0x12,0x34,0x5a});
            // Close before the program deadline: no pending page reaches disk.
        }
        {std::ifstream in(file,std::ios::binary);in.seekg(0x1234);CHECK(in.get()==0xff);}
        CHECK(std::filesystem::remove(file));
        {
            Bus b(dev_save_create_file(name.c_str()));b.send({6});b.send({2,0x12,0x34,0x5a});
            b.settle();CHECK(b.memory(0x1234)==0x5a);
        }
        {std::ifstream in(file,std::ios::binary);in.seekg(0x1234);CHECK(in.get()==0x5a);}
        CHECK(!dev_save_create_file(name.c_str()));CHECK(std::filesystem::file_size(file)==65536);
        {std::ifstream in(file,std::ios::binary);in.seekg(0x1234);CHECK(in.get()==0x5a);}
        CHECK(std::filesystem::remove(file));CHECK(std::filesystem::remove(path));
    }
    {
        const auto root=std::filesystem::temp_directory_path()/("ivalice-save-import-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        CHECK(std::filesystem::create_directory(root));
        const auto source=root/std::filesystem::path(u8"source-\u00e9.bin"),destination=root/"scratch.bin";
        const auto utf8=source.u8string();const std::string input(utf8.begin(),utf8.end());
        const auto output=destination.string();
        std::vector<char> authored(65536);for(size_t i=0;i<authored.size();++i)authored[i]=static_cast<char>(i*17u+3u);
        auto write=[&](const std::filesystem::path& path,const std::vector<char>& bytes){std::ofstream out(path,std::ios::binary);out.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));CHECK(bool(out));};
        auto read=[](const std::filesystem::path& path){std::ifstream in(path,std::ios::binary);return std::vector<char>(std::istreambuf_iterator<char>(in),{});};
        write(source,authored);
        CHECK(!dev_save_create_file_from(nullptr,output.c_str()));CHECK(!dev_save_create_file_from("",output.c_str()));
        CHECK(!dev_save_create_file_from(input.c_str(),nullptr));CHECK(!dev_save_create_file_from(input.c_str(),""));
        CHECK(!dev_save_create_file_from(input.c_str(),input.c_str()));CHECK(read(source)==authored);
        {
            Bus b(dev_save_create_file_from(input.c_str(),output.c_str()));
            CHECK(read(source)==authored);
            CHECK(std::filesystem::file_size(destination)==65536);
            CHECK(b.memory(0x1234)==static_cast<uint8_t>(authored[0x1234]));
        }
        CHECK(read(destination)==authored && read(source)==authored);
        CHECK(std::filesystem::remove(destination));
        {
            Bus b(dev_save_create_file_from(input.c_str(),output.c_str()));
            b.send({6});b.send({2,0x12,0x34,0xa7});b.settle();CHECK(b.memory(0x1234)==0xa7);
        }
        auto changed=authored;changed[0x1234]=static_cast<char>(0xa7);
        CHECK(read(destination)==changed && read(source)==authored);
        CHECK(!dev_save_create_file_from(input.c_str(),output.c_str()));CHECK(read(destination)==changed);
        CHECK(std::filesystem::remove(destination));
        // Existing hardlink destination aliases source: exclusive creation rejects it.
        std::filesystem::create_hard_link(source,destination);
        CHECK(!dev_save_create_file_from(input.c_str(),output.c_str()));CHECK(read(source)==authored);
        CHECK(std::filesystem::remove(destination));
        // File symlink cases are checked where host permissions permit creation.
        std::error_code ec;std::filesystem::create_symlink(source,destination,ec);
        if(!ec){
            CHECK(!dev_save_create_file_from(input.c_str(),output.c_str()));
            const auto alias=destination.string(),fresh=(root/"alias-copy.bin").string();
            CHECK(!dev_save_create_file_from(alias.c_str(),fresh.c_str()));CHECK(!std::filesystem::exists(fresh));
            CHECK(std::filesystem::remove(destination));
        }
        for(size_t size:{size_t(0),size_t(65535),size_t(65537)}){
            write(source,std::vector<char>(size,'x'));
            CHECK(!dev_save_create_file_from(input.c_str(),output.c_str()));CHECK(!std::filesystem::exists(destination));
            CHECK(read(source)==std::vector<char>(size,'x'));
        }
        CHECK(std::filesystem::remove(source));
        CHECK(!dev_save_create_file_from(input.c_str(),output.c_str()));CHECK(!std::filesystem::exists(destination));
        const auto directory=root.string();CHECK(!dev_save_create_file_from(directory.c_str(),output.c_str()));
        write(source,authored);
        const auto absent=(root/"missing"/"scratch.bin").string();CHECK(!dev_save_create_file_from(input.c_str(),absent.c_str()));CHECK(read(source)==authored);
        environment("IVALICE_DEV_SAVE_FILE",nullptr);environment("IVALICE_DEV_SAVE_SOURCE",input.c_str());
        CHECK(!dev_save_create_run());CHECK(read(source)==authored);
        environment("IVALICE_DEV_SAVE_SOURCE",nullptr);environment("IVALICE_DEV_SAVE_FILE",output.c_str());
        {Bus b(dev_save_create_run());CHECK(b.memory(0x1234)==0xff);}
        CHECK(read(destination)==std::vector<char>(65536,static_cast<char>(0xff)));CHECK(std::filesystem::remove(destination));
        environment("IVALICE_DEV_SAVE_SOURCE",input.c_str());
        {Bus b(dev_save_create_run());CHECK(b.memory(0x1234)==static_cast<uint8_t>(authored[0x1234]));}
        CHECK(read(source)==authored && read(destination)==authored);
        CHECK(!dev_save_create_run());CHECK(read(source)==authored);CHECK(std::filesystem::remove(destination));
        environment("IVALICE_DEV_SAVE_FILE",nullptr);environment("IVALICE_DEV_SAVE_SOURCE",nullptr);
        CHECK(std::filesystem::remove(source));CHECK(std::filesystem::remove(root));
    }
    {
        auto* save=dev_save_create_blank();CHECK(save);auto bus=dev_save_interface(save);uint8_t reply=0;
        CHECK(bus.transfer(bus.context,0xff,1,&reply)==DEV_CARD_SAVE_COMMAND);dev_save_destroy(save);
    }
    std::printf("SAVE_PASS checks=%u\n",checks);return 0;
}
