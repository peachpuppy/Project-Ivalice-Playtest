/* Original narrow adapter to the externally compiled MIT runner/src/spu.cpp.
 * No frontend, interpreter, BIOS, platform audio API or upstream scheduler. */
#include "dev_audio.h"
#include "dev_video.h"
extern "C" {
#include "dev_sound.h"
}
#include "spu.h"
#include "savestate.h"
#include "dev_snapshot.h"
#include <string>
static DevSound shadow;
static uint64_t system_time;
static unsigned cpu_index(int cpu){
    if(cpu==7)return 1;
    if(cpu==9)return 0;
    dev_fail("invalid sound device CPU");
}
uint32_t bus_device_read32(int cpu,uint32_t a){return dev_boot_device_read32(cpu_index(cpu),a);}
void bus_device_write32(int cpu,uint32_t a,uint32_t v){dev_boot_device_write32(cpu_index(cpu),a,v);}
void dev_audio_reset(){
    dev_sound_reset(&shadow);
    nds_spu_reset();
    nds_spu_write(0x04000504,0x200,2);
    // A zero capture length encodes one word, including the reset value.
    nds_spu_write(0x04000514,0,2);
    nds_spu_write(0x0400051c,0,2);
    system_time=0;
}
int dev_audio_read(unsigned cpu,uint32_t a,unsigned n,uint32_t* v){
    if(dev_sound_read(&shadow,cpu,a,n,v)!=DEV_SOUND_OK)return 0;
    if((a>=0x04000400 && a<0x04000500 && (a&15u)<4) || (a>=0x04000508 && a<0x0400050c))
        *v=nds_spu_read(a,n);
    return 1;
}
int dev_audio_write(unsigned cpu,uint32_t a,unsigned n,uint32_t v){
    if(cpu==1 && a>=0x04000400 && a<0x04000520){
        unsigned off=(a-0x04000400u)&~3u;
        if((off<0x100 && !(off&15u)) || off==0x108)shadow.registers[off/4]=nds_spu_read(0x04000400u+off,4);
    }
    if(dev_sound_write(&shadow,cpu,a,n,v)!=DEV_SOUND_OK)return 0;
    if(a<0x04000400)return 1; /* speaker power latch; headphone mixer is separate */
    unsigned off=(a-0x04000400u)&~3u;uint32_t value=shadow.registers[off/4];
    /* Pinned backend stores21 length bits, while hardware documents22. */
    if(off<0x100 && (off&15u)==12 && (value&0x200000u))dev_fail("sound length above backend range unsupported");
    nds_spu_write(0x04000400u+off,value,4);return 1;
}
void dev_audio_time(uint64_t ticks){
    /* CPU ready times can interleave behind an earlier atomic service. */
    if(ticks<=system_time)return;
    // The pinned mixer returns before any work when no new1024-cycle sample
    // is due. Preserve its exact deadline and shared latest time, without a
    // host clock read on each otherwise empty native/device rendezvous.
    if((ticks>>10)==(system_time>>10)){system_time=ticks;return;}
    while(ticks>system_time){
        if(dev_elapsed_seconds()>=dev_wall_seconds())dev_fail("wall time limit");
        uint64_t next=ticks-system_time>4194304u?system_time+4194304u:ticks;
        nds_tick_spu(next);system_time=next;
    }
}
// Developer snapshots (dev_snapshot.h): the register shadow, the shared sound clock and the
// pinned mixer's own channel/capture state (its savestate export). The host output ring is
// presentation only and starts empty.
extern "C" void dev_audio_snapshot(DevSnap* snap){
    DEV_SNAP(snap,shadow);DEV_SNAP(snap,system_time);
    NdsSpuSaveState spu{};
    if(dev_snap_saving(snap) && !spu_savestate_export(&spu))dev_snap_fail(snap,"snapshot: sound export failed");
    DEV_SNAP(snap,spu);
    std::string error;
    if(!dev_snap_saving(snap) && !spu_savestate_import(spu,&error))dev_snap_fail(snap,"snapshot: sound import failed");
}
uint64_t dev_audio_frames(){return nds_spu_debug_output_produced();}
unsigned dev_audio_output(int16_t* stereo,unsigned frames){return nds_spu_read_output(stereo,frames);}
DevAudioLevels dev_audio_read_levels(){
    DevAudioLevels out{};
    int16_t samples[256*2],previous[2]{};
    while(out.frames<8192){
        unsigned count=dev_audio_output(samples,256);
        for(unsigned i=0;i<count;++i){
            const int16_t* pair=samples+2*i;
            if(out.frames && (pair[0]!=previous[0] || pair[1]!=previous[1]))++out.changes;
            for(unsigned ch=0;ch<2;++ch){
                const int value=pair[ch];
                const unsigned magnitude=static_cast<unsigned>(value<0?-value:value);
                if(value)++out.nonzero[ch];
                if(magnitude>out.peak[ch])out.peak[ch]=magnitude;
                previous[ch]=pair[ch];
            }
            ++out.frames;
        }
        if(count<256)break;
    }
    return out;
}
