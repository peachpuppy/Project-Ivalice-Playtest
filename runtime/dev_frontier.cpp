#include "dev_frontier.h"
#include <filesystem>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
static std::string output_directory(){
#ifdef _WIN32
    size_t size=0;if(getenv_s(&size,nullptr,0,"IVALICE_DEV_COPY_DIR") || !size || size>32768)return {};
    std::vector<char> bytes(size);
    if(getenv_s(&size,bytes.data(),bytes.size(),"IVALICE_DEV_COPY_DIR"))return {};
    return bytes.data();
#else
    const char* directory=std::getenv("IVALICE_DEV_COPY_DIR");return directory?directory:"";
#endif
}
int dev_copy_requested(){return !output_directory().empty();}
int dev_copy_write_requested(unsigned cpu,uint32_t pc,unsigned thumb,uint32_t runtime,uint32_t source,size_t size){
    const auto directory=output_directory();return directory.empty()?1:dev_copy_write(directory.c_str(),cpu,pc,thumb,runtime,source,size);
}
static FILE* exclusive(const std::filesystem::path& path){
    FILE* file=nullptr;
#ifdef _WIN32
    if(_wfopen_s(&file,path.c_str(),L"wbx")!=0)return nullptr;
#else
    file=std::fopen(path.c_str(),"wbx");
#endif
    return file;
}
int dev_copy_write(const char* directory,unsigned cpu,uint32_t pc,unsigned thumb,uint32_t runtime,uint32_t source,size_t size){
    if(!directory || !size || size>16384 || cpu>1 || thumb>1)return 0;
    try{
        std::filesystem::path dir(directory);
        if(!std::filesystem::is_directory(dir))return 0;
        FILE* metadata=exclusive(dir/"native-copy.json");if(!metadata)return 0;
        const int result=std::fprintf(metadata,"{\"cpu\":%u,\"pc\":%u,\"thumb\":%u,\"runtime_start\":%u,\"source_start\":%u,\"size\":%zu}\n",cpu,pc,thumb,runtime,source,size);
        const int meta_closed=std::fclose(metadata);return result>0 && !meta_closed;
    }catch(const std::filesystem::filesystem_error&){return 0;}
}
