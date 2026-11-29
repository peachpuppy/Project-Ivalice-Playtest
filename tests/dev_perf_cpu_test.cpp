/* Deterministic accounting checks, authored timestamps only; no guest run. */
#include <cstdint>
#include <cstdio>
#include <cstdlib>
static uint64_t fake_now=1000,clock_reads;
static uint64_t sample_clock(){++clock_reads;return fake_now;}
#define IVALICE_DEV_PERF_TEST_NOW sample_clock
#include "../runtime/dev_perf.cpp"
static unsigned checks;
#define CHECK(x) do{++checks;if(!(x)){std::fprintf(stderr,"CPU sample check failed line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
static void setting(const char* name,bool on){
#ifdef _WIN32
    CHECK(_putenv_s(name,on?"1":"0")==0);
#else
    CHECK(setenv(name,on?"1":"0",1)==0);
#endif
}
static void prepare(bool on){
    setting("IVALICE_DEV_PERFORMANCE",on);setting("IVALICE_DEV_CPU_SAMPLE",on);
    setting("IVALICE_DEV_CPU_DEVICE_SAMPLE",false);
    setting("IVALICE_DEV_NATIVE_ENTRY_SAMPLE",false);
    fake_now=1000;clock_reads=0;dev_perf_reset();
}
static void phase(unsigned which,uint64_t begin,uint64_t end){fake_now=begin;dev_perf_cpu_phase_begin(which);fake_now=end;dev_perf_cpu_phase_end(which);}
static void render(uint64_t begin,uint64_t end){fake_now=begin;uint64_t stamp=dev_perf_clock();fake_now=end;dev_perf_add(DEV_PERF_2D,stamp);}
static void native_sample(unsigned cpu,unsigned row,uint32_t pc,unsigned thumb){
    cpu_until=1;dev_perf_cpu_begin(cpu);
    const auto reads=clock_reads;
    dev_perf_native_entry(cpu,row,pc,thumb);
    CHECK(reads==clock_reads);
    ++fake_now;dev_perf_cpu_end(DEV_CPU_PATH_NATIVE);
}
static void native_entries_test(){
    prepare(false);setting("IVALICE_DEV_NATIVE_ENTRY_SAMPLE",true);dev_perf_reset();
    dev_perf_native_prepare(2,1);dev_perf_native_entry(0,0,4,0);dev_perf_stop();
    CHECK(!clock_reads && !dev_perf_native_enabled && !native_samples[0].rows);
    prepare(true);dev_perf_native_prepare(2,1);
    CHECK(!dev_perf_native_enabled && !native_samples[0].rows);
    setting("IVALICE_DEV_NATIVE_ENTRY_SAMPLE",true);dev_perf_reset();
    dev_perf_native_prepare(36,1);
    CHECK(dev_perf_native_enabled && native_samples[0].rows && native_samples[1].rows);

    cpu_until=2;auto reads=clock_reads;dev_perf_cpu_begin(0);
    dev_perf_native_entry(0,0,4,0);dev_perf_cpu_end(DEV_CPU_PATH_NATIVE);
    CHECK(reads==clock_reads && !native_samples[0].samples);
    cpu_until=1;dev_perf_cpu_begin(0);++fake_now;dev_perf_cpu_end(DEV_CPU_PATH_DMA);
    CHECK(!native_samples[0].samples && !native_dropped);
    native_sample(0,0,4,0);
    native_sample(0,1,4,0);native_sample(0,1,4,0); // Same PC and mode, different row.
    native_sample(0,2,4,1); // Same PC, different mode.
    native_sample(1,0,4,0); // Same row and PC, different CPU.
    for(unsigned i=3;i<36;++i)native_sample(0,i,8+4*i,0);
    native_sample(0,35,8+4*35,0);native_sample(0,35,8+4*35,0);
    native_sample(0,36,8,0);native_sample(0,0,8,0);native_sample(0,0,4,2);native_sample(0,0,6,0);
    cpu_until=1;dev_perf_cpu_begin(0);dev_perf_native_entry(1,0,4,0);
    ++fake_now;dev_perf_cpu_end(DEV_CPU_PATH_NATIVE);
    CHECK(native_dropped==5 && native_samples[0].samples==39 && native_samples[1].samples==1);
    CHECK(native_samples[0].rows[0].pc_mode==4 && native_samples[0].rows[0].count==1);
    CHECK(native_samples[0].rows[1].pc_mode==4 && native_samples[0].rows[1].count==2);
    CHECK(native_samples[0].rows[2].pc_mode==5 && native_samples[0].rows[2].count==1);
    CHECK(native_samples[1].rows[0].pc_mode==4 && native_samples[1].rows[0].count==1);
    const auto before=native_top_rows(native_samples[0]);
    CHECK(before[0]==35 && before[1]==1 && before[2]==0 && before[3]==2);
    for(unsigned i=4;i<before.size();++i)CHECK(before[i]==i-1);
    report(fake_now); // The periodic timing report does not drain frequency samples.
    CHECK(native_top_rows(native_samples[0])==before && native_dropped==5);

    native_sample(1,0,4,0);
    cpu_until=1;dev_perf_cpu_begin(1);dev_perf_cpu_phase_begin(DEV_CPU_NATIVE_FN);
    CHECK(native_samples[1].samples==2);
    dev_perf_stop(); // A stop inside an unretired call preserves only earlier samples.
    CHECK(!dev_perf_native_enabled && !native_samples[0].rows && !native_samples[1].rows && !native_dropped);
    reads=clock_reads;dev_perf_stop();CHECK(reads==clock_reads);
    dev_perf_reset();dev_perf_native_prepare(1,1);
    CHECK(native_samples[0].rows && !native_samples[0].rows[0].count && !native_samples[1].samples);
    native_sample(0,0,0,0); // A zero encoded key is also a real sampled ARM PC.
    CHECK(native_samples[0].rows[0].count==1 && native_samples[0].rows[0].pc_mode==0);
    dev_perf_reset();
    CHECK(!native_samples[0].rows && !native_samples[0].samples);
    dev_perf_native_prepare(UINT_MAX,1);native_sample(0,0,4,0);
    CHECK(!native_samples[0].rows && !native_samples[1].rows && native_dropped==1);
    dev_perf_stop();
    CHECK(!native_window_enabled); // Window mode is off unless asked for.

    /* Window mode: per-report counts drain at each report; cumulative counts stay. */
    prepare(true);setting("IVALICE_DEV_NATIVE_ENTRY_SAMPLE",true);setting("IVALICE_DEV_NATIVE_ENTRY_WINDOW",true);dev_perf_reset();
    CHECK(native_window_enabled);
    dev_perf_native_prepare(4,2);
    native_sample(0,1,8,0);native_sample(0,1,8,0);native_sample(0,2,12,0);native_sample(1,1,4,1);
    CHECK(native_samples[0].rows[1].window==2 && native_samples[0].rows[2].window==1 && native_window_samples[0]==3);
    CHECK(native_samples[1].rows[1].window==1 && native_window_samples[1]==1);
    const auto first=native_top_rows(native_samples[0],true);
    CHECK(first[0]==1 && first[1]==2 && first[2]==UINT_MAX);
    report(fake_now);
    for(unsigned row=0;row<4;++row)CHECK(!native_samples[0].rows[row].window);
    CHECK(!native_samples[1].rows[1].window && !native_window_samples[0] && !native_window_samples[1]);
    CHECK(native_samples[0].rows[1].count==2 && native_samples[0].rows[2].count==1 && native_samples[0].samples==3);
    native_sample(0,2,12,0);
    const auto second=native_top_rows(native_samples[0],true);
    CHECK(second[0]==2 && second[1]==UINT_MAX);
    CHECK(native_top_rows(native_samples[0])[0]==1); // Cumulative ranking: row 1 still leads 2 to 2 by row order.
    dev_perf_stop();CHECK(!native_window_enabled);
    setting("IVALICE_DEV_NATIVE_ENTRY_WINDOW",false);
}
static void device_sections_test(){
    prepare(false);setting("IVALICE_DEV_CPU_DEVICE_SAMPLE",true);dev_perf_reset();
    dev_perf_cpu_device_next(DEV_DEVICE_CARD);
    CHECK(!dev_perf_cpu_device_enabled && !clock_reads);
    prepare(true);cpu_until=1;dev_perf_cpu_begin(0);dev_perf_cpu_phase_begin(DEV_CPU_DEVICE);
    uint64_t reads=clock_reads;dev_perf_cpu_device_next(DEV_DEVICE_CARD);
    CHECK(!dev_perf_cpu_device_enabled && clock_reads==reads);
    fake_now=1100;dev_perf_cpu_phase_end(DEV_CPU_DEVICE);dev_perf_cpu_end(DEV_CPU_PATH_NATIVE);
    CHECK(cpu_stats[0][DEV_CPU_PATH_NATIVE].device_ns==100);

    setting("IVALICE_DEV_CPU_DEVICE_SAMPLE",true);dev_perf_reset();cpu_until=2;
    dev_perf_cpu_begin(1);reads=clock_reads;dev_perf_cpu_device_next(DEV_DEVICE_CARD);
    dev_perf_cpu_end(DEV_CPU_PATH_NATIVE);
    CHECK(dev_perf_cpu_device_enabled && clock_reads==reads);
    dev_perf_cpu_begin(0);fake_now=1200;dev_perf_cpu_phase_begin(DEV_CPU_DEVICE);
    fake_now=1210;dev_perf_cpu_device_next(DEV_DEVICE_MATH_SPI);
    fake_now=1230;dev_perf_cpu_device_next(DEV_DEVICE_RASTER_RTC_WIFI);
    fake_now=1260;dev_perf_cpu_device_next(DEV_DEVICE_VIDEO_AUDIO);
    render(1270,1280);
    fake_now=1285;const uint64_t render3d=dev_perf_clock();fake_now=1295;dev_perf_add(DEV_PERF_3D,render3d);
    fake_now=1300;report(fake_now);
    CHECK(dev_perf_cpu_active && render_total_ns==20);
    fake_now=1320;dev_perf_cpu_device_next(DEV_DEVICE_CARD);
    fake_now=1370;dev_perf_cpu_device_next(DEV_DEVICE_GEOMETRY_IRQ);
    fake_now=1430;dev_perf_cpu_phase_end(DEV_CPU_DEVICE);
    fake_now=1440;dev_perf_cpu_end(DEV_CPU_PATH_DMA);
    const CpuStats& s=cpu_stats[0][DEV_CPU_PATH_DMA];
    CHECK(s.samples==1 && s.device_ns==210 && s.render_ns==20 && !cpu_dropped);
    for(unsigned i=0;i<DEV_DEVICE_COUNT;++i)CHECK(s.device_sections[i]!=0);
    const std::array<uint64_t,DEV_DEVICE_COUNT> expected{10,20,30,40,50,60};
    CHECK(s.device_sections==expected && s.device_ns+s.residual_ns==s.turn_ns);
    report(fake_now);CHECK(!s.samples && !s.device_ns && !s.device_sections[DEV_DEVICE_TIMER]);

    cpu_until=1;dev_perf_cpu_begin(1);dev_perf_cpu_phase_begin(DEV_CPU_DEVICE);
    fake_now=1450;dev_perf_cpu_device_next(DEV_DEVICE_MATH_SPI);
    fake_now=1460;dev_perf_cpu_device_next(DEV_DEVICE_CARD);
    fake_now=1470;dev_perf_cpu_device_next(DEV_DEVICE_GEOMETRY_IRQ);
    fake_now=1480;dev_perf_cpu_phase_end(DEV_CPU_DEVICE);dev_perf_cpu_end(DEV_CPU_PATH_NATIVE);
    const CpuStats& legacy=cpu_stats[1][DEV_CPU_PATH_NATIVE];
    CHECK(legacy.samples==1 && legacy.device_ns==40 && legacy.device_sections[DEV_DEVICE_CARD]==10);
    CHECK(!legacy.device_sections[DEV_DEVICE_RASTER_RTC_WIFI] && !legacy.device_sections[DEV_DEVICE_VIDEO_AUDIO]);

    cpu_until=1;dev_perf_cpu_begin(0);dev_perf_cpu_phase_begin(DEV_CPU_DEVICE);
    fake_now=1490;dev_perf_cpu_device_next(DEV_DEVICE_CARD);
    dev_perf_cpu_device_next(DEV_DEVICE_MATH_SPI);
    fake_now=1500;dev_perf_cpu_phase_end(DEV_CPU_DEVICE);dev_perf_cpu_end(DEV_CPU_PATH_DMA);
    CHECK(cpu_dropped==1 && !s.samples);
    dev_perf_stop();CHECK(!dev_perf_cpu_device_enabled);
}
int main(){
    device_sections_test();
    native_entries_test();
    prepare(false);dev_perf_cpu_begin(0);phase(DEV_CPU_DEVICE,1100,1200);dev_perf_cpu_end(DEV_CPU_PATH_NATIVE);dev_perf_stop();
    CHECK(!clock_reads && !dev_perf_cpu_enabled && !dev_perf_cpu_active && !cpu_stats[0][0].turns);
    prepare(true);cpu_until=2;uint64_t reads=clock_reads;
    dev_perf_cpu_begin(1);phase(DEV_CPU_DEVICE,1100,1200);dev_perf_cpu_end(DEV_CPU_PATH_DMA);
    CHECK(clock_reads==reads && cpu_stats[1][DEV_CPU_PATH_DMA].turns==1 && !cpu_stats[1][DEV_CPU_PATH_DMA].samples);
    prepare(true);cpu_until=1;dev_perf_cpu_begin(0);dev_perf_cpu_phase_begin(DEV_CPU_DEVICE);
    render(1050,1150);fake_now=1300;dev_perf_cpu_phase_end(DEV_CPU_DEVICE);dev_perf_cpu_phase_begin(DEV_CPU_SELECT);
    phase(DEV_CPU_BYTES,1360,1440);fake_now=1500;dev_perf_cpu_phase_end(DEV_CPU_SELECT);
    phase(DEV_CPU_NATIVE_FN,1500,1800);fake_now=2000;dev_perf_cpu_end(DEV_CPU_PATH_NATIVE);
    CpuStats s=cpu_stats[0][DEV_CPU_PATH_NATIVE];
    CHECK(s.turn_ns==900 && s.render_ns==100 && s.device_ns==200 && s.select_ns==200 && s.bytes_ns==80 && s.native_ns==300 && s.residual_ns==200);
    CHECK(s.device_ns+(s.select_ns-s.bytes_ns)+s.bytes_ns+s.native_ns+s.residual_ns==s.turn_ns);
    // A real report/reset during device work must retain pending/cumulative data.
    prepare(true);fake_now=2000;cpu_until=1;dev_perf_cpu_begin(0);fake_now=2010;dev_perf_cpu_phase_begin(DEV_CPU_DEVICE);
    render(2020,2030);fake_now=2040;report(fake_now);
    CHECK(dev_perf_cpu_active && cpu_pending.open==(1u<<DEV_CPU_DEVICE) && render_total_ns==10);
    render(2050,2065);fake_now=2100;dev_perf_cpu_phase_end(DEV_CPU_DEVICE);fake_now=2120;dev_perf_cpu_end(DEV_CPU_PATH_DMA);
    s=cpu_stats[0][DEV_CPU_PATH_DMA];CHECK(s.samples==1 && s.turn_ns==95 && s.render_ns==25 && s.device_ns==65 && s.residual_ns==30);
    fake_now=2130;report(fake_now);CHECK(!cpu_stats[0][DEV_CPU_PATH_DMA].samples && render_total_ns==25);
    prepare(true);cpu_until=1;dev_perf_cpu_begin(0);dev_perf_cpu_phase_begin(DEV_CPU_SELECT);
    phase(DEV_CPU_BYTES,1010,1030);phase(DEV_CPU_BYTES,1040,1070);fake_now=1100;dev_perf_cpu_phase_end(DEV_CPU_SELECT);
    fake_now=1120;dev_perf_cpu_end(DEV_CPU_PATH_NATIVE);s=cpu_stats[0][DEV_CPU_PATH_NATIVE];CHECK(s.select_ns==100 && s.bytes_ns==50 && s.residual_ns==20);
    prepare(true);
    for(unsigned cpu=0;cpu<2;++cpu)for(unsigned path=0;path<DEV_CPU_PATH_COUNT;++path){
        cpu_until=1;fake_now+=100;dev_perf_cpu_begin(cpu);++fake_now;dev_perf_cpu_end(path);
        CHECK(!dev_perf_cpu_active && !cpu_pending.open && cpu_stats[cpu][path].samples==1);
        cpu_until=2;reads=clock_reads;dev_perf_cpu_begin(cpu);dev_perf_cpu_end(path);
        CHECK(clock_reads==reads && cpu_stats[cpu][path].turns==2 && cpu_stats[cpu][path].samples==1);
    }
    prepare(true);unsigned first_interval=cpu_until,parities=0;bool varied=false;
    for(unsigned i=0;i<1024;++i){unsigned interval=cpu_interval();CHECK(interval>=512 && interval<=1535);parities|=1u<<(interval&1u);varied|=interval!=first_interval;}
    CHECK(parities==3 && varied);
    prepare(true);
    for(unsigned i=0;i<65536;++i){fake_now+=100;dev_perf_cpu_begin(i&1u);++fake_now;dev_perf_cpu_end(DEV_CPU_PATH_NATIVE);}
    CHECK(cpu_stats[0][0].samples && cpu_stats[1][0].samples);
    prepare(true);cpu_until=1;dev_perf_cpu_begin(0);dev_perf_cpu_phase_begin(DEV_CPU_DEVICE);cpu_drop_active();
    CHECK(cpu_dropped==1 && !dev_perf_cpu_active && !cpu_stats[0][0].samples);fake_now+=10;dev_perf_stop();CHECK(!dev_perf_cpu_enabled && !dev_perf_cpu_active);
    prepare(true);CHECK(!cpu_pending.open && !render_total_ns && !cpu_stats[0][0].turns && cpu_until==first_interval);
    cpu_until=1;dev_perf_cpu_begin(0);dev_perf_cpu_phase_end(DEV_CPU_DEVICE);++fake_now;dev_perf_cpu_end(DEV_CPU_PATH_STOP);
    CHECK(cpu_dropped==1 && !cpu_stats[0][DEV_CPU_PATH_STOP].samples);
    // Frame times: worst frame and counts over 16.7 / 25 / 33.3 ms, cleared by each report.
    prepare(true);fake_now=1000+10000000;dev_perf_frame(1);
    fake_now+=20000000;dev_perf_frame(2);fake_now+=30000000;dev_perf_frame(3);fake_now+=40000000;dev_perf_frame(4);
    CHECK(frame_max==40000000 && frame_over[0]==3 && frame_over[1]==2 && frame_over[2]==1);
    fake_now+=16000000;dev_perf_frame(5);CHECK(frame_max==40000000 && frame_over[0]==3);
    report(fake_now);CHECK(!frame_max && !frame_over[0] && !frame_over[1] && !frame_over[2]);
    fake_now+=17000000;dev_perf_frame(6);CHECK(frame_max==17000000 && frame_over[0]==1 && !frame_over[1]);
    dev_perf_stop();
    std::printf("DEV_CPU_SAMPLE_PASS checks=%u\n",checks);return 0;
}
