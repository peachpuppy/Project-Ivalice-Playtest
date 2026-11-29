#include "dev_perf.h"
#include "dev_frame_profile.h"
#include <array>
#include <chrono>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <utility>
static bool enabled;
static uint64_t epoch,last_report,last_frame,report_frame,last_paint,last_painted_frame;
static uint64_t paints,unique_paints,max_gap,overshoot;
/* Host time between completed guest frames, per report: the worst frame and how many
 * frames took longer than 1, 1.5 and 2 display periods (16.7/25/33.3 ms). */
static uint64_t frame_stamp,frame_max,frame_over[3];
static std::array<uint64_t,DEV_PERF_COUNT> work{};
static uint64_t now_ns(){
#ifdef IVALICE_DEV_PERF_TEST_NOW
    return IVALICE_DEV_PERF_TEST_NOW();
#else
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
#endif
}
unsigned dev_perf_cpu_enabled,dev_perf_cpu_active,dev_perf_cpu_device_enabled;
/* IVALICE_DEV_FRAME_PROFILE state (dev_frame_profile.h); set up by ivalice_dev_boot.c. */
extern "C" { DevFrameProfileState dev_fprof; }
unsigned dev_perf_native_enabled;
struct NativeRowSample {
    uint32_t count,pc_mode; // Bit zero is the mode; both ARM and Thumb PCs are aligned.
    uint32_t window;        // Samples since the last one-second report (IVALICE_DEV_NATIVE_ENTRY_WINDOW=1 only).
};
struct NativeCpuSamples {
    std::unique_ptr<NativeRowSample[]> rows;
    unsigned count=0;
    uint64_t samples=0;
};
static std::array<NativeCpuSamples,2> native_samples;
static uint64_t native_dropped;
static unsigned native_window_enabled;
static std::array<uint64_t,2> native_window_samples{};
static constexpr unsigned native_window_limit=16;
static constexpr unsigned native_top_limit=32;
static constexpr size_t native_byte_limit=16u*1024u*1024u;
struct CpuStamp {uint64_t ns,render;};
struct CpuPending {
    CpuStamp turn;std::array<CpuStamp,DEV_CPU_PHASE_COUNT> starts{};
    std::array<uint64_t,DEV_CPU_PHASE_COUNT> ns{};unsigned open=0;bool invalid=false;
    std::array<uint64_t,DEV_DEVICE_COUNT> device_sections{};
    CpuStamp device_start{};
    unsigned device_section=DEV_DEVICE_TIMER;
};
struct CpuStats {
    uint64_t turns=0,samples=0,turn_ns=0,render_ns=0,device_ns=0,select_ns=0,bytes_ns=0,native_ns=0,residual_ns=0;
    std::array<uint64_t,DEV_DEVICE_COUNT> device_sections{};
};
static std::array<std::array<CpuStats,DEV_CPU_PATH_COUNT>,2> cpu_stats{};
static CpuPending cpu_pending;
static uint64_t render_total_ns,cpu_dropped;
static uint32_t cpu_rng;
static unsigned cpu_until,cpu_current;
static unsigned cpu_interval(){cpu_rng^=cpu_rng<<13;cpu_rng^=cpu_rng>>17;cpu_rng^=cpu_rng<<5;return 512u+(cpu_rng&1023u);}
static CpuStamp cpu_stamp(){return CpuStamp{now_ns(),render_total_ns};}
static bool cpu_duration(CpuStamp from,CpuStamp to,uint64_t& net){
    if(to.ns<from.ns || to.render<from.render)return false;
    uint64_t wall=to.ns-from.ns,render=to.render-from.render;
    if(render>wall)return false;net=wall-render;return true;
}
static bool setting_enabled(const char* name){
#ifdef _MSC_VER
    size_t length=0;char setting[2]{};
    return !getenv_s(&length,nullptr,0,name) && length==2 && !getenv_s(&length,setting,sizeof(setting),name) && setting[0]=='1';
#else
    const char* setting=std::getenv(name);return setting && setting[0]=='1' && !setting[1];
#endif
}
void dev_perf_reset(){
    enabled=setting_enabled("IVALICE_DEV_PERFORMANCE");
    epoch=last_report=enabled?now_ns():0;last_frame=report_frame=last_paint=0;
    frame_stamp=epoch;frame_max=frame_over[0]=frame_over[1]=frame_over[2]=0;
    last_painted_frame=UINT64_MAX;paints=unique_paints=max_gap=overshoot=0;work.fill(0);
    dev_perf_cpu_active=0;cpu_pending={};cpu_stats={};cpu_dropped=render_total_ns=0;cpu_current=0;
    cpu_rng=0x6d2b79f5u;cpu_until=cpu_interval();
    dev_perf_cpu_enabled=enabled && setting_enabled("IVALICE_DEV_CPU_SAMPLE");
    dev_perf_cpu_device_enabled=dev_perf_cpu_enabled && setting_enabled("IVALICE_DEV_CPU_DEVICE_SAMPLE");
    dev_perf_native_enabled=dev_perf_cpu_enabled && setting_enabled("IVALICE_DEV_NATIVE_ENTRY_SAMPLE");
    native_samples={};native_dropped=0;
    native_window_enabled=dev_perf_native_enabled && setting_enabled("IVALICE_DEV_NATIVE_ENTRY_WINDOW");
    native_window_samples={};
}
void dev_perf_native_prepare(unsigned cpu0_rows,unsigned cpu1_rows){
    if(!dev_perf_native_enabled)return;
    native_samples[0].count=cpu0_rows;
    native_samples[1].count=cpu1_rows;
    const uint64_t rows=static_cast<uint64_t>(cpu0_rows)+cpu1_rows;
    if(!cpu0_rows || !cpu1_rows || rows>native_byte_limit/sizeof(NativeRowSample))return;
    std::unique_ptr<NativeRowSample[]> cpu0(new(std::nothrow) NativeRowSample[cpu0_rows]());
    if(!cpu0)return;
    std::unique_ptr<NativeRowSample[]> cpu1(new(std::nothrow) NativeRowSample[cpu1_rows]());
    if(!cpu1)return;
    native_samples[0].rows=std::move(cpu0);
    native_samples[1].rows=std::move(cpu1);
}
void dev_perf_native_entry(unsigned cpu,unsigned row,uint32_t pc,unsigned thumb){
    if(!dev_perf_native_enabled || !dev_perf_cpu_active)return;
    if(cpu>=native_samples.size() || cpu!=cpu_current || thumb>1 || (pc&(thumb?1u:3u))){
        ++native_dropped;return;
    }
    auto& bank=native_samples[cpu];
    if(!bank.rows || row>=bank.count){++native_dropped;return;}
    auto& sample=bank.rows[row];
    const uint32_t pc_mode=pc|thumb;
    if(sample.count==UINT32_MAX || (sample.count && sample.pc_mode!=pc_mode)){
        ++native_dropped;return;
    }
    sample.pc_mode=pc_mode;
    ++sample.count;++bank.samples;
    if(native_window_enabled){++sample.window;++native_window_samples[cpu];}
}
static std::array<unsigned,native_top_limit> native_top_rows(const NativeCpuSamples& bank,bool window=false){
    std::array<unsigned,native_top_limit> ranks;
    ranks.fill(UINT_MAX);
    if(!bank.rows)return ranks;
    const auto value=[&](unsigned row){return window?bank.rows[row].window:bank.rows[row].count;};
    for(unsigned row=0;row<bank.count;++row){
        if(!value(row))continue;
        unsigned candidate=row;
        for(unsigned& rank:ranks){
            if(rank==UINT_MAX){rank=candidate;break;}
            const auto candidate_count=value(candidate);
            const auto ranked_count=value(rank);
            if(candidate_count>ranked_count || (candidate_count==ranked_count && candidate<rank))
                std::swap(candidate,rank);
        }
    }
    return ranks;
}
static void report_native_samples(){
    const uint64_t total=native_samples[0].samples+native_samples[1].samples;
    const unsigned available=native_samples[0].rows && native_samples[1].rows;
    std::fprintf(stderr,"DEV_NATIVE_ENTRY_SAMPLE available=%u total=%llu dropped=%llu\n",
        available,static_cast<unsigned long long>(total),static_cast<unsigned long long>(native_dropped));
    for(unsigned cpu=0;cpu<native_samples.size();++cpu){
        const auto& bank=native_samples[cpu];
        std::fprintf(stderr,"DEV_NATIVE_ENTRY_SAMPLE cpu=%u rows=%u samples=%llu\n",
            cpu,bank.count,static_cast<unsigned long long>(bank.samples));
        const auto ranks=native_top_rows(bank);
        for(unsigned i=0;i<ranks.size() && ranks[i]!=UINT_MAX;++i){
            const unsigned row=ranks[i];
            const auto& sample=bank.rows[row];
            std::fprintf(stderr,"DEV_NATIVE_ENTRY_TOP cpu=%u rank=%u row=%u pc=%08x mode=%s samples=%u\n",
                cpu,i+1,row,static_cast<unsigned>(sample.pc_mode&~1u),sample.pc_mode&1u?"Thumb":"ARM",
                static_cast<unsigned>(sample.count));
        }
    }
}
/* Opt-in per-report breakdown: the busiest native entries of the last report
 * interval, so a slow stretch can be attributed without a separate run. */
static void report_native_window(){
    for(unsigned cpu=0;cpu<native_samples.size();++cpu){
        auto& bank=native_samples[cpu];
        if(!bank.rows)continue;
        std::fprintf(stderr,"DEV_NATIVE_ENTRY_WINDOW frame=%llu cpu=%u samples=%llu\n",static_cast<unsigned long long>(last_frame),
            cpu,static_cast<unsigned long long>(native_window_samples[cpu]));
        const auto ranks=native_top_rows(bank,true);
        for(unsigned i=0;i<native_window_limit && ranks[i]!=UINT_MAX;++i){
            const auto& sample=bank.rows[ranks[i]];
            std::fprintf(stderr,"DEV_NATIVE_ENTRY_WINDOW_TOP frame=%llu cpu=%u rank=%u pc=%08x mode=%s samples=%u\n",
                static_cast<unsigned long long>(last_frame),cpu,i+1,static_cast<unsigned>(sample.pc_mode&~1u),
                sample.pc_mode&1u?"Thumb":"ARM",static_cast<unsigned>(sample.window));
        }
        for(unsigned row=0;row<bank.count;++row)bank.rows[row].window=0;
        native_window_samples[cpu]=0;
    }
}
uint64_t dev_perf_clock(){return enabled?now_ns():0;}
void dev_perf_add(unsigned category,uint64_t begin){
    if(enabled && begin && category<DEV_PERF_COUNT){uint64_t elapsed=now_ns()-begin;work[category]+=elapsed;
        if(dev_perf_cpu_enabled && (category==DEV_PERF_2D || category==DEV_PERF_3D))render_total_ns+=elapsed;}
}
void dev_perf_cpu_begin(unsigned cpu){
    if(!dev_perf_cpu_enabled)return;cpu_current=cpu;
    if(--cpu_until)return;cpu_until=cpu_interval();cpu_pending={};cpu_pending.turn=cpu_stamp();dev_perf_cpu_active=1;
}
void dev_perf_cpu_phase_begin(unsigned phase){
    if(!dev_perf_cpu_active)return;
    if(phase>=DEV_CPU_PHASE_COUNT || (cpu_pending.open&(1u<<phase))){cpu_pending.invalid=true;return;}
    cpu_pending.starts[phase]=cpu_stamp();cpu_pending.open|=1u<<phase;
    if(phase==DEV_CPU_DEVICE && dev_perf_cpu_device_enabled){
        cpu_pending.device_section=DEV_DEVICE_TIMER;
        cpu_pending.device_start=cpu_pending.starts[phase];
    }
}
static void cpu_device_finish(CpuStamp end){
    uint64_t net=0;
    if(!cpu_duration(cpu_pending.device_start,end,net))cpu_pending.invalid=true;
    else cpu_pending.device_sections[cpu_pending.device_section]+=net;
}
void dev_perf_cpu_device_next(unsigned section){
    if(!dev_perf_cpu_active || !dev_perf_cpu_device_enabled)return;
    if(!(cpu_pending.open&(1u<<DEV_CPU_DEVICE)) ||
       section<=cpu_pending.device_section || section>=DEV_DEVICE_COUNT){
        cpu_pending.invalid=true;return;
    }
    CpuStamp end=cpu_stamp();
    cpu_device_finish(end);
    cpu_pending.device_section=section;
    cpu_pending.device_start=end;
}
void dev_perf_cpu_phase_end(unsigned phase){
    if(!dev_perf_cpu_active)return;
    if(phase>=DEV_CPU_PHASE_COUNT || !(cpu_pending.open&(1u<<phase))){cpu_pending.invalid=true;return;}
    uint64_t net=0;
    CpuStamp end=cpu_stamp();
    if(phase==DEV_CPU_DEVICE && dev_perf_cpu_device_enabled)cpu_device_finish(end);
    if(!cpu_duration(cpu_pending.starts[phase],end,net))cpu_pending.invalid=true;
    else cpu_pending.ns[phase]+=net;
    cpu_pending.open&=~(1u<<phase);
}
static void cpu_drop_active(){if(dev_perf_cpu_active){++cpu_dropped;dev_perf_cpu_active=0;}}
void dev_perf_cpu_end(unsigned path){
    if(!dev_perf_cpu_enabled)return;
    if(cpu_current>=2 || path>=DEV_CPU_PATH_COUNT){cpu_drop_active();return;}
    CpuStats& out=cpu_stats[cpu_current][path];++out.turns;if(!dev_perf_cpu_active)return;
    CpuStamp end=cpu_stamp();dev_perf_cpu_active=0;uint64_t turn=0;const auto& n=cpu_pending.ns;
    uint64_t attributed=n[DEV_CPU_DEVICE]+n[DEV_CPU_SELECT]+n[DEV_CPU_NATIVE_FN];
    if(cpu_pending.invalid || cpu_pending.open || !cpu_duration(cpu_pending.turn,end,turn) || n[DEV_CPU_BYTES]>n[DEV_CPU_SELECT] || attributed>turn){++cpu_dropped;return;}
    if(dev_perf_cpu_device_enabled){
        uint64_t device_sum=0;
        for(uint64_t ns:cpu_pending.device_sections)device_sum+=ns;
        if(device_sum!=n[DEV_CPU_DEVICE]){++cpu_dropped;return;}
        for(unsigned i=0;i<DEV_DEVICE_COUNT;++i)out.device_sections[i]+=cpu_pending.device_sections[i];
    }
    ++out.samples;out.turn_ns+=turn;out.render_ns+=end.render-cpu_pending.turn.render;
    out.device_ns+=n[DEV_CPU_DEVICE];out.select_ns+=n[DEV_CPU_SELECT];out.bytes_ns+=n[DEV_CPU_BYTES];
    out.native_ns+=n[DEV_CPU_NATIVE_FN];out.residual_ns+=turn-attributed;
}
void dev_perf_pacing(uint64_t actual,uint64_t requested){if(enabled){work[DEV_PERF_SLEEP]+=actual;if(actual>requested)overshoot+=actual-requested;}}
void dev_perf_painted(uint64_t frame){
    if(!enabled)return;uint64_t now=now_ns();++paints;
    if(frame && frame!=last_painted_frame){++unique_paints;last_painted_frame=frame;}
    if(last_paint && now-last_paint>max_gap)max_gap=now-last_paint;last_paint=now;
}
static void report(uint64_t now){
    uint64_t duration=now-last_report;
    uint64_t attributed=work[DEV_PERF_2D]+work[DEV_PERF_3D]+work[DEV_PERF_WINDOW]+work[DEV_PERF_SLEEP];
    std::fprintf(stderr,"DEV_PERF elapsed=%.6f seconds=%.6f frame=%llu guest_frames=%llu paints=%llu unique_paints=%llu repaints=%llu max_paint_gap_ms=%.3f render2d_ms=%.3f render3d_ms=%.3f window_ms=%.3f paint_ms=%.3f sleep_ms=%.3f overshoot_ms=%.3f other_ms=%.3f\n",
        double(now-epoch)/1e9,double(duration)/1e9,static_cast<unsigned long long>(last_frame),static_cast<unsigned long long>(last_frame-report_frame),
        static_cast<unsigned long long>(paints),static_cast<unsigned long long>(unique_paints),static_cast<unsigned long long>(paints-unique_paints),double(max_gap)/1e6,
        double(work[DEV_PERF_2D])/1e6,double(work[DEV_PERF_3D])/1e6,double(work[DEV_PERF_WINDOW])/1e6,double(work[DEV_PERF_PAINT])/1e6,
        double(work[DEV_PERF_SLEEP])/1e6,double(overshoot)/1e6,double(duration>attributed?duration-attributed:0)/1e6);
    if(dev_perf_cpu_enabled){
        static const char* paths[]={"native","dma","halt","gx","irq_enter","irq_return","stop"};
        for(unsigned cpu=0;cpu<2;++cpu)for(unsigned path=0;path<DEV_CPU_PATH_COUNT;++path){const CpuStats& s=cpu_stats[cpu][path];if(!s.turns)continue;
            std::fprintf(stderr,"DEV_CPU_SAMPLE cpu=%u path=%s turns=%llu samples=%llu sampled_nonrender_ms=%.6f excluded_render_ms=%.6f device_ms=%.6f selection_total_ms=%.6f selection_exclusive_ms=%.6f valid_bytes_ms=%.6f native_fn_ms=%.6f residual_ms=%.6f\n",
                cpu,paths[path],static_cast<unsigned long long>(s.turns),static_cast<unsigned long long>(s.samples),double(s.turn_ns)/1e6,double(s.render_ns)/1e6,
                double(s.device_ns)/1e6,double(s.select_ns)/1e6,double(s.select_ns-s.bytes_ns)/1e6,double(s.bytes_ns)/1e6,double(s.native_ns)/1e6,double(s.residual_ns)/1e6);
            if(dev_perf_cpu_device_enabled && s.samples){
                const auto& d=s.device_sections;
                std::fprintf(stderr,"DEV_CPU_DEVICE_SAMPLE cpu=%u path=%s samples=%llu timer_ms=%.6f math_spi_ms=%.6f raster_rtc_wifi_ms=%.6f video_audio_ms=%.6f card_ms=%.6f geometry_irq_ms=%.6f\n",
                    cpu,paths[path],static_cast<unsigned long long>(s.samples),
                    double(d[DEV_DEVICE_TIMER])/1e6,double(d[DEV_DEVICE_MATH_SPI])/1e6,
                    double(d[DEV_DEVICE_RASTER_RTC_WIFI])/1e6,double(d[DEV_DEVICE_VIDEO_AUDIO])/1e6,
                    double(d[DEV_DEVICE_CARD])/1e6,double(d[DEV_DEVICE_GEOMETRY_IRQ])/1e6);
            }
        }
        std::fprintf(stderr,"DEV_CPU_SAMPLE dropped=%llu\n",static_cast<unsigned long long>(cpu_dropped));
        cpu_stats={};cpu_dropped=0; // Pending turn/cumulative rendering survive a mid-phase report.
    }
    if(native_window_enabled)report_native_window();
    std::fprintf(stderr,"DEV_PERF_FRAMES frame=%llu max_frame_ms=%.3f over_16_7ms=%llu over_25ms=%llu over_33ms=%llu\n",
        static_cast<unsigned long long>(last_frame),double(frame_max)/1e6,static_cast<unsigned long long>(frame_over[0]),
        static_cast<unsigned long long>(frame_over[1]),static_cast<unsigned long long>(frame_over[2]));
    frame_max=frame_over[0]=frame_over[1]=frame_over[2]=0;
    last_report=now;report_frame=last_frame;paints=unique_paints=max_gap=overshoot=0;work.fill(0);
}
void dev_perf_frame(uint64_t frame){if(enabled){last_frame=frame;uint64_t now=now_ns();
    const uint64_t took=now>frame_stamp?now-frame_stamp:0;frame_stamp=now;if(took>frame_max)frame_max=took;
    frame_over[0]+=took>16666667u;frame_over[1]+=took>25000000u;frame_over[2]+=took>33333333u;
    if(now-last_report>=1000000000u)report(now);}}
void dev_perf_stop(){
    if(enabled){cpu_drop_active();report(now_ns());enabled=false;}
    if(dev_perf_native_enabled)report_native_samples();
    dev_perf_cpu_enabled=dev_perf_cpu_active=dev_perf_cpu_device_enabled=dev_perf_native_enabled=native_window_enabled=0;
    native_samples={};native_dropped=0;
}
/* IVALICE_DEV_TIME_SAMPLE (opt-in host-time sampler); kept last: it includes windows.h. */
#include "dev_time_sample.inc"
