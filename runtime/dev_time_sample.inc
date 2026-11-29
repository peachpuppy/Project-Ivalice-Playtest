/* IVALICE_DEV_TIME_SAMPLE: opt-in host-time sampler (diagnostic only); see dev_time_sample.h.
 * Included once by dev_perf.cpp (a C++ file that every dev boot target links), so no
 * build file has to list a new source. Design and results:
 * docs/DEV_LOG_TIME_BUDGET_20261126.md.
 *
 * How a sample is taken (Windows x64): the helper thread waits on a high-resolution
 * timer, suspends the run thread, reads its registers, walks its stack with the x64
 * unwind tables (the executable's own exception directory, looked up here without any
 * lock; other modules through RtlLookupFunctionEntry), resumes it and appends
 * {guest frame, tags, depth, addresses} to a preallocated buffer. Nothing is allocated,
 * printed or locked while the run thread is suspended. The time from "suspend" to
 * "resume" is summed: that is how long the game thread was stopped by the sampler.
 *
 * samples.bin layout (little-endian): header "IVTS0001", uint64 exe base, uint32 record
 * count, uint32 interval_us; then per record: uint32 frame, uint8 tag0, uint8 tag1,
 * uint8 depth, uint8 flags (1 = stack walk stopped early), then depth uint64 addresses
 * (the first is the instruction pointer, the others are return addresses). */
#include "dev_time_sample.h"
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable:4996) /* getenv, fopen */
#endif
#if defined(_WIN32) && defined(_M_X64)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
namespace {
constexpr unsigned TS_DEPTH=48;
struct TsState {
    bool on=false,finished=false;
    char* prefix=nullptr;
    HANDLE target=nullptr,thread=nullptr,timer=nullptr;
    volatile LONG stop=0;
    unsigned interval_us=1000,mode=2; /* IVALICE_DEV_TIME_SAMPLE_MODE: 0 timer only, 1 suspend/resume only, 2 full */
    const unsigned* tags[2]={nullptr,nullptr};
    uint64_t (*frames)(void)=nullptr;
    uint8_t* buf=nullptr;size_t cap=0,used=0;
    uint32_t records=0;
    uint64_t dropped=0,failed=0,truncated=0,foreign_leaf=0;
    uintptr_t exe=0;size_t exe_size=0;
    const RUNTIME_FUNCTION* pdata=nullptr;size_t pdata_count=0;
    ULONG_PTR stack_lo=0,stack_hi=0;
    LARGE_INTEGER freq{},t0{};
    uint64_t stopped_ticks=0,max_stopped=0;
    FILETIME create{},kernel0{},user0{},pkernel0{},puser0{};
    /* IVALICE_DEV_TIME_SAMPLE_THREAD=3d: 1 = waiting for the 3D render thread to adopt the
     * sampler, 2 = adopting, 3 = closed (finish ran first), 4 = adopted. */
    volatile LONG adopt=0;
};
TsState ts;
const RUNTIME_FUNCTION* ts_exe_entry(uintptr_t pc){
    const DWORD rva=(DWORD)(pc-ts.exe);
    size_t lo=0,hi=ts.pdata_count;
    while(lo<hi){
        const size_t mid=(lo+hi)/2;const RUNTIME_FUNCTION* f=&ts.pdata[mid];
        if(rva<f->BeginAddress)hi=mid;else if(rva>=f->EndAddress)lo=mid+1;else return f;
    }
    return nullptr;
}
/* Walks the suspended thread's stack; returns the number of addresses written. */
unsigned ts_walk(CONTEXT* ctx,uint64_t* out,uint8_t* flags){
    unsigned depth=0;
    while(depth<TS_DEPTH){
        const uintptr_t pc=(uintptr_t)ctx->Rip;
        if(!pc)break;
        out[depth++]=pc;
        if(ctx->Rsp<ts.stack_lo || ctx->Rsp+8>ts.stack_hi){*flags|=1;break;}
        const RUNTIME_FUNCTION* f=nullptr;DWORD64 base=0;
        if(pc-ts.exe<ts.exe_size){f=ts_exe_entry(pc);base=ts.exe;}
        else{if(depth==1)++ts.foreign_leaf;f=RtlLookupFunctionEntry(pc,&base,nullptr);}
        if(!f){
            if(depth!=1){*flags|=1;break;} /* only a leaf function may lack unwind data */
            ctx->Rip=*(const DWORD64*)ctx->Rsp;ctx->Rsp+=8;
        }else{
            PVOID handler_data=nullptr;DWORD64 frame=0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER,base,pc,(PRUNTIME_FUNCTION)f,ctx,&handler_data,&frame,nullptr);
        }
    }
    if(depth==TS_DEPTH)*flags|=1;
    return depth;
}
DWORD WINAPI ts_main(LPVOID){
    uint32_t rng=0x9E3779B9u;
    while(!ts.stop){
        rng=rng*1664525u+1013904223u;
        /* interval +-25%, in 100 ns units (negative = relative) */
        const int64_t us=(int64_t)ts.interval_us*3/4+(int64_t)((rng>>8)%(ts.interval_us/2+1));
        LARGE_INTEGER due;due.QuadPart=-us*10;
        if(!SetWaitableTimer(ts.timer,&due,0,nullptr,nullptr,FALSE)){Sleep(1);}
        else WaitForSingleObject(ts.timer,INFINITE);
        if(ts.stop)break;
        if(ts.mode==0){++ts.failed;continue;} /* overhead test: wake-ups only */
        const size_t need=12+TS_DEPTH*8;
        if(ts.used+need>ts.cap){++ts.dropped;continue;}
        uint8_t* rec=ts.buf+ts.used;uint64_t* pcs=(uint64_t*)(rec+12);uint8_t flags=0;
        LARGE_INTEGER a,b;QueryPerformanceCounter(&a);
        if(SuspendThread(ts.target)==(DWORD)-1){++ts.failed;continue;}
        CONTEXT ctx;memset(&ctx,0,sizeof(ctx));ctx.ContextFlags=CONTEXT_CONTROL|CONTEXT_INTEGER;
        unsigned depth=0;uint32_t frame=0;uint8_t tag0=0xFF,tag1=0xFF;
        if(ts.mode==1){GetThreadContext(ts.target,&ctx);ResumeThread(ts.target);++ts.failed;continue;} /* overhead test */
        if(GetThreadContext(ts.target,&ctx)){
            depth=ts_walk(&ctx,pcs,&flags);
            frame=ts.frames?(uint32_t)ts.frames():0;
            if(ts.tags[0])tag0=(uint8_t)*ts.tags[0];
            if(ts.tags[1])tag1=(uint8_t)*ts.tags[1];
        }
        ResumeThread(ts.target);
        QueryPerformanceCounter(&b);
        const uint64_t stopped=(uint64_t)(b.QuadPart-a.QuadPart);
        ts.stopped_ticks+=stopped;if(stopped>ts.max_stopped)ts.max_stopped=stopped;
        if(!depth){++ts.failed;continue;}
        if(flags&1)++ts.truncated;
        memcpy(rec,&frame,4);rec[4]=tag0;rec[5]=tag1;rec[6]=(uint8_t)depth;rec[7]=flags;
        const uint32_t pad=0;memcpy(rec+8,&pad,4);
        ts.used+=12+depth*8u;++ts.records;
    }
    return 0;
}
double ts_ft(FILETIME f){return (double)(((uint64_t)f.dwHighDateTime<<32)|f.dwLowDateTime)/1e7;}
FILE* ts_open(const char* suffix,const char* mode){
    const size_t n=strlen(ts.prefix)+strlen(suffix)+1;char* path=(char*)malloc(n);
    if(!path)return nullptr;
    snprintf(path,n,"%s%s",ts.prefix,suffix);FILE* f=fopen(path,mode);
    if(!f)fprintf(stderr,"DEV_TIME_SAMPLE unwritable path=%s\n",path);
    free(path);return f;
}
/* Starts sampling the calling thread (setup has filled everything else). */
void ts_start_on_current_thread(){
    GetCurrentThreadStackLimits(&ts.stack_lo,&ts.stack_hi);
    ts.target=OpenThread(THREAD_SUSPEND_RESUME|THREAD_GET_CONTEXT|THREAD_QUERY_INFORMATION,FALSE,GetCurrentThreadId());
    if(!ts.target){fprintf(stderr,"DEV_TIME_SAMPLE setup failed error=%lu\n",GetLastError());exit(2);}
    QueryPerformanceCounter(&ts.t0);
    FILETIME e;GetThreadTimes(ts.target,&ts.create,&e,&ts.kernel0,&ts.user0);
    FILETIME pc,pe;GetProcessTimes(GetCurrentProcess(),&pc,&pe,&ts.pkernel0,&ts.puser0);
    ts.thread=CreateThread(nullptr,0,ts_main,nullptr,0,nullptr);
    if(!ts.thread){fprintf(stderr,"DEV_TIME_SAMPLE thread failed error=%lu\n",GetLastError());exit(2);}
    SetThreadPriority(ts.thread,THREAD_PRIORITY_HIGHEST);
}
} // namespace
extern "C" void dev_time_sample_setup(const unsigned* const* tags,unsigned tag_count,uint64_t (*frames)(void)){
    const char* prefix=getenv("IVALICE_DEV_TIME_SAMPLE");
    if(!prefix || !*prefix || ts.on)return;
    const char* interval=getenv("IVALICE_DEV_TIME_SAMPLE_US");
    ts.interval_us=interval && *interval?(unsigned)strtoul(interval,nullptr,10):1000u;
    if(ts.interval_us<100u || ts.interval_us>100000u){fprintf(stderr,"DEV_TIME_SAMPLE interval must be 100..100000 us\n");exit(2);}
    const char* mode=getenv("IVALICE_DEV_TIME_SAMPLE_MODE");
    if(mode && *mode)ts.mode=(unsigned)strtoul(mode,nullptr,10);
    if(ts.mode>2u){fprintf(stderr,"DEV_TIME_SAMPLE_MODE must be 0, 1 or 2\n");exit(2);}
    {const size_t n=strlen(prefix)+1;ts.prefix=(char*)malloc(n);if(!ts.prefix)exit(2);memcpy(ts.prefix,prefix,n);}
    /* IVALICE_DEV_TIME_SAMPLE_THREAD=3d samples the 3D render thread instead of this one; that
     * thread calls dev_time_sample_adopt_thread (staged GPU3D_Soft.cpp) at its next frame. */
    const char* which=getenv("IVALICE_DEV_TIME_SAMPLE_THREAD");
    bool render3d=false;
    if(which && *which && strcmp(which,"game")){
        if(strcmp(which,"3d")){fprintf(stderr,"DEV_TIME_SAMPLE_THREAD must be game or 3d\n");exit(2);}
        render3d=true;
    }
    if(!render3d)for(unsigned i=0;i<tag_count && i<2;++i)ts.tags[i]=tags[i];
    ts.frames=frames;
    ts.exe=(uintptr_t)GetModuleHandleW(nullptr);
    const IMAGE_DOS_HEADER* dos=(const IMAGE_DOS_HEADER*)ts.exe;
    const IMAGE_NT_HEADERS64* nt=(const IMAGE_NT_HEADERS64*)(ts.exe+dos->e_lfanew);
    ts.exe_size=nt->OptionalHeader.SizeOfImage;
    const IMAGE_DATA_DIRECTORY dir=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    ts.pdata=(const RUNTIME_FUNCTION*)(ts.exe+dir.VirtualAddress);ts.pdata_count=dir.Size/sizeof(RUNTIME_FUNCTION);
    /* 96 MiB holds ~240,000 full-depth samples (4 minutes at 1 kHz); later samples are
     * counted as dropped. */
    ts.cap=(size_t)96<<20;ts.buf=(uint8_t*)VirtualAlloc(nullptr,ts.cap,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);
    ts.timer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
    if(!ts.buf || !ts.timer){fprintf(stderr,"DEV_TIME_SAMPLE setup failed error=%lu\n",GetLastError());exit(2);}
    QueryPerformanceFrequency(&ts.freq);
    ts.on=true;
    if(render3d){
        InterlockedExchange(&ts.adopt,1);
        fprintf(stderr,"DEV_TIME_SAMPLE on prefix=%s interval_us=%u mode=%u pdata=%zu thread=3d (waiting)\n",ts.prefix,ts.interval_us,ts.mode,ts.pdata_count);
        return;
    }
    ts_start_on_current_thread();
    fprintf(stderr,"DEV_TIME_SAMPLE on prefix=%s interval_us=%u mode=%u pdata=%zu\n",ts.prefix,ts.interval_us,ts.mode,ts.pdata_count);
}
/* Called by the 3D render thread at each frame; does something only once, and only when
 * IVALICE_DEV_TIME_SAMPLE_THREAD=3d is waiting for it. */
extern "C" void dev_time_sample_adopt_thread(void){
    if(ts.adopt!=1 || InterlockedCompareExchange(&ts.adopt,2,1)!=1)return;
    ts_start_on_current_thread();
    InterlockedExchange(&ts.adopt,4);
    fprintf(stderr,"DEV_TIME_SAMPLE adopted the 3D render thread\n");
}
extern "C" void dev_time_sample_finish(void){
    if(!ts.on || ts.finished)return;
    ts.finished=true;
    /* 3d: close a pending adoption, or wait until a running one has started its thread. */
    while(InterlockedCompareExchange(&ts.adopt,3,1)==2)Sleep(1);
    if(!ts.thread){fprintf(stderr,"DEV_TIME_SAMPLE records=0 (the 3D render thread never started a frame)\n");return;}
    InterlockedExchange(&ts.stop,1);
    WaitForSingleObject(ts.thread,INFINITE);
    LARGE_INTEGER t1;QueryPerformanceCounter(&t1);
    const double hz=(double)ts.freq.QuadPart,wall=(double)(t1.QuadPart-ts.t0.QuadPart)/hz;
    FILETIME c,e,k,u,pk,pu;GetThreadTimes(ts.target,&c,&e,&k,&u);GetProcessTimes(GetCurrentProcess(),&c,&e,&pk,&pu);
    const double thread_cpu=ts_ft(k)-ts_ft(ts.kernel0)+ts_ft(u)-ts_ft(ts.user0),thread_kernel=ts_ft(k)-ts_ft(ts.kernel0);
    const double process_cpu=ts_ft(pk)-ts_ft(ts.pkernel0)+ts_ft(pu)-ts_ft(ts.puser0);
    FILE* bin=ts_open(".samples.bin","wb");
    if(bin){
        const uint64_t base=ts.exe;fwrite("IVTS0001",1,8,bin);fwrite(&base,8,1,bin);fwrite(&ts.records,4,1,bin);
        const uint32_t iv=ts.interval_us;fwrite(&iv,4,1,bin);fwrite(ts.buf,1,ts.used,bin);fclose(bin);
    }
    FILE* mods=ts_open(".modules.txt","w");
    if(mods){
        HMODULE list[512];DWORD bytes=0;
        if(K32EnumProcessModules(GetCurrentProcess(),list,sizeof(list),&bytes)){
            for(DWORD i=0;i<bytes/sizeof(HMODULE) && i<512;++i){
                MODULEINFO mi;wchar_t path[1024];
                if(!K32GetModuleInformation(GetCurrentProcess(),list[i],&mi,sizeof(mi)))continue;
                if(!K32GetModuleFileNameExW(GetCurrentProcess(),list[i],path,1024))path[0]=0;
                fprintf(mods,"%016llx %08lx %ls\n",(unsigned long long)(uintptr_t)mi.lpBaseOfDll,(unsigned long)mi.SizeOfImage,path);
            }
        }
        fclose(mods);
    }
    const double stopped=(double)ts.stopped_ticks/hz;
    const double mean_us=ts.records?stopped*1e6/(double)(ts.records+ts.failed):0;
    FILE* meta=ts_open(".meta.txt","w");
    if(meta){
        fprintf(meta,"interval_us=%u\nrecords=%u\ndropped=%llu\nfailed=%llu\ntruncated=%llu\nforeign_leaf=%llu\nwall_seconds=%.6f\n"
            "stopped_seconds=%.6f\nstopped_mean_us=%.3f\nstopped_max_us=%.3f\nthread_cpu_seconds=%.6f\nthread_kernel_seconds=%.6f\n"
            "process_cpu_seconds=%.6f\nexe_base=%016llx\nexe_size=%zu\npdata=%zu\n",
            ts.interval_us,ts.records,(unsigned long long)ts.dropped,(unsigned long long)ts.failed,(unsigned long long)ts.truncated,
            (unsigned long long)ts.foreign_leaf,wall,stopped,mean_us,(double)ts.max_stopped*1e6/hz,thread_cpu,thread_kernel,process_cpu,
            (unsigned long long)ts.exe,ts.exe_size,ts.pdata_count);
        fclose(meta);
    }
    fprintf(stderr,"DEV_TIME_SAMPLE records=%u dropped=%llu failed=%llu truncated=%llu wall=%.3f stopped=%.3f (mean %.1f us, max %.1f us) "
        "thread_cpu=%.3f thread_kernel=%.3f process_cpu=%.3f\n",ts.records,(unsigned long long)ts.dropped,(unsigned long long)ts.failed,
        (unsigned long long)ts.truncated,wall,stopped,mean_us,(double)ts.max_stopped*1e6/hz,thread_cpu,thread_kernel,process_cpu);
}
#else
extern "C" void dev_time_sample_adopt_thread(void){}
extern "C" void dev_time_sample_setup(const unsigned* const*,unsigned,uint64_t (*)(void)){
    const char* prefix=getenv("IVALICE_DEV_TIME_SAMPLE");
    if(prefix && *prefix)fprintf(stderr,"DEV_TIME_SAMPLE unsupported on this platform (Windows x64 only); ignored\n");
}
extern "C" void dev_time_sample_finish(void){}
#endif
#ifdef _MSC_VER
#pragma warning(pop)
#endif
