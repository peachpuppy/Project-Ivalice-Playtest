/* Authored profiles and expectations live here, outside reusable native host. */
#include "dev_boot.h"
#include "dev_video.h"
#include "dev_frontier.h"
#include "dev_audio.h"
#include "dev_geometry.h"
#include "dev_save.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dev_image.inc"
#define BASE 0x02010000u
extern const NdsDispatchEntry g_dispatch_authored_cpu0[],g_dispatch_authored_cpu1[];
extern const unsigned g_dispatch_authored_cpu0_len,g_dispatch_authored_cpu1_len;
extern unsigned authored_cpu0_static(void),authored_cpu1_static(void);
static const DevRamRegion ram[]={
    {0x02000000,4*1024*1024,3,DEV_R|DEV_W|DEV_X},
    {0x03000000,32*1024,3,DEV_R|DEV_W},
    {0x03800000,64*1024,2,DEV_R|DEV_W}
};
static DevImageSegment images[4];
static uint8_t authored_boot_header[0x170];
static const uint8_t dma_seed[]={0x44,0x33,0x22,0x11,0x88,0x77,0x66,0x55,0xcc,0xbb,0xaa,0x99,0xef,0xbe,0xad,0xde};
static const uint8_t wram_seed[]={1,2,3,4,5,6,7,8,9,10,11,12};
static DevBootProfile profile;
static DevSave* authored_save;
static uint8_t authored_card[65536];
static uint32_t authored_geometry[900];
static int authored_card_read(void* context,uint64_t address,uint8_t* output,size_t size){
    (void)context;if(address+size>sizeof(authored_card))return 0;
    memcpy(output,authored_card+(size_t)address,size);return 1;
}
static DevRamRegion executable_ram[3];
static DevRamRegion readonly_reference_ram[4];
static const uint8_t authored_reference[156]={0x13,0x57,0x9b,0xdf,1,2,3,4};
extern const NdsDispatchEntry g_dispatch_arm7_wram[];
extern const unsigned g_dispatch_arm7_wram_len;
extern unsigned arm7_wram_static(void);
static NdsDispatchEntry combined_bank[512];
static const char* copy_output;
static void copy_diagnostic(unsigned cpu,uint32_t pc,unsigned thumb,uint32_t runtime,uint32_t source,size_t size){
    if(!dev_copy_write(copy_output,cpu,pc,thumb,runtime,source,size))dev_fail("copy diagnostic failed");
}
static NdsDispatchEntry bad_entry;
static NdsStaticValidation bad_validation;
static NdsStaticValidationRange bad_dependency;
static NdsDispatchEntry selected[2][4];
static const DevRamRegion split_ram[]={
    {0x02000000,0x400000,1,7},{0x02000000,0x400000,2,7},
    {0x03000000,0x8000,3,3},{0x03800000,0x10000,2,3}
};
static void setup(int second){
    memset(&profile,0,sizeof(profile));profile.name=second?"authored-shared-private":"authored-video-ipc";
    profile.banks[0]=(DevNativeBank){g_dispatch_authored_cpu0,g_dispatch_authored_cpu0_len,authored_cpu0_static};
    profile.banks[1]=(DevNativeBank){g_dispatch_authored_cpu1,g_dispatch_authored_cpu1_len,authored_cpu1_static};
    profile.ram=ram;profile.ram_count=3;profile.images=images;profile.image_count=second?2:1;
    images[0]=(DevImageSegment){BASE,3,authored_image,sizeof(authored_image)};
    if(second){
        images[0]=(DevImageSegment){BASE+320,1,authored_image+320,16};
        images[1]=(DevImageSegment){BASE+352,2,authored_image+352,16};
    }
    profile.ipc.known=IVALICE_IPC_KNOWN_ALL;profile.ipc.event_limit=10000;
    profile.exmem=(IvaliceExmemParameters){IVALICE_EXMEM_DS_IDLE_V1,{0x4000,0x4000},1};profile.instruction_limit=5000;
    for(unsigned c=0;c<2;++c){
        ArmCpuState* cpu=&profile.cpu[c];cpu->cpsr=0xdf;
        cpu->R[0]=second?0x03000020:0x02020000;cpu->R[2]=second?0x03800020:0x04000184;
        cpu->R[3]=second?0x02004000:(c?0x04100000:0x04000188);cpu->R[4]=0x04000208;
        cpu->R[5]=c?0x04000204:0x04000000;cpu->R[6]=0x04000240;cpu->R[7]=0x06800000;
        cpu->R[8]=0x04000304;cpu->R[10]=(BASE+256)|1u;cpu->R[11]=BASE+96;cpu->R[12]=0x8203;
        cpu->R[13]=c?0x03801000:0x02030000;
        cpu->R[15]=BASE+(second?(c?352u:320u):(c?384u:0u));
        profile.stops[c]=(DevStop){BASE+(second?(c?368u:336u):(c?448u:124u)),0};
        cpu->R[14]=profile.stops[c].pc;
    }
}
int main(int argc,char** argv){
    const char* output=argc>1?argv[1]:"dev-boot-capture";const char* mode=argc>2?argv[2]:"normal";
    unsigned wall_requested=0;int wide_limit=!strcmp(mode,"limit-wide");if(wide_limit)mode="normal";
    if(!strcmp(mode,"wall-custom")){wall_requested=7200;mode="normal";}
    else if(!strcmp(mode,"wall-invalid")){wall_requested=7201;mode="normal";}
    unsigned memory_trace_requested=!strncmp(mode,"trace-",6);if(memory_trace_requested)mode+=6;
    if(!strcmp(mode,"video-2d") || !strcmp(mode,"video-3d") || !strcmp(mode,"video-fifo")){
        dev_video_reset();dev_video_write(0,0x04000304,0x820f,2);
        for(unsigned width=1;width<=4;width*=2)for(uint32_t address=0x04001000;address<0x04001070;address+=width){
            if((address>=0x04001004 && address<0x04001008) || (address>=0x04001058 && address<0x0400106c)){
                dev_video_write(0,address,0xffffffff,width);
                if(dev_video_read(0,address,width))dev_fail("authored unused engine B register");
            }
        }
        for(unsigned width=1;width<=4;width*=2)for(uint32_t address=0x04000060;address<0x04000064;address+=width){
            dev_video_write(0,0x04000060,0,4);dev_video_write(0,address,0xffffffff,width);
            uint32_t mask=(width==4?0xffffffffu:(1u<<(width*8))-1u)<<((address&3u)*8u);
            if(dev_video_read(0,0x04000060,4)!=(mask&0x4fffu))dev_fail("authored DISP3DCNT masks/lanes");
        }
        dev_video_write(0,0x04000060,0x55,1);dev_video_write(0,0x04000061,0xff,1);
        if(dev_video_read(0,0x04000060,2)!=0x4f55 || dev_video_read(0,0x04000061,1)!=0x4f || dev_video_read(0,0x04000062,2))dev_fail("authored DISP3DCNT partial/readback");
        dev_video_write(0,0x04000060,0,4);
        // A configured3D BG0 is not sampled in display-off or VRAM modes.
        dev_video_write(0,0x04000000,0x108,4);
        if(dev_video_read(0,0x04000000,4)!=0x108)dev_fail("authored disabled-display3D selector");
        dev_video_time(2130ull*263);dev_video_write(0,0x04000000,0x20108,4);
        dev_video_time(2130ull*526);dev_video_reset();dev_video_write(0,0x04000304,0x820f,2);
        if(!strcmp(mode,"video-3d"))dev_video_write(0,0x04000000,0x10108,4);
        if(!strcmp(mode,"video-fifo"))dev_video_write(0,0x04000000,0x30000,4);
        dev_video_write(0,0x04000240,0x81,1);dev_video_write(0,0x04000242,0x82,1);dev_video_write(0,0x04000248,0x81,1);
        if(dev_video_read(0,0x04000240,1)!=0x81 || dev_video_read(1,0x04000240,1)!=1 ||
           dev_video_read(0,0x04000304,2)!=0x820f)dev_fail("authored video ownership/control");
        dev_video_write(0,0x05000002,0x001f,2);dev_video_write(0,0x05000004,0x03e0,2);dev_video_write(0,0x05000402,0x7c00,2);
        for(unsigned y=0;y<8;++y){dev_video_write(0,0x06000000+y*4,(y&1u)?0x12121212:0x21212121,4);dev_video_write(0,0x06200000+y*4,0x11111111,4);}
        dev_video_write(1,0x06000000,0x56781234,4);
        if(dev_video_read(1,0x06000000,4)!=0x56781234 || dev_video_read(0,0x06000000,4)!=0x21212121)
            dev_fail("authored ARM7 VRAM separation");
        dev_video_write(0,0x04000010,2,2);dev_video_write(0,0x04000010,0,2);
        dev_video_write(0,0x04000008,0x100,2);dev_video_write(0,0x04001008,0x100,2);
        dev_video_write(0,0x04000000,0x10100,4);dev_video_write(0,0x04001000,0x10100,4);
        if(dev_video_read(0,0x04000000,4)!=0x10100 || dev_video_read(0,0x04001008,2)!=0x100)
            dev_fail("authored two-engine registers");
        dev_video_time(2130u*192u);if(dev_video_frames()!=1)dev_fail("authored raster rendered frame");
        dev_video_write(0,0x05000002,0x7c00,2); // presented pixels must survive a later palette update
        dev_video_capture_presented(output);dev_video_shutdown();puts("DEV_BOOT_PASS video_2d_tiled_frame");return 0;
    }
    if(!strcmp(mode,"vcount")){
        dev_video_reset();
        if(dev_video_read(0,0x04000006,2)!=0)dev_fail("VCOUNT reset");
        dev_video_time(2130);if(dev_video_read(0,0x04000006,2)!=1)dev_fail("VCOUNT next line");
        dev_video_time(2130*192);if(dev_video_read(1,0x04000006,2)!=192)dev_fail("VCOUNT vblank line");
        dev_video_time(2130*263);if(dev_video_read(0,0x04000006,2)!=0)dev_fail("VCOUNT frame wrap");
        dev_video_shutdown();puts("DEV_BOOT_PASS vcount_clock_model");return 0;
    }
    if(!strcmp(mode,"palette") || !strcmp(mode,"oam")){
        uint32_t video_base=!strcmp(mode,"oam")?0x07000000:0x05000000;
        dev_video_reset();dev_video_write(0,0x04000304,0x8203,2);
        dev_video_write(0,video_base,0x12345678,4);dev_video_write(0,video_base+0x400,0xabcd,2);
        if(dev_video_read(0,video_base+0x800,4)!=0x12345678 || dev_video_read(0,video_base+0x400,2)!=0xabcd)dev_fail("palette banks/mirror");
        dev_video_write(0,video_base,0xff,1);dev_video_write(1,video_base,0xffffffff,4);
        if(dev_video_read(0,video_base,4)!=0x12345678 || dev_video_read(1,video_base,4)!=0)dev_fail("palette byte/CPU isolation");
        dev_video_write(0,video_base+0xfffffc,0x87654321,4);
        if(dev_video_read(0,video_base+0x7fc,4)!=0x87654321)dev_fail("palette mirror boundary");
        dev_video_write(0,0x04000304,0,2);dev_video_write(0,video_base,0,4);
        if(dev_video_read(0,video_base,4)!=0)dev_fail("palette power gate");
        dev_video_write(0,0x04000304,0x8203,2);if(dev_video_read(0,video_base,4)!=0x12345678)dev_fail("palette disabled write");
        dev_video_reset();dev_video_write(0,0x04000304,0x8203,2);if(dev_video_read(0,video_base,4)!=0)dev_fail("palette reset");
        dev_video_shutdown();puts("DEV_BOOT_PASS palette_memory");return 0;
    }
    int second=!strcmp(mode,"second");setup(second);profile.wall_seconds=wall_requested;
    if(!strcmp(mode,"boot-rom-bus")){
        if(argc!=6)return 2;
        unsigned cpu=(unsigned)strtoul(argv[3],NULL,0),address=(unsigned)strtoul(argv[5],NULL,0);
        if(cpu>1)return 2;
        const char* op=argv[4];
        unsigned off,reg,value;
        if(!strcmp(op,"w8")){off=8;reg=6;value=1;}
        else if(!strcmp(op,"w16")){off=24;reg=2;value=1;}
        else if(!strcmp(op,"w32") || !strcmp(op,"mapped") || !strcmp(op,"cross")){off=0;reg=8;value=12;}
        else if(!strcmp(op,"r32")){off=96;reg=0;value=1;}
        else return 2;
        if(!strcmp(op,"mapped")){
            memcpy(readonly_reference_ram,ram,sizeof(ram));
            readonly_reference_ram[3]=(DevRamRegion){0,0x4000,2,DEV_R|DEV_W};
            profile.ram=readonly_reference_ram;profile.ram_count=4;
        }
        for(unsigned c=0;c<2;++c)profile.cpu[c].R[15]=profile.stops[c].pc;
        profile.cpu[cpu].R[15]=BASE+off;profile.stops[cpu].pc=BASE+off+4;
        profile.cpu[cpu].R[value]=0x12345678;
        profile.cpu[cpu].R[reg]=!strcmp(op,"cross") ? 0 : address;
        DevBootReport bios_report;dev_boot_run(&profile,&bios_report);
        if(!strcmp(op,"cross"))dev_boot_device_write32(cpu,address,1);
        if(!strcmp(op,"mapped") && dev_boot_peek_ram(cpu,address,4)!=0x12345678)dev_fail("mapped boot-window write lost");
        if(bios_report.cpu_instructions[cpu]!=1)dev_fail("authored single access did not execute");
        dev_boot_shutdown();puts("DEV_BOOT_PASS boot-rom-bus");return 0;
    }
    if(!strcmp(mode,"boot-rom-dma")){ /* SOURCE DESTINATION CONTROL [mapped]: one ARM7 DMA0 transfer through the real bus */
        if(argc<6)return 2;
        const uint32_t source=(uint32_t)strtoul(argv[3],NULL,0),destination=(uint32_t)strtoul(argv[4],NULL,0),control=(uint32_t)strtoul(argv[5],NULL,0);
        const int mapped=argc>6 && !strcmp(argv[6],"mapped");
        static const uint8_t word[4]={0x44,0x33,0x22,0x11};
        images[1]=(DevImageSegment){0x02050000,3,word,sizeof(word)};profile.image_count=2;
        if(mapped){
            memcpy(readonly_reference_ram,ram,sizeof(ram));
            readonly_reference_ram[3]=(DevRamRegion){0,0x4000,2,DEV_R|DEV_W};
            profile.ram=readonly_reference_ram;profile.ram_count=4;
            images[2]=(DevImageSegment){source,2,word,sizeof(word)};profile.image_count=3;
        }
        profile.cycle_scheduler=1;profile.cpu[0].R[15]=profile.stops[0].pc;
        profile.cpu[1].R[15]=BASE+672;profile.cpu[1].R[14]=profile.stops[1].pc=BASE+668;
        profile.cpu[1].R[0]=source;profile.cpu[1].R[1]=destination;profile.cpu[1].R[2]=control;profile.cpu[1].R[4]=0x040000b0;
        DevBootReport dma_report;dev_boot_run(&profile,&dma_report);
        printf("control=%08x flags=%08x",dev_boot_device_read32(1,0x040000b8),dev_boot_device_read32(1,0x04000214));
        if(mapped || destination>=0x02000000u)printf(" stored=%08x",dev_boot_peek_ram(1,destination,4));
        dev_boot_shutdown();puts(" DEV_BOOT_PASS boot-rom-dma");return 0;
    }
    if(wide_limit){profile.instruction_limit=DEV_MAX_NATIVE_INSTRUCTIONS;printf("configured_instruction_limit=%llu\n",profile.instruction_limit);}
    if(!strncmp(mode,"save-native",11)){
        authored_save=dev_save_create_blank();if(!authored_save)dev_fail("authored save allocation");
        profile.card_backup=dev_save_interface(authored_save);
        if(strstr(mode,"wel")){uint8_t reply=0;if(profile.card_backup.transfer(authored_save,6,1,&reply)!=DEV_CARD_OK)dev_fail("authored save WREN setup");}
        profile.cycle_scheduler=1;profile.exmem.view[0]=profile.exmem.view[1]=0x4800;
        profile.cpu[0].R[15]=profile.stops[0].pc;profile.cpu[1].R[15]=BASE+1100;profile.stops[1].pc=BASE+1144;
        profile.cpu[1].R[0]=0xa040;profile.cpu[1].R[1]=5;profile.cpu[1].R[2]=0xa000;profile.cpu[1].R[3]=0;profile.cpu[1].R[4]=0x040001a0;
    }else
    if(!strcmp(mode,"geometry-native")){
        if(!dev_geometry_enabled())dev_fail("software3D backend unavailable");
        for(unsigned i=0;i<900;++i)authored_geometry[i]=0x00151515;
        authored_geometry[0]=authored_geometry[2]=0x00001510;authored_geometry[1]=0;authored_geometry[3]=2;
        profile.cycle_scheduler=1;profile.instruction_limit=100000;
        images[1]=(DevImageSegment){0x02050000,1,(const uint8_t*)authored_geometry,sizeof(authored_geometry)};profile.image_count=2;
        ArmCpuState* state=&profile.cpu[0];state->R[15]=BASE+1840;state->R[14]=profile.stops[0].pc=BASE+1912;
        state->R[0]=0x02050000;state->R[1]=0x04000400;state->R[2]=0xfc400000|900;state->R[3]=0x820f;
        state->R[4]=0x040000b0;state->R[5]=0x04000304;state->R[6]=0x04000600;state->R[7]=0x04000640;
        state->R[9]=1u<<30;state->R[12]=0x04000214;profile.ipc.interrupt_flags[0]=1u<<16;
        profile.cpu[1].R[15]=BASE+1460;profile.cpu[1].R[14]=profile.stops[1].pc=BASE+1472;profile.cpu[1].R[9]=1000;
    }else
    if(!strncmp(mode,"card-native-",12)){
        unsigned c=strstr(mode,"arm7")?1u:0u;
        for(unsigned i=0;i<sizeof(authored_card);++i)authored_card[i]=(uint8_t)((i*37)^(i>>8));
        profile.card_source=(DevCardSource){authored_card_read,NULL,sizeof(authored_card),0x20000};
        profile.cycle_scheduler=1;
        profile.exmem.view[0]=profile.exmem.view[1]=(uint16_t)(0x4000|(c<<11));
        for(unsigned cpu=0;cpu<2;++cpu){profile.cpu[cpu].R[15]=BASE+1832;profile.stops[cpu]=(DevStop){BASE+1832,0};}
        ArmCpuState* state=&profile.cpu[c];state->R[15]=BASE+1780;state->R[14]=BASE+1832;
        state->R[0]=0x008000b7;state->R[1]=0;state->R[2]=0xa1000000;state->R[3]=0xc000;
        state->R[4]=0x040001a0;state->R[6]=0x04100010;state->R[7]=0x02070000;
        state->R[8]=0x040000b0;state->R[9]=(c?0xe7000001:0xef000001);state->R[12]=0x04000214;
    }else
    if(!strncmp(mode,"boot-header-",12)){
        const uint32_t values[]={0xaabbccdd,0x11223344,0x55667788};const unsigned offsets[]={0,0x40,0x16c};
        memset(authored_boot_header,0,sizeof(authored_boot_header));
        for(unsigned i=0;i<3;++i)for(unsigned b=0;b<4;++b)authored_boot_header[offsets[i]+b]=(uint8_t)(values[i]>>(8*b));
        profile.main_ram_mirrors=1;images[1]=(DevImageSegment){0x023ffe00,3,authored_boot_header,sizeof(authored_boot_header)};
        profile.image_count=!strcmp(mode,"boot-header-empty")?1:2;
        unsigned offset=!strcmp(mode,"boot-header-fs")?0x40:!strcmp(mode,"boot-header-last")?0x16c:0;
        for(unsigned c=0;c<2;++c){
            profile.cpu[c].R[15]=BASE+484;profile.cpu[c].cpsr=0xff;profile.stops[c]=(DevStop){BASE+486,1};
            profile.cpu[c].R[4]=(c?0x027ffe00u:0x023ffe00u)+offset;
            if(!strcmp(mode,"boot-header-write")){
                profile.cpu[c].R[15]=BASE+864;profile.cpu[c].R[14]=BASE+876;profile.cpu[c].cpsr=0xdf;profile.stops[c]=(DevStop){BASE+876,0};profile.cpu[c].R[0]=0x5a5a;
            }
        }
    }
    else if(!strcmp(mode,"tcm-copy") || !strcmp(mode,"tcm-stale")){
        profile.cpu[0].R[15]=BASE+144;profile.stops[0].pc=BASE+180;profile.cpu[0].R[14]=BASE+180;
        profile.cpu[1].R[15]=profile.stops[1].pc;
        profile.cpu[0].R[0]=BASE+168;profile.cpu[0].R[1]=0x22;
        profile.cpu[0].R[2]=0xc2078;profile.cpu[0].R[3]=0x42078;
        profile.cpu[0].R[10]=!strcmp(mode,"tcm-copy")?0x10:0x11;
    }
    else if(!strcmp(mode,"user-mrc") || !strcmp(mode,"user-mcr")){
        setup(1);second=1;profile.cpu[0].R[1]=0xd0;profile.cpu[0].R[2]=0x42078;
        profile.cpu[0].R[15]=BASE+(!strcmp(mode,"user-mrc")?288u:300u);
        profile.stops[0].pc=BASE+308;profile.cpu[1].R[15]=profile.stops[1].pc;
        images[0]=(DevImageSegment){BASE,3,authored_image,sizeof(authored_image)};profile.image_count=1;
    }
    else if(!strcmp(mode,"dma-hblank")){
        /* Use the existing native DMA register/poll sequence and retire after
         * reading the completed destination and interrupt flags. */
        profile.cycle_scheduler=1;profile.instruction_limit=20000;
        profile.cpu[1].R[15]=profile.stops[1].pc;
        ArmCpuState* cpu=&profile.cpu[0];
        cpu->R[15]=BASE+1848;profile.stops[0].pc=BASE+1896;
        cpu->R[0]=0x02050000;cpu->R[1]=0x02060000;cpu->R[2]=0xd4000001;
        cpu->R[4]=0x040000b0;cpu->R[6]=0x04000214;
        cpu->R[7]=0x02060000;cpu->R[12]=0x04000214;
        images[1]=(DevImageSegment){0x02050000,3,dma_seed,sizeof(dma_seed)};profile.image_count=2;
    }
    else if(!strcmp(mode,"dma-copy") || !strcmp(mode,"dma-half") || !strcmp(mode,"dma-fill") || !strcmp(mode,"dma-tcm") || !strcmp(mode,"dma-timed") || !strcmp(mode,"dma-low") || !strcmp(mode,"dma-low-read")){
        profile.cycle_scheduler=1;profile.cpu[1].R[15]=profile.stops[1].pc;
        profile.cpu[0].R[15]=BASE+(!strcmp(mode,"dma-tcm")?628u:!strcmp(mode,"dma-fill")?636u:640u);
        profile.stops[0].pc=BASE+668;profile.cpu[0].R[14]=BASE+668;
        profile.cpu[0].R[0]=!strcmp(mode,"dma-fill")?0x040000e0:0x02050000;
        /* Keep the unsupported-timing fixture on display-start timing. */
        profile.cpu[0].R[1]=0x02060000;profile.cpu[0].R[2]=!strcmp(mode,"dma-half")?0x80000004:!strcmp(mode,"dma-fill")?0x85000004:!strcmp(mode,"dma-timed")?0x9c000004:0x84000004;
        profile.cpu[0].R[4]=0x040000b0;profile.cpu[0].R[6]=0xaabbccdd;
        profile.cpu[0].R[7]=0x0205000a;profile.cpu[0].R[8]=0x12078;
        images[1]=(DevImageSegment){0x02050000,3,dma_seed,sizeof(dma_seed)};profile.image_count=2;
        if(!strcmp(mode,"dma-low")){
            profile.cpu[0].R[15]=BASE+632;profile.cpu[0].R[8]=0x42078;
            profile.cpu[0].R[0]=0;profile.cpu[0].R[1]=0;profile.cpu[0].R[2]=0x81400001;
        }else if(!strcmp(mode,"dma-low-read")){
            profile.cpu[0].R[15]=BASE+672;profile.cpu[0].R[0]=0;profile.cpu[0].R[2]=0x81400001;
        }
    }
    else if(!strcmp(mode,"timer-arm9") || !strcmp(mode,"timer-arm7")){
        unsigned c=!strcmp(mode,"timer-arm7")?1u:0u;profile.cycle_scheduler=1;
        profile.cpu[1-c].R[15]=profile.stops[1-c].pc;profile.cpu[c].R[15]=BASE+704;
        profile.stops[c].pc=BASE+736;profile.cpu[c].R[14]=BASE+736;
        profile.cpu[c].R[0]=0x00800100;profile.cpu[c].R[2]=0;profile.cpu[c].R[4]=0x04000100;
    }
    else if(!strncmp(mode,"halt-",5)){
        unsigned c=strstr(mode,"arm9")?0u:1u;profile.cycle_scheduler=1;
        profile.cpu[1-c].R[15]=profile.stops[1-c].pc;profile.cpu[c].R[15]=BASE+1680;
        profile.cpu[c].R[14]=profile.stops[c].pc=BASE+1704;
        profile.cpu[c].R[0]=0x00c0fff0;profile.cpu[c].R[4]=0x04000100;profile.cpu[c].R[5]=0x04000214;
        profile.cpu[c].R[7]=(BASE+1696)|1u;profile.ipc.interrupt_enable[c]=8;profile.ipc.master_enable[c]=c?0u:1u;
        if(strstr(mode,"pending"))profile.ipc.interrupt_flags[c]=8;
        if(strstr(mode,"ime-off")){profile.ipc.master_enable[c]=0;profile.ipc.interrupt_flags[c]=8;}
        if(strstr(mode,"noclock"))profile.cycle_scheduler=0;
        if(strstr(mode,"cp15")){profile.cpu[c].R[15]=BASE+1720;profile.cpu[c].R[14]=profile.stops[c].pc=BASE+1736;}
        if(strstr(mode,"arm-swi")){profile.cpu[c].R[15]=BASE+1740;profile.cpu[c].R[14]=profile.stops[c].pc=BASE+1756;}
        if(strstr(mode,"port")){profile.cpu[c].R[15]=BASE+1760;profile.cpu[c].R[14]=profile.stops[c].pc=BASE+1776;profile.cpu[c].R[8]=0x04000301;profile.cpu[c].R[2]=0x80;}
        if(strstr(mode,"peer")){
            profile.cpu[0].R[15]=BASE+1460;profile.cpu[0].R[9]=15;profile.cpu[0].R[14]=profile.stops[0].pc=BASE+1472;
        }
        if(strstr(mode,"both")){
            profile.cpu[0]=profile.cpu[1];profile.stops[0]=profile.stops[1];profile.ipc.interrupt_enable[0]=8;profile.ipc.master_enable[0]=1;
        }
    }
    else if(!strcmp(mode,"wifi-native")){
        profile.cpu[0].R[15]=profile.stops[0].pc;profile.cpu[1].R[15]=BASE+1640;
        profile.cpu[1].R[14]=profile.stops[1].pc=BASE+1672;
        profile.cpu[1].R[0]=8;profile.cpu[1].R[1]=3;profile.cpu[1].R[2]=0x1234;profile.cpu[1].R[3]=0xaabbccdd;
        profile.cpu[1].R[4]=0x048080a0;profile.cpu[1].R[6]=0x04000304;profile.cpu[1].R[7]=0x04808018;profile.cpu[1].R[9]=0x04804000;
    }
    else if(!strcmp(mode,"wifi-wait-native")){
        profile.cpu[0].R[15]=profile.stops[0].pc;profile.cpu[1].R[15]=BASE+1600;
        profile.cpu[1].R[14]=profile.stops[1].pc=BASE+1624;
        profile.cpu[1].R[0]=0xffff;profile.cpu[1].R[1]=3;profile.cpu[1].R[4]=0x04000206;profile.cpu[1].R[6]=0x04000304;
    }
    else if(!strcmp(mode,"rtc-native")){
        profile.cpu[0].R[15]=profile.stops[0].pc;profile.cpu[1].R[15]=BASE+1552;
        profile.cpu[1].R[14]=profile.stops[1].pc=BASE+1568;
        profile.cpu[1].R[0]=0x72;profile.cpu[1].R[4]=0x04000138;
    }
    else if(!strcmp(mode,"input-replay-first")){
        profile.cpu[0].R[15]=profile.stops[0].pc;profile.cpu[1].R[15]=BASE+1512;
        profile.cpu[1].R[14]=profile.stops[1].pc=BASE+1516;
        profile.cpu[1].R[4]=0x04000130;
    }
    else if(!strcmp(mode,"input-native")){
        profile.cpu[0].R[15]=profile.stops[0].pc;profile.cpu[1].R[15]=BASE+1512;
        profile.cpu[1].R[14]=profile.stops[1].pc=BASE+1536;
        profile.cpu[1].R[0]=0x83ff;profile.cpu[1].R[4]=0x04000134;
    }
    else if(!strncmp(mode,"raster-",7)){
        unsigned c=!strcmp(mode,"raster-arm7")?1u:0u;profile.cycle_scheduler=1;
        profile.cpu[1-c].R[15]=profile.stops[1-c].pc;
        profile.cpu[c].R[15]=BASE+1480;profile.cpu[c].R[14]=profile.stops[c].pc=BASE+1508;
        profile.cpu[c].R[0]=0x120;profile.cpu[c].R[4]=0x04000004;
    }
    else if(!strcmp(mode,"sound-pcm-native")){
        profile.instruction_limit=10000;profile.cycle_scheduler=1;profile.cpu[1].R[15]=BASE+1420;profile.cpu[1].R[14]=profile.stops[1].pc=BASE+1456;
        profile.cpu[0].R[15]=BASE+1460;profile.cpu[0].R[14]=profile.stops[0].pc=BASE+1472;
        profile.cpu[0].R[9]=2000;profile.cpu[0].R[10]=0x5a5a5a5a;
        images[1]=(DevImageSegment){0x03801000,2,dma_seed,sizeof(dma_seed)};profile.image_count=2;
        profile.cpu[1].R[0]=0x03801000;profile.cpu[1].R[1]=0xff00;profile.cpu[1].R[2]=4;
        profile.cpu[1].R[3]=0x807f;profile.cpu[1].R[4]=0x04000400;profile.cpu[1].R[5]=0x04000500;
        profile.cpu[1].R[6]=0x8840007f;profile.cpu[1].R[7]=1024;
    }
    else if(!strncmp(mode,"sound-native",12)){
        profile.cpu[0].R[15]=profile.stops[0].pc;profile.cpu[1].R[15]=BASE+1340;
        profile.cpu[1].R[14]=profile.stops[1].pc=BASE+1384;
        profile.cpu[1].R[0]=profile.cpu[1].R[1]=0xffffffff;
        profile.cpu[1].R[2]=0x7fffffff;
        profile.cpu[1].R[3]=0;
        profile.cpu[1].R[4]=0x04000500;profile.cpu[1].R[7]=0x04000400;profile.cpu[1].R[9]=0x04000304;
    }
    else if(!strncmp(mode,"crc16-",6)){
        unsigned c=strstr(mode,"-7")?1u:0u;int split=strstr(mode,"split")!=NULL;
        profile.cycle_scheduler=1;profile.cpu[1-c].R[15]=profile.stops[1-c].pc;
        profile.cpu[c].cpsr=0xa00000ff;profile.cpu[c].R[15]=BASE+(split?1320u:1300u);
        profile.stops[c]=(DevStop){BASE+(split?1328u:1304u),1};profile.cpu[c].R[14]=profile.stops[c].pc|1u;
        images[1]=(DevImageSegment){0x02050000,3,dma_seed,sizeof(dma_seed)};profile.image_count=2;
        profile.cpu[c].R[0]=0xabcdffff;profile.cpu[c].R[1]=0x02050000;profile.cpu[c].R[2]=split?8:16;
        profile.cpu[c].R[3]=0x12345678;profile.cpu[c].R[8]=8;
        if(strstr(mode,"zero")){profile.cpu[c].R[1]=0;profile.cpu[c].R[2]=0;}
        if(strstr(mode,"address"))++profile.cpu[c].R[1];
        if(strstr(mode,"odd"))++profile.cpu[c].R[2];
        if(strstr(mode,"wrap"))profile.cpu[c].R[1]=0xfffffff8;
        if(strstr(mode,"unmapped"))profile.cpu[c].R[1]=0x01000000;
    }
    else if(!strncmp(mode,"math-",5)){
        int sqrt=strstr(mode,"sqrt")!=NULL;profile.cycle_scheduler=1;
        profile.cpu[1].R[15]=profile.stops[1].pc;
        profile.cpu[0].R[15]=BASE+(sqrt?1260u:1200u);
        profile.cpu[0].R[14]=profile.stops[0].pc=BASE+(sqrt?1292u:1248u);
        profile.cpu[0].R[4]=sqrt?0x040002b0:0x04000280;
        profile.cpu[0].R[0]=0;profile.cpu[0].R[1]=sqrt?144:123;profile.cpu[0].R[2]=sqrt?0:10;profile.cpu[0].R[3]=0;
        if(!strcmp(mode,"math-div-negative")){profile.cpu[0].R[1]=(uint32_t)-123;profile.cpu[0].R[3]=0xffffffff;}
        if(!strcmp(mode,"math-div-zero")){profile.cpu[0].R[1]=(uint32_t)-7;profile.cpu[0].R[2]=0;}
        if(!strcmp(mode,"math-sqrt64")){profile.cpu[0].R[0]=1;profile.cpu[0].R[1]=profile.cpu[0].R[2]=0xffffffff;}
    }
    else if(!strncmp(mode,"spi-native",10)){
        profile.cycle_scheduler=1;profile.cpu[0].R[15]=profile.stops[0].pc;
        profile.cpu[1].R[15]=BASE+1100;profile.cpu[1].R[14]=profile.stops[1].pc=BASE+1152;
        profile.cpu[1].R[4]=0x040001c0;profile.cpu[1].R[0]=0x8802;profile.cpu[1].R[2]=0x8002;
        profile.cpu[1].R[1]=!strcmp(mode,"spi-native-battery")?0x81:0x80;profile.cpu[1].R[3]=0;
        if(!strcmp(mode,"spi-native-irq")){profile.cpu[1].R[0]|=0x4000;profile.cpu[1].R[2]|=0x4000;}
        if(!strcmp(mode,"spi-native-status")){profile.cpu[1].R[0]|=0x100;profile.cpu[1].R[2]|=0x100;profile.cpu[1].R[1]=5;}
        if(!strcmp(mode,"spi-native-firmware"))profile.cpu[1].R[0]|=0x100;
        if(!strcmp(mode,"spi-native-touch"))profile.cpu[1].R[0]|=0x200;
        if(!strcmp(mode,"spi-native-temperature") || !strcmp(mode,"spi-native-touch-idle")){
            profile.cpu[1].R[0]=0x8a02;profile.cpu[1].R[2]=0x8202;
            profile.cpu[1].R[1]=!strcmp(mode,"spi-native-temperature")?0x84:0x90;
        }
    }
    else if(!strncmp(mode,"irq-native",10) || !strcmp(mode,"irq-bad-stack") || !strcmp(mode,"irq-bad-return") || !strcmp(mode,"irq-masked") || !strcmp(mode,"irq-wrapper-limit")){
        unsigned c=!strncmp(mode,"irq-native7",11)?1u:0u;
        profile.native_irq=profile.cycle_scheduler=1;profile.cpu[1-c].R[15]=profile.stops[1-c].pc;
        profile.cpu[c].R[15]=BASE+(c?900u:896u);profile.cpu[c].cpsr=0xa00000df;
        profile.cpu[c].R[0]=0x11223344;profile.cpu[c].R[1]=!strcmp(mode,"irq-masked")?0xdf:0x5f;
        profile.cpu[c].R[2]=0xdeadbeef;profile.cpu[c].R[3]=0xcafef00d;profile.cpu[c].R[12]=0xaabbccdd;
        profile.cpu[c].R[4]=0x02050000;profile.cpu[c].R[5]=1u<<16;
        profile.cpu[c].R[6]=c?0x0380fffc:0x027c3ffc;
        profile.cpu[c].R[7]=!strcmp(mode,"irq-native9-thumb") || !strcmp(mode,"irq-native7-thumb")?(BASE+1000)|1u:BASE+928;
        profile.cpu[c].R[8]=0x12078;profile.cpu[c].R[14]=profile.stops[c].pc=BASE+916;
        profile.cpu[c].banked_sp[ARM_BANK_IRQ]=c?0x0380fe00:0x027c3f00;
        profile.ipc.interrupt_enable[c]=profile.ipc.interrupt_flags[c]=1u<<16;profile.ipc.master_enable[c]=1;
        if(!strcmp(mode,"irq-bad-stack"))profile.cpu[c].banked_sp[ARM_BANK_IRQ]=0;
        if(!strcmp(mode,"irq-bad-return"))profile.cpu[c].R[15]=0xfffffe00;
        if(strstr(mode,"f-clear"))profile.cpu[c].R[1]=0x1f;
        if(strstr(mode,"resume")){
            profile.cpu[c].R[15]=BASE+(c?564u:560u);profile.cpu[c].R[10]=(BASE+520)|1u;
            profile.cpu[c].R[2]=1;profile.cpu[c].R[3]=0x66;profile.ipc.master_enable[c]=0;
        }
        if(!strcmp(mode,"irq-wrapper-limit")){profile.cpu[c].R[7]=0xfffffe00;profile.instruction_limit=6;}
    }
    else if(!strncmp(mode,"logo-",5)){
        unsigned c=!strcmp(mode,"logo-arm7")?1u:0u;
        memcpy(readonly_reference_ram,ram,sizeof(ram));
        readonly_reference_ram[3]=(DevRamRegion){0xffff0020,156,1,DEV_R};
        profile.ram=readonly_reference_ram;profile.ram_count=4;
        images[1]=(DevImageSegment){0xffff0020,1,authored_reference,sizeof(authored_reference)};profile.image_count=2;
        profile.cpu[1-c].R[15]=profile.stops[1-c].pc;profile.cpu[c].R[4]=!strcmp(mode,"logo-outside")?0xffff001c:0xffff0020;
        if(!strcmp(mode,"logo-end"))profile.cpu[c].R[4]=0xffff00bc;
        profile.cpu[c].R[15]=BASE+484;profile.cpu[c].cpsr=0xff;profile.stops[c]=(DevStop){BASE+486,1};
        if(!strcmp(mode,"logo-write")){profile.cpu[c].R[15]=BASE+864;profile.cpu[c].cpsr=0xdf;}
        if(!strcmp(mode,"logo-execute")){
            bad_entry=g_dispatch_authored_cpu0[0];bad_validation=*bad_entry.validation;
            bad_entry.addr=bad_validation.addr=0xffff0020;bad_entry.thumb=0;
            bad_validation.size=4;bad_validation.expected=authored_reference;bad_validation.dependency_count=0;
            bad_entry.validation=&bad_validation;profile.banks[0].entries=&bad_entry;profile.banks[0].count=1;
            profile.cpu[0].R[15]=0xffff0020;profile.cpu[0].cpsr=0xdf;
        }
    }
    else if(!strcmp(mode,"bios-memory")){
        profile.cpu[1].R[15]=profile.stops[1].pc;
        profile.cpu[0].R[15]=BASE+484;profile.cpu[0].cpsr=0xff;profile.cpu[0].R[4]=0xffff0020;
    }
    else if(!strncmp(mode,"slot-",5)){
        unsigned c=!strncmp(mode,"slot-arm7",9)?1u:0u;profile.cycle_scheduler=1;profile.empty_gba_slot=1;
        unsigned control=(c || !strcmp(mode,"slot-unselected"))?0x4080u:0x4000u;
        control|=strstr(mode,"timing")?0u:!strcmp(mode,"slot-pattern") || c?8u:12u;
        profile.exmem.view[0]=profile.exmem.view[1]=control;
        profile.cpu[1-c].R[15]=profile.stops[1-c].pc;profile.cpu[c].R[15]=BASE+864;
        profile.stops[c].pc=BASE+876;profile.cpu[c].R[14]=BASE+876;profile.cpu[c].R[0]=0;
        profile.cpu[c].R[4]=!strcmp(mode,"slot-sram")?0x0a000000:0x08000024;
    }
    else if(!strcmp(mode,"exmem") || !strcmp(mode,"exmem-mode")){
        profile.cycle_scheduler=1;
        for(unsigned c=0;c<2;++c){profile.cpu[c].R[15]=BASE+864;profile.stops[c].pc=BASE+876;
            profile.cpu[c].R[14]=BASE+876;profile.cpu[c].R[4]=0x04000204;
            profile.cpu[c].R[0]=c?0x2a:!strcmp(mode,"exmem-mode")?0:0xc8d5;}
    }
    else if(!strncmp(mode,"post-",5)){
        unsigned c=!strcmp(mode,"post-arm9")?0u:1u;profile.cycle_scheduler=1;
        profile.cpu[1-c].R[15]=profile.stops[1-c].pc;profile.cpu[c].R[15]=BASE+744;
        profile.stops[c].pc=BASE+768;profile.cpu[c].R[14]=BASE+768;
        profile.cpu[c].R[0]=0xff;profile.cpu[c].R[2]=!strcmp(mode,"post-halt")?0x8000:0;
        profile.cpu[c].R[4]=0x04000300;
    }
    else if(!strncmp(mode,"cpuset-",7)){
        unsigned c=strstr(mode,"-7")?1u:0u;profile.cycle_scheduler=1;
        profile.cpu[1-c].R[15]=profile.stops[1-c].pc;
        profile.cpu[c].R[15]=BASE+488;profile.cpu[c].cpsr=0xa00000ff;
        profile.stops[c]=(DevStop){BASE+492,1};profile.cpu[c].R[14]=(BASE+492)|1u;
        profile.cpu[c].R[0]=0x02050000;profile.cpu[c].R[1]=0x02060000;
        profile.cpu[c].R[2]=strstr(mode,"half")?4u:0x04000004u;
        if(strstr(mode,"fill"))profile.cpu[c].R[2]|=0x01000000;
        if(strstr(mode,"overlap"))profile.cpu[c].R[1]=0x02050004;
        if(strstr(mode,"zero")){profile.cpu[c].R[0]=0;profile.cpu[c].R[1]=0;profile.cpu[c].R[2]=0;}
        if(strstr(mode,"unaligned"))profile.cpu[c].R[0]|=1;
        images[1]=(DevImageSegment){0x02050000,3,dma_seed,sizeof(dma_seed)};profile.image_count=2;
    }
    else if(!strcmp(mode,"wait-peer")){
        profile.cycle_scheduler=1;profile.cpu[1].R[15]=BASE+480;profile.cpu[1].cpsr=0xff;
        profile.cpu[1].R[0]=1000;profile.cpu[1].R[4]=0x02020000;profile.cpu[1].R[14]=(BASE+484)|1u;
        profile.stops[1]=(DevStop){BASE+486,1};
    }
    else if(!strcmp(mode,"wait-by-loop") || !strcmp(mode,"wait-zero") || !strcmp(mode,"wait-invalid") || !strcmp(mode,"bios-unsupported") ||
            !strcmp(mode,"wait-arm9") || !strcmp(mode,"wait-zero9") || !strcmp(mode,"wait-invalid9")){
        unsigned c=!strcmp(mode,"bios-unsupported") || !strcmp(mode,"wait-arm9") || !strcmp(mode,"wait-zero9") || !strcmp(mode,"wait-invalid9")?0u:1u;
        for(unsigned i=0;i<2;++i)profile.cpu[i].R[15]=profile.stops[i].pc;
        profile.cpu[c].R[15]=BASE+(!strcmp(mode,"bios-unsupported")?496u:480u);profile.cpu[c].cpsr=0xa00000ff;
        profile.cpu[c].R[0]=!strcmp(mode,"wait-zero") || !strcmp(mode,"wait-zero9")?0u:!strcmp(mode,"wait-invalid") || !strcmp(mode,"wait-invalid9")?0x80000000u:1000u;
        profile.cpu[c].R[14]=(BASE+484)|1u;profile.stops[c]=(DevStop){BASE+484,1};
    }
    else if(!strncmp(mode,"clz-",4) && mode[4]>='0' && mode[4]<='4' && !mode[5]){
        static const uint32_t operands[]={0,1,0x80000000,0x00f00000,0xffffffff};
        profile.cpu[0].R[15]=BASE+312;profile.stops[0].pc=BASE+316;profile.cpu[1].R[15]=profile.stops[1].pc;
        profile.cpu[0].R[1]=operands[mode[4]-'0'];profile.cpu[0].cpsr|=0xa0000000;
    }
    else if(!strncmp(mode,"multiply-",9)){
        int cpu=strstr(mode,"7")?1:0;int thumb=strstr(mode,"thumb")!=NULL;
        for(unsigned c=0;c<2;++c)profile.cpu[c].R[15]=profile.stops[c].pc;
        profile.cpu[cpu].R[15]=BASE+(thumb?264u:308u);profile.cpu[cpu].cpsr|=0x20000000u|(thumb?32u:0u);
        profile.cpu[cpu].R[1]=7;profile.cpu[cpu].R[2]=9;profile.cpu[cpu].R[3]=2;
        profile.stops[cpu]=(DevStop){BASE+(thumb?266u:312u),(unsigned)thumb};
    }
    else if(!strncmp(mode,"wram-",5) && mode[5]>='0' && mode[5]<='3' && !mode[6]){
        setup(1);second=1;profile.ds_wram=1;profile.initial_wramcnt=3;
        profile.cpu[0].R[15]=BASE+8;profile.cpu[0].R[6]=0x04000247;profile.cpu[0].R[1]=(unsigned)(mode[5]-'0');
        profile.stops[0].pc=BASE+12;profile.cpu[1].R[15]=profile.stops[1].pc;
        images[0]=(DevImageSegment){BASE,3,authored_image,sizeof(authored_image)};
        images[1]=(DevImageSegment){0x03000000,3,wram_seed,4};images[2]=(DevImageSegment){0x03004000,3,wram_seed+4,4};
        images[3]=(DevImageSegment){0x03800000,2,wram_seed+8,4};profile.image_count=4;
    }
    else if(!strcmp(mode,"main-mirror")){profile.main_ram_mirrors=1;profile.cpu[0].R[0]=profile.cpu[1].R[0]=0x02700000;}
    else if(!strcmp(mode,"palette-native") || !strcmp(mode,"oam-native"))profile.cpu[0].R[0]=profile.cpu[1].R[0]=!strcmp(mode,"oam-native")?0x07000000:0x05000000;
    else if(!strcmp(mode,"wram-copy") || !strcmp(mode,"wram-copy-stale") || !strcmp(mode,"copy-diagnostic") || !strcmp(mode,"copy-owned-source") || !strcmp(mode,"copy-ambiguous") || !strcmp(mode,"wram-thumb-copy")){
        memcpy(executable_ram,ram,sizeof(ram));executable_ram[1].permissions|=DEV_X;profile.ram=executable_ram;
        profile.ds_wram=1;profile.initial_wramcnt=3;profile.cpu[0].R[15]=profile.stops[0].pc;
        profile.cpu[1].R[15]=BASE+452;profile.stops[1].pc=BASE+468;profile.cpu[1].R[14]=BASE+468;
        profile.cpu[1].R[0]=BASE+768;profile.cpu[1].R[1]=0x037f8000;profile.cpu[1].R[2]=!strcmp(mode,"wram-copy-stale")?0x67:0x66;
        if(!strcmp(mode,"wram-thumb-copy")){
            profile.cpu[1].R[15]=BASE+600;profile.stops[1]=(DevStop){BASE+612,1};profile.cpu[1].R[14]=(BASE+612)|1u;
            profile.cpu[1].R[0]=BASE+832;profile.cpu[1].R[1]=0x037f8040;profile.cpu[1].R[8]=0x037f8041;
        }
        if(!strcmp(mode,"copy-diagnostic") || !strcmp(mode,"copy-owned-source") || !strcmp(mode,"copy-ambiguous")){
            if(!strcmp(mode,"copy-diagnostic") || !strcmp(mode,"copy-owned-source")){
                images[0]=(DevImageSegment){BASE+452,2,authored_image+452,16};
                images[1]=(DevImageSegment){BASE+768,2,authored_image+768,256};profile.image_count=2;
            }
            if(!strcmp(mode,"copy-owned-source")){
                images[2]=(DevImageSegment){BASE+1536,3,authored_image+768,256};profile.image_count=3;
                profile.copy_source_image[1]=2;
            }
            copy_output=output;profile.missing_copy=copy_diagnostic;
        }else{
            DevNativeBank extra={g_dispatch_arm7_wram,g_dispatch_arm7_wram_len,arm7_wram_static};
            if(!dev_boot_merge_bank(&profile.banks[1],&extra,combined_bank,512))dev_fail("authored copied-bank merge");
        }
    }
    else if(!strcmp(mode,"copy-source-index"))profile.copy_source_image[1]=5;
    else if(!strcmp(mode,"copy-source-hidden")){profile.copy_source_image[1]=1;images[0].cpu_mask=1;}
    else if(!strcmp(mode,"unsorted") || !strcmp(mode,"duplicate")){
        selected[0][0]=profile.banks[0].entries[!strcmp(mode,"unsorted")?1:0];selected[0][1]=profile.banks[0].entries[0];
        profile.banks[0].entries=selected[0];profile.banks[0].count=2;
        if(!strcmp(mode,"duplicate")){profile.stops[0].pc=BASE+4;profile.cpu[1].R[15]=profile.stops[1].pc;}
    }
    else if(!strcmp(mode,"ipc-limit"))profile.ipc.event_limit=1;
    else if(!strcmp(mode,"limit"))profile.instruction_limit=1;
    else if(!strcmp(mode,"missing"))profile.cpu[0].R[15]=BASE+0x1f0;
    else if(!strcmp(mode,"io"))profile.cpu[0].R[4]=0x04000ffc;
    else if(!strcmp(mode,"irq")){profile.cpu[0].cpsr&=~0x80u;profile.ipc.interrupt_enable[0]=profile.ipc.interrupt_flags[0]=1;}
    else if(!strcmp(mode,"tcm"))profile.cpu[0].R[0]=0x01000000;
    else if(!strcmp(mode,"private")){setup(1);profile.cpu[0].R[0]=0x03800020;second=1;}
    else if(!strcmp(mode,"code-write")){setup(1);profile.cpu[0].R[0]=BASE+320;second=1;}
    else if(!strcmp(mode,"image-data")){setup(1);second=1;profile.image_count=1;images[0]=(DevImageSegment){BASE,3,authored_image,sizeof(authored_image)};profile.cpu[0].R[3]=BASE+200;}
    else if(!strcmp(mode,"overlap") || !strcmp(mode,"shared-code")){
        setup(1);second=1;profile.cpu[0].R[3]=BASE+(!strcmp(mode,"shared-code")?364u:352u);
        if(!strcmp(mode,"overlap")){profile.ram=split_ram;profile.ram_count=4;}
        for(unsigned c=0;c<2;++c){unsigned n=0;
            for(unsigned i=0;i<profile.banks[c].count;++i){const NdsDispatchEntry* e=&profile.banks[c].entries[i];
                if(e->addr>=BASE+(c?352u:320u) && e->addr<BASE+(c?368u:336u))selected[c][n++]=*e;}
            if(n!=4)dev_fail("authored filtered bank");
            profile.banks[c].entries=selected[c];profile.banks[c].count=n;
        }
    }
    else if(!strcmp(mode,"status") || !strcmp(mode,"banked") || !strcmp(mode,"cp15") || !strcmp(mode,"invalid-mode")){
        setup(1);second=1;profile.cpu[0].R[15]=BASE+288;profile.cpu[0].R[1]=!strcmp(mode,"status")?0xdf:0xd3;
        images[0]=(DevImageSegment){BASE+288,1,authored_image+288,4};profile.image_count=1;
        profile.stops[0]=(DevStop){BASE+292,0};profile.cpu[1].R[15]=profile.stops[1].pc;
        if(!strcmp(mode,"invalid-mode"))profile.cpu[0].R[1]=0xd5;
        if(!strcmp(mode,"cp15")){profile.cpu[0].R[15]=BASE+292;images[0]=(DevImageSegment){BASE+292,1,authored_image+292,4};profile.stops[0].pc=BASE+296;}
    }
    else if(!strcmp(mode,"dependency") || !strcmp(mode,"bad-span")){
        const NdsDispatchEntry* original=NULL;
        for(unsigned i=0;i<profile.banks[0].count;++i)if(profile.banks[0].entries[i].addr==BASE)original=&profile.banks[0].entries[i];
        if(!original || !original->validation)dev_fail("authored dependency fixture");
        bad_entry=*original;bad_validation=*original->validation;
        bad_dependency=(NdsStaticValidationRange){0x01000000,4,authored_image};
        bad_validation.dependencies=&bad_dependency;bad_validation.dependency_count=1;
        if(!strcmp(mode,"bad-span")){bad_validation.addr=BASE+4;bad_validation.size=4;bad_validation.expected=authored_image+4;bad_validation.dependency_count=0;}
        bad_entry.validation=&bad_validation;profile.banks[0].entries=&bad_entry;profile.banks[0].count=1;
    }
    else if(!second && strcmp(mode,"normal") && strcmp(mode,"palette-native") && strcmp(mode,"oam-native") && strcmp(mode,"main-mirror") && strncmp(mode,"multiply-",9) && strncmp(mode,"clz-",4))dev_fail("unknown authored option");
    profile.memory_trace=memory_trace_requested;
    if(memory_trace_requested && !strcmp(mode,"tcm-stale")){profile.memory_watch_kind=1;profile.memory_watch_offset=168;profile.memory_watch_trigger=2;}
    if(memory_trace_requested && (!strcmp(mode,"dma-copy") || !strcmp(mode,"dma-timed"))){
        profile.memory_watch_kind=3;profile.memory_watch_backing=0;profile.memory_watch_offset=!strcmp(mode,"dma-copy")?0x60000:0x50000;
    }
    if(memory_trace_requested && !strcmp(mode,"dma-half")){
        profile.memory_watch_kind=3;profile.memory_watch_backing=0;profile.memory_watch_offset=0x50000;
        profile.memory_watch_reads=1;profile.memory_watch_trigger=1;
    }
    DevBootReport report;dev_boot_run(&profile,&report);
    if(dev_wall_seconds()!=(wall_requested?wall_requested:5))dev_fail("authored wall time profile");
    if(!strncmp(mode,"save-native",11)){
        unsigned expected=strstr(mode,"wel")?2u:0u;
        if(report.card_serial_bytes!=2 || report.cpu[1].R[6]!=expected || (report.cpu[1].R[5]&0x80) || report.cpu_instructions[0])dev_fail("authored native EEPROM status/hold/timing");
    }else
    if(!strcmp(mode,"duplicate")){
        if(report.instructions!=1 || report.cpu_instructions[0]!=1 || report.cpu_instructions[1])dev_fail("authored equivalent native versions");
    }else
    if(!strcmp(mode,"geometry-native")){
        if(report.dma_units[0]!=900 || report.cpu[0].R[10]!=4096 || report.cpu[0].R[11]!=4096 ||
            (report.cpu[0].R[0]&0x210100)!=0x210100 || (report.cpu[0].R[1]&0x210100)!=0x10100 || !report.geometry_stall_ticks || report.cpu_instructions[1]!=2001)
            dev_fail("authored native geometry DMA/stall/peer/IRQ/matrix");
    }else
    if(!strncmp(mode,"card-native-",12)){
        unsigned c=strstr(mode,"arm7")?1u:0u;
        if(report.dma_units[c]!=128 || report.card_transfers!=1 || report.card_rom_words!=128 || (report.cpu[c].R[11]&0x80100)!=0x80100)dev_fail("authored native card DMA/IRQ");
        for(unsigned i=0;i<128;++i){uint32_t value=0;for(unsigned b=0;b<4;++b)value|=(uint32_t)authored_card[0x8000+4*i+b]<<(b*8);
            if(dev_boot_peek_ram(c,0x02070000+4*i,4)!=value)dev_fail("authored native card block data");}
    }else
    if(!strncmp(mode,"boot-header-",12)){
        uint32_t expected=!strcmp(mode,"boot-header-empty")?0:!strcmp(mode,"boot-header-fs")?0x11223344:!strcmp(mode,"boot-header-last")?0x55667788:0xaabbccdd;
        if(!strcmp(mode,"boot-header-write")){
            if(report.instructions!=6 || report.cpu[0].R[3]!=0x5a5a || report.cpu[1].R[3]!=0x5a5a || dev_boot_peek_ram(1,0x027ffe00,4)!=0xaabb5a5a)
                dev_fail("authored writable boot header RAM");
        }else if(report.instructions!=2 || report.cpu[0].R[2]!=expected || report.cpu[1].R[2]!=expected)dev_fail("authored shared boot header RAM/mirror");
    }else
    if(!strncmp(mode,"halt-",5)){
        unsigned c=strstr(mode,"arm9")?0u:1u,pending=strstr(mode,"pending")!=NULL;
        unsigned peer=strstr(mode,"peer")!=NULL,both=strstr(mode,"both")!=NULL;
        if(report.halt_entries[c]!=1 || report.halt_wakes[c]!=1 || (!pending && !report.halt_ticks[c]) ||
           (pending && report.halt_ticks[c]) || report.cpu[c].R[6]!=8 || report.irq_entries[c] ||
           report.cpu_instructions[1-c]!=(peer?31u:both?5u:0u) ||
           report.instructions!=(peer?36u:both?10u:strstr(mode,"cp15") || strstr(mode,"arm-swi") || strstr(mode,"port")?4u:5u) ||
           (peer && report.cpu[0].R[9]) || (both && (report.halt_entries[0]!=1 || report.halt_wakes[0]!=1 || !report.halt_ticks[0] || report.cpu[0].R[6]!=8)))
            dev_fail("authored native halt wake/timing");
    }else
    if(!strcmp(mode,"wifi-native")){
        if(report.instructions!=8 || report.cpu[1].R[5]!=0x18 || report.cpu[1].R[8]!=0x1234 || report.cpu[1].R[10]!=0xaabbccdd)
            dev_fail("authored native wireless initialization");
    }else
    if(!strcmp(mode,"wifi-wait-native")){
        if(report.instructions!=6 || report.cpu[1].R[5] || report.cpu[1].R[7]!=0x3f)dev_fail("authored powered WiFi wait latch");
    }else
    if(!strcmp(mode,"rtc-native")){
        if(report.instructions!=4 || report.cpu[1].R[5] || report.cpu[1].R[6]!=0x72)dev_fail("authored native RTC port");
    }else
    if(!strcmp(mode,"input-replay-first")){
        if(report.instructions!=1 || report.cpu[1].R[5]!=0x3fe)dev_fail("authored first-step replay input");
    }else
    if(!strcmp(mode,"input-native")){
        if(report.instructions!=6 || report.cpu[1].R[5]!=0x8004 || report.cpu[1].R[6]!=0x81ff ||
           report.cpu[1].R[7]!=0x3ff || report.cpu[1].R[8]!=0x7f)dev_fail("authored native input/RCNT");
    }else
    if(!strncmp(mode,"raster-",7)){
        unsigned c=!strcmp(mode,"raster-arm7")?1u:0u;
        if(report.cpu[c].R[5]!=0x124 || report.cpu[c].R[6]!=1 || !(report.cpu[c].R[7]&4u))
            dev_fail("authored native raster status/IRQ");
    }else
    if(!strcmp(mode,"sound-pcm-native")){
        int16_t samples[64];unsigned count=dev_audio_output(samples,32),nonzero=0;
        for(unsigned i=0;i<2*count;++i)if(samples[i])++nonzero;
        if(!count || !nonzero || dev_audio_frames()<count || report.cpu[1].R[8]!=0x8840007f ||
           report.cpu[0].R[9] || report.cpu[0].R[10]!=0x5a5a5a5a || report.cpu[1].R[7])
            dev_fail("authored native PCM/peer context");
    }else
    if(!strcmp(mode,"sound-native")){
        if(report.instructions!=11 || report.cpu[1].R[5]!=0xbf7f || report.cpu[1].R[6]!=0x3ff ||
           report.cpu[1].R[8]!=0x7f7f837f || report.cpu[1].R[10]!=3 || report.cpu[1].R[11]!=0xbf)
            dev_fail("authored native sound configuration");
    }else
    if(!strncmp(mode,"crc16-",6)){
        unsigned c=strstr(mode,"-7")?1u:0u;int zero=strstr(mode,"zero")!=NULL,split=strstr(mode,"split")!=NULL;
        if(report.instructions!=(split?4u:2u) || report.thumb_instructions!=report.instructions ||
           report.cpu[c].R[0]!=(zero?0xffffu:0x2338u) || report.cpu[c].R[3]!=(zero?0x12345678u:0xdeadu) ||
           report.cpu[c].cpsr!=profile.cpu[c].cpsr || report.cpu[c].R[1]!=(profile.cpu[c].R[1]+(split?8u:0u)) ||
           report.cpu[c].R[2]!=profile.cpu[c].R[2] || memcmp(report.cpu[c].R+4,profile.cpu[c].R+4,9*sizeof(uint32_t)))
            dev_fail("authored GetCRC16 result/state");
    }else
    if(!strncmp(mode,"math-",5)){
        int sqrt=strstr(mode,"sqrt")!=NULL,negative=!strcmp(mode,"math-div-negative"),zero=!strcmp(mode,"math-div-zero");
        uint32_t result=sqrt?(!strcmp(mode,"math-sqrt64")?0xffffffffu:12u):zero?1u:negative?(uint32_t)-12:12u;
        if(report.cpu[0].R[6]!=result || report.cpu[0].R[5]!=(zero?0x4000u:!strcmp(mode,"math-sqrt64")?1u:0u) ||
           (!sqrt && (report.cpu[0].R[7]!=(zero?(uint32_t)-7:negative?(uint32_t)-3:3u) ||
                      report.cpu[0].R[10]!=(negative || zero?0xffffffffu:0u))))dev_fail("authored native division/sqrt result");
    }else
    if(!strncmp(mode,"spi-native",10)){
        unsigned irq=!strcmp(mode,"spi-native-irq"),status=!strcmp(mode,"spi-native-status");
        unsigned temperature=!strcmp(mode,"spi-native-temperature"),touch_idle=!strcmp(mode,"spi-native-touch-idle");
        if(report.instructions<=13 || report.instructions>=2000 || report.cpu_instructions[0] || report.cpu_instructions[1]!=report.instructions ||
           report.cpu[1].R[5]!=(temperature || touch_idle?0x8202u:status?0x8102u:irq?0xc002u:0x8002u) ||
           report.cpu[1].R[6]!=(temperature?62u:touch_idle?127u:!strcmp(mode,"spi-native-battery") || status?0u:0x0du) ||
           report.cpu[1].R[7]!=(irq?1u<<23:0u))dev_fail("authored native SPI completion/data/IRQ");
    }else if(!strncmp(mode,"irq-native",10) || !strcmp(mode,"irq-masked")){
        unsigned c=!strncmp(mode,"irq-native7",11)?1u:0u,masked=!strcmp(mode,"irq-masked");
        unsigned thumb=!strcmp(mode,"irq-native9-thumb"),resume=strstr(mode,"resume")!=NULL;
        uint32_t expected_status=0xa0000000u|profile.cpu[c].R[1];
        if(report.instructions!=(masked?5u:resume?(c?22u:23u):thumb?14u:c?18u:19u) || report.irq_entries[c]!=(masked?0u:1u) ||
           report.irq_returns[c]!=(masked?0u:1u) || report.irq_entries[1-c] || report.irq_returns[1-c] ||
           report.cpu[c].cpsr!=expected_status || report.cpu[c].R[9]!=0x66 ||
           report.cpu[c].R[0]!=(resume?0x04000208u:0x11223344u) || report.cpu[c].R[1]!=profile.cpu[c].R[1] ||
           report.cpu[c].R[2]!=profile.cpu[c].R[2] || report.cpu[c].R[3]!=profile.cpu[c].R[3] || report.cpu[c].R[12]!=0xaabbccdd ||
           report.cpu[c].R[13]!=profile.cpu[c].R[13] || report.cpu[c].R[14]!=BASE+916 ||
           report.cpu[c].banked_sp[ARM_BANK_IRQ]!=profile.cpu[c].banked_sp[ARM_BANK_IRQ] ||
           (!masked && report.cpu[c].banked_lr[ARM_BANK_IRQ]!=BASE+(resume?530u:912u)) ||
           report.thumb_instructions!=(resume?5u:thumb?9u:0u))dev_fail("authored native IRQ restoration");
        if(!masked && (dev_boot_peek_ram(c,0x02050000,4)!=1 ||
           (!thumb && (dev_boot_peek_ram(c,0x02050008,4)!=((expected_status&~0x3fu)|0x92u) ||
                       dev_boot_peek_ram(c,0x0205000c,4)!=(expected_status|(resume?0x20u:0u))))))
            dev_fail("authored native IRQ mode/status");
    }else if(!strcmp(mode,"logo-read")){
        if(report.instructions!=1 || report.cpu[0].R[2]!=0xdf9b5713 || dev_boot_peek_ram(0,0xffff00b8,4))
            dev_fail("authored readonly data reference");
    }else if(!strncmp(mode,"slot-",5)){
        unsigned c=!strncmp(mode,"slot-arm7",9)?1u:0u;
        unsigned expected=!strcmp(mode,"slot-unselected")?0u:strstr(mode,"timing")?0xfe1au:!strcmp(mode,"slot-pattern") || c?0x12u:0xffffu;
        if(report.instructions!=3 || report.cpu[c].R[3]!=expected)dev_fail("authored empty GBA slot");
    }else if(!strcmp(mode,"exmem")){
        if(report.instructions!=6 || report.cpu[0].R[3]!=0xc8d5 || report.cpu[1].R[3]!=0xc8aa)
            dev_fail("authored EXMEM local/shared writes");
    }else if(!strncmp(mode,"post-",5)){
        unsigned c=!strcmp(mode,"post-arm9")?0u:1u;
        if(report.instructions!=6 || report.cpu[c].R[3]!=1 || report.cpu[c].R[5]!=(c?1u:3u) ||
           report.cpu[c].R[6]!=1)dev_fail("authored post boot flags");
    }else if(!strncmp(mode,"cpuset-",7)){
        unsigned c=strstr(mode,"-7")?1u:0u;uint32_t destination=strstr(mode,"overlap")?0x02050004:0x02060000;
        if(report.instructions!=2 || report.thumb_instructions!=2 || report.cpu[c].cpsr!=0xa00000ff ||
           memcmp(report.cpu[c].R,profile.cpu[c].R,13*sizeof(uint32_t)))dev_fail("authored CpuSet caller state");
        if(!strstr(mode,"zero")){
            uint32_t last=strstr(mode,"half")?0:strstr(mode,"fill") || strstr(mode,"overlap")?0x11223344:0xdeadbeef;
            if(dev_boot_peek_ram(c,destination,4)!=0x11223344 || dev_boot_peek_ram(c,destination+12,4)!=last)
                dev_fail("authored CpuSet copy/fill/overlap");
        }
    }else if(!strncmp(mode,"timer-",6)){
        unsigned c=!strcmp(mode,"timer-arm7")?1u:0u;
        if(report.instructions!=8 || report.cpu[c].R[3]<=0x100 || report.cpu[c].R[3]>=0x200 ||
           report.cpu[c].R[5]<report.cpu[c].R[3] || report.cpu[c].R[5]!=report.cpu[c].R[6])dev_fail("authored native timer progress/freeze");
    }else if(!strcmp(mode,"dma-low")){
        if(report.instructions!=9 || report.dma_units[0]!=1 || report.dma_units[1] || report.cpu[0].R[3]!=0x140 ||
           report.cpu[0].R[5]!=0xaabbccdd || report.cpu[0].R[9]!=0xaabbccdd ||
           dev_boot_peek_ram(0,0x02050000,4)!=0x11223344)dev_fail("authored low-bus DMA completion");
    }else if(!strcmp(mode,"dma-hblank")){
        if(report.dma_units[0]!=1 || report.dma_units[1] || (report.cpu[0].R[8]&0x80000000u) ||
           !(report.cpu[0].R[0]&0x100) || report.cpu[0].R[10]!=0x11223344 ||
           dev_boot_peek_ram(0,0x02060004,4)!=0)dev_fail("authored HBlank DMA bus transfer");
    }else if(!strncmp(mode,"dma-",4)){
        uint32_t first=!strcmp(mode,"dma-fill")?0xaabbccdd:0x11223344;
        uint32_t last=!strcmp(mode,"dma-half")?0:!strcmp(mode,"dma-fill")?0xaabbccdd:0xdeadbeef;
        unsigned instructions=!strcmp(mode,"dma-tcm")?10:!strcmp(mode,"dma-fill")?8:7;
        if(report.instructions!=instructions || report.dma_units[0]!=4 || report.dma_units[1] || report.cpu[0].R[5]!=first ||
           report.cpu[0].R[3]!=(!strcmp(mode,"dma-half")?0u:!strcmp(mode,"dma-fill")?0x500u:0x400u) ||
           dev_boot_peek_ram(0,0x02060000,4)!=first || dev_boot_peek_ram(0,0x0206000c,4)!=last ||
           (!strcmp(mode,"dma-tcm") && report.cpu[0].R[9]!=0xaabbccdd))dev_fail("authored DMA transfer result");
    }else if(!strcmp(mode,"wait-peer")){
        if(report.instructions!=31 || report.cpu[1].R[2]!=31 || report.thumb_instructions!=7)dev_fail("authored delayed CPU peer progress");
    }else if(!strcmp(mode,"wait-by-loop") || !strcmp(mode,"wait-zero") || !strcmp(mode,"wait-arm9") || !strcmp(mode,"wait-zero9")){
        unsigned c=!strcmp(mode,"wait-arm9") || !strcmp(mode,"wait-zero9")?0u:1u;
        unsigned zero=!strcmp(mode,"wait-zero") || !strcmp(mode,"wait-zero9");
        if(report.instructions!=2 || report.thumb_instructions!=2 || report.cpu[c].R[0]!=(zero?0xffffffffu:0u) || report.cpu[c].cpsr!=0xa00000ff ||
           dev_video_read(0,0x04000006,2)!=(zero?0u:c?1u:3u))dev_fail("authored WaitByLoop result/clock");
    }else if(!strcmp(mode,"wram-thumb-copy")){
        if(report.instructions!=10 || report.thumb_instructions!=7 || report.cpu[1].R[2]!=0x56 || report.cpu[1].R[3]!=0x34)dev_fail("authored copied Thumb BL result");
    }else if(!strcmp(mode,"wram-copy")){
        if(report.instructions!=6 || report.cpu[1].R[9]!=0x66 || dev_boot_peek_ram(1,0x037f8000,4)!=0xe3a09066)dev_fail("authored copied WRAM result");
    }else if(!strncmp(mode,"clz-",4)){
        static const uint32_t expected[]={32,31,0,8,0};
        if(report.instructions!=1 || report.cpu[0].R[3]!=expected[mode[4]-'0'] || report.cpu[0].cpsr!=0xa00000df)dev_fail("authored CLZ result/flags");
    }else if(!strncmp(mode,"multiply-",9)){
        int cpu=strstr(mode,"7")?1:0;int thumb=strstr(mode,"thumb")!=NULL;
        if(report.instructions!=1 || report.cpu[cpu].R[3]!=(thumb?14u:63u) ||
           ((report.cpu[cpu].cpsr>>29)&1u)!=(cpu && thumb?0u:1u))dev_fail("authored multiply result/flags");
    }else if(!strncmp(mode,"wram-",5)){
        unsigned owner=(unsigned)(mode[5]-'0');
        const uint32_t arm9[]={0x04030201,0x08070605,0x04030201,0};
        const uint32_t arm7[]={0x0c0b0a09,0x04030201,0x08070605,0x04030201};
        if(report.instructions!=1 || (owner!=3 && dev_boot_peek_ram(0,0x03ff8000,4)!=arm9[owner]) ||
           dev_boot_peek_ram(1,0x037f0000,4)!=arm7[owner] || dev_boot_peek_ram(1,0x03ff0000,4)!=0x0c0b0a09)dev_fail("authored WRAM ownership result");
    }else if(!strcmp(mode,"main-mirror")){
        if(report.instructions!=47 || dev_boot_peek_ram(0,0x02300000,4)!=31 || dev_boot_peek_ram(1,0x02f00004,4)!=42)dev_fail("authored main RAM mirror result");
    }else if(!strcmp(mode,"palette-native") || !strcmp(mode,"oam-native")){
        uint32_t base=!strcmp(mode,"oam-native")?0x07000000:0x05000000;
        if(report.instructions!=47 || dev_video_read(0,base,4)!=31 || dev_video_read(0,base+4,4)!=0)dev_fail("authored native palette result");
    }else if(!strcmp(mode,"tcm-copy")){
        if(report.instructions!=9 || report.cpu[0].R[8]!=0x42078 || report.cpu[0].R[9]!=0x66 || dev_boot_peek_ram(0,BASE+168,4)!=0xee118f10)dev_fail("authored native TCM copy result");
    }else if(!strcmp(mode,"banked")){
        if(report.instructions!=1 || report.cpu[0].cpsr!=0xd3 || report.cpu[0].R[13]!=0 || report.cpu[0].banked_sp[0]!=0x02030000)dev_fail("authored banked result");
    }else if(!strcmp(mode,"cp15")){
        if(report.instructions!=1 || report.cpu[0].R[1]!=0x2078)dev_fail("authored CP15 result");
    }else if(!strcmp(mode,"code-write")){
        if(report.instructions!=8 || dev_boot_peek_ram(0,BASE+320,4)!=7)dev_fail("authored code initialization");
    }else if(!strcmp(mode,"status")){
        if(report.instructions!=1 || report.cpu[0].cpsr!=0xdf)dev_fail("authored status result");
    }else if(second){
        if(dev_boot_peek_ram(0,0x03000020,4)!=7 || dev_boot_peek_ram(1,0x03000024,4)!=9 ||
           dev_boot_peek_ram(0,!strcmp(mode,"image-data")?BASE+200:!strcmp(mode,"overlap")?BASE+352:0x02004000,4)!=7 || dev_boot_peek_ram(1,0x03800020,4)!=9)dev_fail("second authored layout result");
    }else{
        if(dev_boot_peek_ram(0,0x02020000,4)!=31 || dev_boot_peek_ram(1,0x02020004,4)!=42 || report.cpu[0].R[9]!=1 || report.thumb_instructions!=4)dev_fail("authored result");
        dev_video_capture(output);
    }
    if(memory_trace_requested && (!strcmp(mode,"dma-copy") || !strcmp(mode,"dma-half")))dev_fail("authored trace end");
    printf("DEV_BOOT_PASS profile=%s native_instructions=%llu thumb=%llu cpu0=%llu cpu1=%llu calls=%llu mmio_writes=%llu\n",profile.name,report.instructions,report.thumb_instructions,report.cpu_instructions[0],report.cpu_instructions[1],report.calls,report.mmio_writes);
    dev_boot_shutdown();dev_save_destroy(authored_save);return 0;
}
