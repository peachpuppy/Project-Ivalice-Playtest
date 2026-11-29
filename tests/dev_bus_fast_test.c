/* Authored test for the exact RAM fast path (runtime/dev_bus_fast.inc); no game data.
 *
 * Two copies of a small machine run the same random sequence of loads, stores,
 * CP15 TCM changes, WRAMCNT changes, CPU switches and DMA-bus accesses:
 *   A: read_bus/write_bus with IVALICE_DEV_BUS_FAST=1 behaviour (bus_fast_mode 1),
 *   B: the same production functions with the fast path off (the full path).
 * The lookup functions, wrappers and the memory part of read_bus_core/write_bus_core
 * are the production source (tests/extract_dev_bus_fast.py). After every access
 * both machines must agree on: value or failure reason, last_bus_*, slice_writes and
 * the gen_note_write calls (same buffer and offset); every 2048 accesses and at the
 * end all memory and TCM bytes must be equal.
 * Then: "check" mode must agree as well, and must stop on a corrupted page entry; a
 * run that forgets the flush on a mapping change must be caught by this test.
 * Slow frames (2026-11-26): machine A also uses, at random, the flat paths of
 * bus_*_slow (bus_fast_store / bus_fast_load_at, then write_bus / read_bus when they
 * decline), and the device-page shortcut of read_bus_core / write_bus_core; the
 * profiles map RAM and TCM inside 0x04000000..0x07ffffff so that device-range pages
 * with mapped bytes exist. Check mode must stop on a device page entry that claims
 * no byte is mapped where one is. */
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include "dev_cp15.h"
#include "dev_wram.h"

enum {DEV_R=1,DEV_W=2,DEV_X=4};
typedef struct DevRamRegion {uint32_t base,size,cpu_mask,permissions;} DevRamRegion;
typedef struct TestProfile {const DevRamRegion* ram;size_t ram_count;unsigned ds_wram,main_ram_mirrors,memory_trace;} TestProfile;
static TestProfile fixture,*profile=&fixture;
static DevRamRegion regions[16];
static uint8_t* memory[16];
static DevCp15* cp15_now;
#define cp15 (*cp15_now)
static unsigned active,dma_bus,wram_control,slice_live;
static unsigned last_bus_width,last_bus_write;
static uint32_t last_bus_address,last_bus_value;
static unsigned long long slice_writes;

/* gen_note_write log: what the runtime's write generations / code watch would see. */
typedef struct GenCall {unsigned calls;const uint8_t* first;const uint8_t* last;} GenCall;
static GenCall gen_seen;
static void gen_note_write(const uint8_t* first,const uint8_t* last){++gen_seen.calls;gen_seen.first=first;gen_seen.last=last;}
/* Trace hooks: no memory trace in these profiles (the runtime then skips them). */
static unsigned long long trace_calls;
static unsigned long long trace_bus_start(uint32_t a,unsigned n,unsigned writing,uint32_t value){(void)a;(void)n;(void)writing;(void)value;++trace_calls;return ULLONG_MAX;}
static unsigned long long trace_word_bus(unsigned long long serial){(void)serial;return ULLONG_MAX;}
static void trace_bus_finish(unsigned long long serial,uint32_t value){(void)serial;(void)value;}
static void trace_word_finish(unsigned long long serial){(void)serial;}

static jmp_buf escape;
static const char* failure;
#if defined(_MSC_VER)
#define TEST_NORETURN __declspec(noreturn)
#else
#define TEST_NORETURN _Noreturn
#endif
static TEST_NORETURN void dev_fail(const char* reason){failure=reason;longjmp(escape,1);}
static void require(int ok,const char* reason){if(!ok)dev_fail(reason);}

/* The runtime's diagnostic access watches (IVALICE_DEV_READ_WATCH / _WRITE_WATCH) stay off here. */
typedef struct AccessWatch {uint32_t lo,hi;} AccessWatch;
static AccessWatch read_watch,write_watch;
static void access_watch_hit(AccessWatch* w){(void)w;}
#include "dev_bus_fast_extract.inc"

static uint32_t random_state=0x2545f491u;
static uint32_t next_random(void){random_state^=random_state<<13;random_state^=random_state>>17;random_state^=random_state<<5;return random_state;}
static unsigned long long failures,cases,faults,fast_served,flat_used;

typedef struct Machine {
    uint8_t* mem[16];DevCp15 cp;
    unsigned last_width,last_write;uint32_t last_address,last_value;unsigned long long slice_writes;
} Machine;
static Machine A,B;
static void enter(Machine* m){
    for(size_t i=0;i<16;++i)memory[i]=m->mem[i];
    cp15_now=&m->cp;last_bus_width=m->last_width;last_bus_write=m->last_write;last_bus_address=m->last_address;
    last_bus_value=m->last_value;slice_writes=m->slice_writes;
}
static void leave(Machine* m){
    m->last_width=last_bus_width;m->last_write=last_bus_write;m->last_address=last_bus_address;m->last_value=last_bus_value;
    m->slice_writes=slice_writes;
}
/* Where a host pointer lies in machine m: buffer number and offset. */
typedef struct Place {int buffer;size_t offset;} Place;
static Place place(const Machine* m,const uint8_t* p){
    Place out={-1,0};if(!p)return out;
    const uintptr_t q=(uintptr_t)p;
    for(size_t i=0;i<fixture.ram_count;++i){const uintptr_t s=(uintptr_t)m->mem[i];
        if(q>=s && q-s<regions[i].size){out.buffer=(int)i;out.offset=(size_t)(q-s);return out;}}
    if(q>=(uintptr_t)m->cp.itcm && q-(uintptr_t)m->cp.itcm<sizeof(m->cp.itcm)){out.buffer=100;out.offset=(size_t)(q-(uintptr_t)m->cp.itcm);return out;}
    if(q>=(uintptr_t)m->cp.dtcm && q-(uintptr_t)m->cp.dtcm<sizeof(m->cp.dtcm)){out.buffer=101;out.offset=(size_t)(q-(uintptr_t)m->cp.dtcm);return out;}
    out.buffer=-2;return out;
}
typedef struct Outcome {uint32_t value;const char* failure;GenCall gen;Place first,last;} Outcome;
static Outcome access_on(Machine* m,unsigned mode,unsigned writing,uint32_t a,uint32_t v,unsigned n){
    Outcome out;memset(&out,0,sizeof(out));
    const unsigned saved_mode=bus_fast_mode; /* the run's mode (flushes depend on it), as in the runtime */
    enter(m);bus_fast_mode=mode;failure=NULL;memset(&gen_seen,0,sizeof(gen_seen));
    volatile uint32_t value=0;
    /* bus_*_slow's flat path (only machine A runs fast-path modes; B is the full path). */
    const unsigned flat=mode==1 && (next_random()&1u);flat_used+=flat;
    if(!setjmp(escape)){
        if(flat){
            if(writing){if(!bus_fast_store(a,v,n))write_bus(a,v,n);}
            else{uint32_t got=0;if(bus_fast_load_at(a,n,&got))value=got;else value=read_bus(a,n);}
        }else if(writing)write_bus(a,v,n);else value=read_bus(a,n);
    }
    out.value=value;out.failure=failure;out.gen=gen_seen;out.first=place(m,gen_seen.first);out.last=place(m,gen_seen.last);
    leave(m);bus_fast_mode=saved_mode;return out;
}
static int same_failure(const char* x,const char* y){return x==y || (x && y && !strcmp(x,y));}
static int compare_access(unsigned mode,unsigned writing,uint32_t a,uint32_t v,unsigned n){
    const unsigned long long served=bus_fast_reads+bus_fast_writes;
    const Outcome fast=access_on(&A,mode,writing,a,v,n),full=access_on(&B,0,writing,a,v,n);
    ++cases;faults+=full.failure!=NULL;fast_served+=bus_fast_reads+bus_fast_writes-served;
    const int ok=fast.value==full.value && same_failure(fast.failure,full.failure) && fast.gen.calls==full.gen.calls &&
        fast.first.buffer==full.first.buffer && fast.first.offset==full.first.offset &&
        fast.last.buffer==full.last.buffer && fast.last.offset==full.last.offset &&
        A.last_width==B.last_width && A.last_write==B.last_write && A.last_address==B.last_address &&
        A.last_value==B.last_value && A.slice_writes==B.slice_writes;
    if(!ok){
        fprintf(stderr,"  differs: %s a=%08x n=%u cpu=%u dma=%u wram=%u fast=%08x/%s full=%08x/%s\n",writing?"write":"read",a,n,active,dma_bus,wram_control,
            fast.value,fast.failure?fast.failure:"-",full.value,full.failure?full.failure:"-");
        fprintf(stderr,"    gen %u %d+%zu..%d+%zu / %u %d+%zu..%d+%zu last %08x,%u,%u,%08x / %08x,%u,%u,%08x slice %llu / %llu\n",
            fast.gen.calls,fast.first.buffer,fast.first.offset,fast.last.buffer,fast.last.offset,full.gen.calls,full.first.buffer,full.first.offset,
            full.last.buffer,full.last.offset,A.last_address,A.last_width,A.last_write,A.last_value,B.last_address,B.last_width,B.last_write,B.last_value,
            A.slice_writes,B.slice_writes);
    }
    return ok;
}
static int compare_memory(void){
    for(size_t i=0;i<fixture.ram_count;++i)if(memcmp(A.mem[i],B.mem[i],regions[i].size))return 0;
    return !memcmp(A.cp.itcm,B.cp.itcm,sizeof(A.cp.itcm)) && !memcmp(A.cp.dtcm,B.cp.dtcm,sizeof(A.cp.dtcm));
}
static void clear_regions(void){
    for(size_t i=0;i<fixture.ram_count;++i){free(A.mem[i]);free(B.mem[i]);A.mem[i]=B.mem[i]=NULL;}
    memset(&fixture,0,sizeof(fixture));fixture.ram=regions;
}
static void region(uint32_t a,uint32_t n,unsigned cpus,unsigned perms){
    const size_t i=fixture.ram_count++;
    if(i>=16){fprintf(stderr,"too many regions\n");exit(2);}
    regions[i]=(DevRamRegion){a,n,cpus,perms};
    A.mem[i]=(uint8_t*)malloc(n);B.mem[i]=(uint8_t*)malloc(n);
    if(!A.mem[i] || !B.mem[i]){fprintf(stderr,"allocation\n");exit(2);}
    for(uint32_t k=0;k<n;++k)A.mem[i][k]=(uint8_t)next_random();
    memcpy(B.mem[i],A.mem[i],n);
}
static void reset_tcm(void){
    dev_cp15_reset(&A.cp);
    for(size_t i=0;i<sizeof(A.cp.itcm);++i)A.cp.itcm[i]=(uint8_t)next_random();
    for(size_t i=0;i<sizeof(A.cp.dtcm);++i)A.cp.dtcm[i]=(uint8_t)next_random();
    B.cp=A.cp;
}
static const uint32_t dtcms[]={0x027c000au,0x027e000au,0x02000006u,0x02001006u,0x0000000eu,0x0001000au,0x0300000au,0x037f800au,0x0b00000au,
                               0x0600000au,0x04000006u,0x07ffc00au};
static const uint32_t itcms[]={0x6,0xc,0x12,0x20,0x2e};
static unsigned skip_flush; /* mutation: forget the flush on a mapping change */
/* Same condition as runtime_coproc_write: flush when control or a TCM region changes. */
static void configure(unsigned enables,unsigned loads,uint32_t dtcm,uint32_t itcm){
    const uint32_t control=0x2078u | ((enables&1u)<<16) | ((enables&2u)<<17) | ((loads&1u)<<17) | ((loads&2u)<<18);
    const uint32_t before[3]={A.cp.control,A.cp.region[0],A.cp.region[1]};
    for(unsigned k=0;k<2;++k){DevCp15* c=k?&B.cp:&A.cp;
        if(dev_cp15_write(c,0,15,0,9,1,0,dtcm)!=DEV_CP15_OK || dev_cp15_write(c,0,15,0,9,1,1,itcm)!=DEV_CP15_OK ||
           dev_cp15_write(c,0,15,0,1,0,0,control)!=DEV_CP15_OK){fprintf(stderr,"cp15 setup\n");exit(2);}}
    if((before[0]!=A.cp.control || before[1]!=A.cp.region[0] || before[2]!=A.cp.region[1]) && !skip_flush)bus_fast_flush();
}
/* Same condition as the WRAMCNT write in write_bus_core. */
static void set_wram(unsigned value){if(wram_control!=value && !skip_flush)bus_fast_flush();wram_control=value;}
static const uint32_t* bases;static size_t base_count;
static uint32_t pick_address(void){
    const uint32_t r=next_random();
    const uint32_t base=bases[r%base_count];
    switch((r>>8)&7u){
    case 0:case 1:case 2:return base+((next_random()&31u)-16u);
    case 3:return base+(next_random()&0xffffu);
    case 4:return base+0x1000u*(next_random()&15u)-(next_random()&7u);   /* page edges */
    case 5:return base+(next_random()&0x3fffffu);
    case 6:return next_random();
    default:return base+(next_random()&0xfffu);
    }
}
/* Random sequence; returns the number of operations until the first difference (0 none). */
static unsigned long long run_sequence(unsigned mode,unsigned long long operations,unsigned allow_remap){
    for(unsigned long long op=1;op<=operations;++op){
        const uint32_t r=next_random()%256u;
        if(allow_remap && r==0)configure(next_random()&3u,next_random()&3u,dtcms[next_random()%(sizeof(dtcms)/sizeof(*dtcms))],itcms[next_random()%(sizeof(itcms)/sizeof(*itcms))]);
        else if(allow_remap && r==1)set_wram(next_random()&3u);
        else if(r<12)active=next_random()&1u;
        else if(r<16)dma_bus=!dma_bus && (next_random()&1u);
        else if(r<20)slice_live=next_random()&1u;
        else{
            static const unsigned widths[3]={1,2,4};
            const unsigned n=widths[next_random()%3u],writing=next_random()&1u;
            if(!compare_access(mode,writing,pick_address(),next_random(),n))return op;
        }
        if(!(op%2048u) && !compare_memory()){fprintf(stderr,"  memory differs after %llu operations\n",op);return op;}
    }
    return compare_memory()?0:operations;
}
static void ds_layout(void){
    clear_regions();fixture.ds_wram=fixture.main_ram_mirrors=1;
    region(0x02000000,0x400000,3,DEV_R|DEV_W|DEV_X);
    region(0x03000000,0x8000,3,DEV_R|DEV_W|DEV_X);
    region(0x03800000,0x10000,2,DEV_R|DEV_W|DEV_X);
    region(0xffff0020,156,1,DEV_R);
    /* Device-range RAM (not the DS's; exercises device pages with mapped bytes). */
    region(0x06800000,0x2000,1,DEV_R|DEV_W);region(0x05000400,16,3,DEV_W);region(0x07000ffe,4,2,DEV_R);
}
static void fail(const char* what){fprintf(stderr,"FAIL %s\n",what);++failures;}
int main(void){
    {   unsigned mode=9;
        if(!bus_fast_parse(NULL,&mode) || mode || !bus_fast_parse("",&mode) || mode || !bus_fast_parse("0",&mode) || mode ||
           !bus_fast_parse("off",&mode) || mode || !bus_fast_parse("1",&mode) || mode!=1 || !bus_fast_parse("check",&mode) || mode!=2 ||
           bus_fast_parse("2",&mode) || bus_fast_parse("on",&mode))fail("switch parsing");
    }
    static const uint32_t ds_bases[]={0x00000000u,0x00001000u,0x00008000u,0x00040000u,0x01ffe000u,0x02000000u,0x02000ff0u,0x023ff000u,
        0x02400000u,0x027c0000u,0x027c4000u,0x027e0000u,0x027e4000u,0x027ff000u,0x02800000u,0x02fff000u,0x03000000u,0x03003ff0u,0x03004000u,
        0x03007ff0u,0x03008000u,0x037f8000u,0x037ffff0u,0x03800000u,0x0380fff0u,0x03810000u,0x03fff000u,0x04000000u,0x04000240u,0x0b000000u,0xffff0020u,
        0x04001000u,0x05000000u,0x05000400u,0x06000000u,0x06003ff0u,0x06800000u,0x06801ff0u,0x07000ff0u,0x07fff000u,0x08000000u};
    /* 1. DS layout: mirrors, WRAMCNT, TCM moves and load modes, both CPUs, DMA bus. */
    reset_tcm();ds_layout();bases=ds_bases;base_count=sizeof(ds_bases)/sizeof(*ds_bases);
    bus_fast_mode=1;bus_fast_flush();active=0;dma_bus=0;wram_control=3;slice_live=1;
    configure(3,0,0x027e000au,0x20);
    if(run_sequence(1,1500000,1))fail("DS layout, fast path");
    const unsigned long long ds_reads=bus_fast_reads,ds_writes=bus_fast_writes;
    if(ds_reads<100000 || ds_writes<100000)fail("DS layout: fast path rarely served");
    if(!bus_fast_slow_pages)fail("DS layout: no slow pages seen");
    if(bus_device_skips<10000 || bus_device_mapped_pages<4)fail("DS layout: device pages rarely skipped or never mapped");
    if(flat_used<100000)fail("DS layout: flat paths rarely used");
    printf("DS layout: cases=%llu faults=%llu served=%llu reads=%llu writes=%llu fills=%llu slow_pages=%llu flushes=%llu flat=%llu device_skips=%llu device_mapped_pages=%llu\n",
        cases,faults,fast_served,bus_fast_reads,bus_fast_writes,bus_fast_fills,bus_fast_slow_pages,bus_fast_flushes,flat_used,bus_device_skips,bus_device_mapped_pages);
    /* 2. Odd profile: sub-page regions, gaps, per-CPU and per-permission backing. */
    static const uint32_t odd_bases[]={0x100000u,0x100001u,0x101000u,0x102000u,0x103000u,0x104000u,0x105000u,0x106800u,0x107000u,0x108000u,0x04000240u};
    reset_tcm();clear_regions();
    region(0x100001,3,3,DEV_R);region(0x100004,9,3,DEV_R|DEV_X);
    region(0x101000,7,1,DEV_W);region(0x101000,7,2,DEV_R);
    region(0x102002,1,3,DEV_R);region(0x102004,2,3,DEV_R);
    region(0x103000,4096,3,DEV_R|DEV_W);region(0x104000,4,3,DEV_R);
    region(0x105000,0x1000,1,DEV_W);region(0x105000,0x1000,2,DEV_R|DEV_W);
    region(0x106800,0x1800,3,DEV_R|DEV_W);region(0x04000240,8,3,DEV_R);
    bases=odd_bases;base_count=sizeof(odd_bases)/sizeof(*odd_bases);
    bus_fast_flush();configure(0,0,0x027c000au,0xc);
    const unsigned long long odd_cases=cases,odd_served=fast_served;
    if(run_sequence(1,400000,0))fail("odd profile, fast path");
    if(fast_served-odd_served<10000)fail("odd profile: fast path rarely served");
    printf("odd profile: cases=%llu served=%llu\n",cases-odd_cases,fast_served-odd_served);
    /* 3. check mode agrees with the full path and serves through it. */
    reset_tcm();ds_layout();bases=ds_bases;base_count=sizeof(ds_bases)/sizeof(*ds_bases);
    bus_fast_mode=2;bus_fast_flush();active=0;dma_bus=0;wram_control=3;configure(3,0,0x027e000au,0x20);
    const unsigned long long checks_before=bus_fast_checks;
    if(run_sequence(2,300000,1))fail("check mode");
    if(bus_fast_checks-checks_before<50000)fail("check mode rarely checked");
    printf("check mode: checks=%llu\n",bus_fast_checks-checks_before);
    /* 4. check mode stops on a wrong page entry (simulated stale table). */
    bus_fast_flush();active=0;dma_bus=0;
    {   Outcome o=access_on(&A,2,0,0x02123454u,0,4);
        if(o.failure)fail("check mode setup read");
        uint8_t* page=bus_fast_table[0][0][0x02123454u>>12];
        if(!page || page==BUS_FAST_SLOW)fail("check mode setup page");
        else{
            bus_fast_table[0][0][0x02123454u>>12]=page+0x1000u;
            o=access_on(&A,2,0,0x02123454u,0,4);
            if(!o.failure || strcmp(o.failure,"bus fast path: read page differs"))fail("check mode missed a wrong read page");
            bus_fast_table[0][1][0x02123454u>>12]=page+0x1000u;
            o=access_on(&A,2,1,0x02123454u,7,4);
            if(!o.failure || strcmp(o.failure,"bus fast path: write page differs"))fail("check mode missed a wrong write page");
            printf("check mode: wrong page entries stopped the run\n");
        }
        /* A device page entry that claims "no byte mapped" for a page with a mapped byte. */
        bus_fast_flush();
        o=access_on(&A,2,1,0x06800010u,5,4);
        if(o.failure)fail("check mode setup device-range RAM write");
        if(bus_device_table[0][1][(0x06800010u>>12)-BUS_DEVICE_FIRST]!=2u)fail("device-range RAM page not marked mapped");
        bus_device_table[0][1][(0x06800010u>>12)-BUS_DEVICE_FIRST]=1u;
        o=access_on(&A,2,1,0x06800010u,6,4);
        if(!o.failure || strcmp(o.failure,"bus fast path: device page has a mapped byte"))fail("check mode missed a wrong device page");
        else printf("check mode: a wrong device page entry stopped the run\n");
        /* The same wrong entry in mode 1 must be visible as a difference (sanity of the test). */
        bus_fast_mode=1;
        if(compare_access(1,1,0x06800010u,7,4))fail("a wrong device page entry was not detected by the comparison");
        bus_fast_mode=2;bus_fast_flush();
        /* That difference was deliberate: start the next part from equal machines. */
        A.last_width=B.last_width;A.last_write=B.last_write;A.last_address=B.last_address;A.last_value=B.last_value;
        A.slice_writes=B.slice_writes;
    }
    /* 5. Mutation: forgetting the flush on mapping changes must be caught here. */
    reset_tcm();ds_layout();bases=ds_bases;base_count=sizeof(ds_bases)/sizeof(*ds_bases);
    bus_fast_mode=1;bus_fast_flush();active=0;dma_bus=0;wram_control=3;configure(3,0,0x027e000au,0x20);
    skip_flush=1;
    const unsigned long long caught=run_sequence(1,1500000,1);
    skip_flush=0;
    if(!caught)fail("mutation (no flush on remap) not detected");
    else printf("mutation without flush: detected after %llu operations (expected)\n",caught);
    clear_regions();
    bus_fast_report();
    if(trace_calls==0)fail("full path never ran");
    printf("%s cases=%llu failures=%llu\n",failures?"FAIL":"PASS",cases,failures);
    return failures?1:0;
}
