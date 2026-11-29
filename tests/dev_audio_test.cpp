#include "dev_audio.h"
#include "dev_video.h"
#include "emu_profile.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
namespace nds_emu_detail {
NdsEmuProfile g_profile{};bool g_sampling=false,g_enabled=false;uint8_t g_cur=NDS_EMU_NONE;
uint64_t g_last=0,g_bus_gate=0,g_bus_modulus=0,g_modulus=0,g_round_counter=0;
}
namespace nds_dispatch_timing_detail {uint64_t g_overhead_ticks=0;}
static unsigned checks,reads,writes;
static std::array<uint8_t,16> source,capture;
#define CHECK(x) do{++checks;if(!(x)){std::fprintf(stderr,"audio check failed line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
extern "C" void dev_fail(const char* why){std::fprintf(stderr,"audio stop: %s\n",why);std::exit(1);}
extern "C" double dev_elapsed_seconds(){return 0;}
extern "C" double dev_wall_seconds(){return 5;}
extern "C" uint32_t dev_boot_device_read32(unsigned cpu,uint32_t a){
    CHECK(cpu==1 && a>=0x03801000 && a<=0x0380100c && !(a&3u));++reads;
    unsigned off=a-0x03801000;return source[off]|(uint32_t(source[off+1])<<8)|(uint32_t(source[off+2])<<16)|(uint32_t(source[off+3])<<24);
}
extern "C" void dev_boot_device_write32(unsigned cpu,uint32_t a,uint32_t v){
    CHECK(cpu==1 && a>=0x03802000 && a<=0x0380200c && !(a&3u));++writes;
    unsigned off=a-0x03802000;for(unsigned i=0;i<4;++i)capture[off+i]=uint8_t(v>>(8*i));
}
static void reg_write(uint32_t a,uint32_t v,unsigned n=4){CHECK(dev_audio_write(1,a,n,v));}
static uint32_t reg_read(uint32_t a,unsigned n=4){uint32_t v;CHECK(dev_audio_read(1,a,n,&v));return v;}
static void pcm(bool loop){
    source.fill(0x40);reg_write(0x04000404,0x03801000);reg_write(0x04000408,0xff00);
    reg_write(0x0400040c,4);reg_write(0x04000500,0x807f,2);reg_write(0x04000400,loop?0x8840007f:0x9040007f);
}
static void check_minimum_capture_length(unsigned unit,bool program_zero){
    dev_audio_reset();
    pcm(true);
    dev_audio_time(32*1024); // Let the centered PCM8 source reach its steady level.
    reg_write(0x04000418+0x20*unit,0xfe00,2); // One captured sample per mixer tick.
    reg_write(0x04000510+8*unit,0x03802000);
    if(program_zero)reg_write(0x04000514+8*unit,0,2);
    writes=0;
    capture.fill(0xaa);
    const uint32_t control=0x04000508+unit;
    reg_write(control,0x84,1); // One-shot PCM16, left or right mixer.
    dev_audio_time(33*1024);
    CHECK(writes==0 && (reg_read(control,1)&0x80u));
    dev_audio_time(34*1024);
    CHECK(writes==1 && !(reg_read(control,1)&0x80u));
    CHECK(capture[0]==0 && capture[1]==0x20 && capture[2]==0 && capture[3]==0x20);
    dev_audio_time(40*1024);
    CHECK(writes==1 && capture[4]==0xaa);
}
static void start_capture_tone(unsigned channel,uint32_t control){
    const uint32_t base=0x04000400+16*channel;
    reg_write(base+4,0x03801000);
    reg_write(base+8,0xfe00);
    reg_write(base+12,4);
    reg_write(base,control);
}

// Capture one steady PCM16 word from the selected unit through the device bus.
static unsigned capture_sample(unsigned unit,unsigned mode){
    const uint64_t start=dev_audio_frames()+32;
    dev_audio_time(start*1024);
    reg_write(0x04000418+0x20*unit,0xfe00,2);
    reg_write(0x04000510+8*unit,0x03802000);
    reg_write(0x04000514+8*unit,1,2);
    writes=0;
    capture.fill(0xaa);
    reg_write(0x04000508+unit,0x84|mode,1);
    dev_audio_time((start+2)*1024);
    CHECK(writes==1 && capture[0]==capture[2] && capture[1]==capture[3]);
    return capture[0]|(unsigned(capture[1])<<8);
}

static void check_capture_source(unsigned unit){
    const unsigned primary=2*unit;
    const uint32_t loud=0x8800007f; // Loop PCM8, full volume.
    const uint32_t away=unit==0 ? 127u<<16 : 0u;
    dev_audio_reset();
    reg_write(0x04000500,0xb07f,2); // Exclude channels 1 and 3 from the main mix.
    source.fill(0x40);
    start_capture_tone(4,loud|(64u<<16));
    CHECK(capture_sample(unit,0)==0x2000); // Center-panned channel 4 reaches both mixers.
    CHECK(capture_sample(unit,2)==0);      // It never reaches either direct channel tap.
    start_capture_tone(primary,loud|away);
    CHECK(capture_sample(unit,2)==0x4000); // Direct input is taken before panning.
    start_capture_tone(primary+1,loud|away);
    CHECK(capture_sample(unit,2)==0x4000);
    CHECK(capture_sample(unit,3)==0x8000); // Positive sum wraps in the capture port.
    reg_write(0x04000400+16*primary,0);
    CHECK(capture_sample(unit,3)==0x4000); // Partner alone, despite its mixer exclusion.

    dev_audio_reset();
    reg_write(0x04000500,0x807f,2);
    source.fill(0xa0); // -0x6000 at full volume
    start_capture_tone(primary,loud|away);
    CHECK(capture_sample(unit,2)==0xa000);
    start_capture_tone(primary+1,loud|away);
    CHECK(capture_sample(unit,2)==0x8000); // Both-negative hardware behavior.
    CHECK(capture_sample(unit,3)==0x4000); // Negative sum wraps, too.
}
// Read one stereo frame from the software output queue.
static void check_pair_frame(int16_t left,int16_t right){
    dev_audio_time((dev_audio_frames()+1)*1024);
    int16_t frame[2]{};
    CHECK(dev_audio_output(frame,1)==1);
    if(frame[0]!=left || frame[1]!=right)
        std::fprintf(stderr,"pair frame got (%d,%d), expected (%d,%d)\n",frame[0],frame[1],left,right);
    CHECK(frame[0]==left && frame[1]==right);
}

static void check_pair_mixing(unsigned unit){
    dev_audio_reset();
    source.fill(0x40);
    const unsigned primary=2*unit;
    const uint32_t control=0x04000508+unit;
    const bool pan_left=unit==1; // Point the primary at the other unit's mixer.
    const uint32_t left_tone=0x8800007f, right_tone=0x887f007f;
    reg_write(0x04000500,0x8040,2); // Half master gain leaves room for the 17-bit sum.
    start_capture_tone(primary,pan_left ? left_tone : right_tone);
    start_capture_tone(primary+1,pan_left ? right_tone : left_tone);
    reg_write(0x04000510+8*unit,0x03802000);
    reg_write(0x04000514+8*unit,1,2);
    dev_audio_time(16*1024);
    int16_t startup[32];
    CHECK(dev_audio_output(startup,16)==16);
    reg_write(control,1,1); // Addition requires both start and add.
    check_pair_frame(4096,4096);
    reg_write(control,0x80,1); // Busy without add leaves the pans independent.
    check_pair_frame(4096,4096);
    reg_write(control,0,1);

    reg_write(control,0x85,1); // Two-sample one-shot with addition.
    check_pair_frame(pan_left ? 8192 : 0,pan_left ? 0 : 8192);
    check_pair_frame(pan_left ? 8192 : 0,pan_left ? 0 : 8192);
    CHECK(!(reg_read(control,1)&0x80u));
    check_pair_frame(4096,4096);

    reg_write(control,0x83,1); // Direct capture also engages mixer addition.
    reg_write(0x04000500,0x8040|(0x1000u<<unit),2);
    check_pair_frame(pan_left ? 4096 : 0,pan_left ? 0 : 4096);
    reg_write(0x04000500,0x8040,2);
    const unsigned other=1-unit;
    reg_write(0x04000418+0x20*other,0xfe00,2);
    reg_write(0x04000510+8*other,0x03802004);
    reg_write(0x04000514+8*other,1,2);
    reg_write(0x04000508+other,0x84,1); // Sample the other mix before master gain.
    check_pair_frame(pan_left ? 8192 : 0,pan_left ? 0 : 8192);
    check_pair_frame(pan_left ? 8192 : 0,pan_left ? 0 : 8192);
    CHECK(capture[4]==0xff && capture[5]==0x7f && capture[6]==0xff && capture[7]==0x7f);
    reg_write(0x04000400+16*primary,0);
    check_pair_frame(0,0);
    reg_write(control,0,1); // The still-running partner returns to its own pan.
    check_pair_frame(pan_left ? 0 : 4096,pan_left ? 4096 : 0);
}
int main(){
    dev_audio_reset();CHECK(reg_read(0x04000504)==0x200 && reg_read(0x04000304)==1);
    reg_write(0x04000505,3,1);CHECK(reg_read(0x04000504,2)==0x300);reg_write(0x04000504,0x200,2);
    uint32_t value;CHECK(!dev_audio_read(0,0x04000500,2,&value));CHECK(!dev_audio_write(1,0x04000501,2,0));
    pcm(true);dev_audio_time(32*1024);CHECK(reads>0 && dev_audio_frames()==32);
    int16_t output[64];CHECK(dev_audio_output(output,32)==32);
    for(unsigned i=32;i<64;++i)CHECK(output[i]==4096); /* authored +64 PCM8, centered pan, full volume */
    // Fine-grained native rendezvous must produce exactly the same samples
    // as one bulk advance, including the boundary just before each sample.
    dev_audio_reset();pcm(true);
    for(uint64_t tick=1;tick<=32*1024;++tick){
        dev_audio_time(tick);
        if((tick&1023u)==1023u || !(tick&1023u))CHECK(dev_audio_frames()==tick/1024u);
    }
    int16_t fine[64];CHECK(dev_audio_output(fine,32)==32);CHECK(!std::memcmp(output,fine,sizeof(output)));
    CHECK(reg_read(0x04000400)&0x80000000u);
    dev_audio_time(1024);CHECK(dev_audio_frames()==32); /* lagging peer time does not replay samples */
    dev_audio_reset();reads=0;pcm(false);dev_audio_time(32*1024);
    CHECK(!(reg_read(0x04000400)&0x80000000u));
    reg_write(0x04000400,50,1);CHECK(!(reg_read(0x04000400)&0x80000000u)); /* completed status must not restart */
    dev_audio_reset();reads=writes=0;capture.fill(0);pcm(true);
    reg_write(0x04000418,0xff00,2);reg_write(0x04000510,0x03802000);reg_write(0x04000514,4,2);
    reg_write(0x04000508,0x84,1);dev_audio_time(32*1024);
    CHECK(reads>0 && writes==4 && !(reg_read(0x04000508,1)&0x80u));
    CHECK(capture[12]==0 && capture[13]==0x20 && capture[14]==0 && capture[15]==0x20);
    dev_audio_reset();dev_audio_time((8192u+17u)*1024u);CHECK(dev_audio_frames()==8209);
    std::array<int16_t,16384> capped{};CHECK(dev_audio_output(capped.data(),9000)==8192);
    CHECK(dev_audio_output(capped.data(),1)==0);
    dev_audio_reset();CHECK(!dev_audio_read_levels().frames);
    dev_audio_time(8209u*1024u);
    DevAudioLevels levels=dev_audio_read_levels();
    CHECK(levels.frames==8192 && dev_audio_frames()==8209);
    CHECK(!levels.nonzero[0] && !levels.nonzero[1] && !levels.peak[0] && !levels.peak[1] && !levels.changes);
    CHECK(!dev_audio_read_levels().frames);

    dev_audio_reset();pcm(true);source.fill(0xc0); // negative PCM8
    reg_write(0x04000400,0x8800007f); // hard left
    dev_audio_time(64*1024);dev_audio_read_levels(); // clear startup transient
    dev_audio_time(320*1024); // 256 steady negative frames
    reg_write(0x04000500,0,2);
    dev_audio_time(336*1024); // silence starts on the second scratch-buffer chunk
    levels=dev_audio_read_levels();
    CHECK(levels.frames==272 && levels.nonzero[0]==256 && !levels.nonzero[1]);
    CHECK(levels.peak[0]==8192 && !levels.peak[1] && levels.changes==1);
    CHECK(dev_audio_frames()==336 && !dev_audio_read_levels().frames);
    dev_audio_reset();pcm(true);dev_audio_time(64*1024);dev_audio_read_levels();
    dev_audio_time(96*1024);levels=dev_audio_read_levels();
    CHECK(levels.frames==32 && levels.nonzero[0]==32 && levels.nonzero[1]==32);
    CHECK(levels.peak[0]==4096 && levels.peak[1]==4096 && !levels.changes);
    for(unsigned unit=0;unit<2;++unit)check_minimum_capture_length(unit,true);
    for(unsigned unit=0;unit<2;++unit)check_minimum_capture_length(unit,false);
    for(unsigned unit=0;unit<2;++unit)check_capture_source(unit);
    for(unsigned unit=0;unit<2;++unit)check_pair_mixing(unit);
    std::printf("PASS: %u authored audio checks\n",checks);return 0;
}
