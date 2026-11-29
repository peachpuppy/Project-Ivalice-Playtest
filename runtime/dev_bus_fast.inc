/* Exact fast path for ordinary memory loads and stores (opt-in).
 *
 * IVALICE_DEV_BUS_FAST=1 | check   (unset/0/off: read_bus and write_bus unchanged)
 *
 * Included by ivalice_dev_boot.c just before read_bus; also compiled by the authored
 * test tests/dev_bus_fast_test.c together with the production lookup functions
 * (extracted by tests/extract_dev_bus_fast.py). Uses: cp15, view, locate, active,
 * dma_bus, last_bus_*, slice_live, slice_writes, gen_note_write, read_bus_core,
 * write_bus_core, require, dev_fail.
 *
 * The full path (read_bus_core / write_bus_core) finds the host bytes of every access
 * with dev_cp15_resolve (ARM9 TCM) and locate (main RAM mirrors, WRAMCNT, the
 * profile's RAM list); a store looks up each of its bytes separately. Those answers
 * depend only on: the CPU, read or write, dma_bus, the CP15 control and TCM region
 * registers, WRAMCNT and the profile's RAM list. Between two changes of the mapping
 * they are fixed, so the answer for a 4 KiB guest page can be remembered.
 *
 * A page is remembered as "host page P" only after the full path's own functions were
 * asked about EVERY byte of it (view: what per-byte reads and every store use) and,
 * for reads, about EVERY 2- and 4-byte access inside it (read_bus_core's whole-access
 * lookup), and all of them answered P + offset (or, for the whole-access lookup,
 * "none", after which read_bus_core uses the per-byte answers). Otherwise the page is
 * remembered as SLOW and its accesses keep taking the full path. So a remembered
 * page gives exactly the bytes the full path would touch.
 *
 * The fast path then does exactly what the full path does for memory and nothing
 * else: it sets last_bus_* (failure diagnostics), counts slice_writes for a store,
 * stores the bytes and calls gen_note_write(first, last) with the same host bytes
 * (write generations and the region code-write watch). Memory reads in the full path
 * have no other effect (devices, slice catch-up and the lean "ok" flag belong to the
 * device part, which a RAM page never reaches). Guest timing is untouched: memory
 * cycles are charged by the generated code, not by the bus.
 *
 * Taken only when: the switch is on, the profile has no memory trace (then the trace
 * calls around read_bus_core/write_bus_core do nothing), dma_bus is 0, the address is
 * below 0x04000000, the access does not cross a 4 KiB page, and the width is 1, 2 or 4.
 * Everything else (MMIO, VRAM/palette/OAM, DMA accesses, page-crossing accesses,
 * unmapped or partly mapped pages) takes the full path unchanged.
 *
 * The table is cleared whenever the mapping inputs change: at boot, when a CP15 write
 * changes the control or a TCM region register, and when WRAMCNT changes.
 *
 * "check" also runs the full path for every fast access (its answer is the one used)
 * and stops the run if the per-byte lookups or the value differ.
 *
 * Slow-frames additions (2026-11-26, docs/DEV_LOG_SLOW_FRAMES_20261126.md), same switch:
 * - bus_fast_store / bus_fast_load: the RAM path above as one flat function with every
 *   helper inlined, for bus_*_slow (the call every guest load or store that is not served
 *   inline ends in). They serve only a page that is already remembered as a host page and
 *   then do exactly what bus_fast_write / bus_fast_read's mode-1 branch does, in the same
 *   order; anything else returns 0 having done nothing, and the caller runs read_bus /
 *   write_bus as before. So a store is one call instead of four.
 * - Device pages: for a page in 0x04000000..0x07ffffff (I/O, palette, VRAM, OAM) the
 *   full path first asks view() about every byte of the access, and only when none is
 *   mapped turns to the devices. Whether view() maps any byte of such a page depends on
 *   the same inputs as above (CPU, read or write, dma_bus, CP15 control and TCM regions,
 *   the profile's RAM list; WRAMCNT and the main-RAM mirrors only act below 0x04000000).
 *   bus_fast_device remembers, per page, "view() maps no byte of it" (asked about all
 *   4096 bytes once), and read_bus_core / write_bus_core then skip the per-byte lookups,
 *   which would all have answered NULL. Cleared with the page table. "check" asks view()
 *   anyway and stops the run if a byte of a remembered device page is mapped. */
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "dev_bus_fast.inc assumes a little-endian host (as the guest)"
#endif
#define BUS_FAST_PAGES 0x4000u                    /* guest 0x00000000..0x03ffffff in 4 KiB pages */
#define BUS_FAST_SLOW ((uint8_t*)(uintptr_t)1u)  /* page answered by the full path only */
static unsigned bus_fast_mode;                    /* 0 off, 1 on, 2 check */
#ifndef BUS_FAST_TABLE_LINKAGE
#define BUS_FAST_TABLE_LINKAGE static /* the dev boot exports it for tight2 region code */
#endif
BUS_FAST_TABLE_LINKAGE uint8_t* bus_fast_table[2][2][BUS_FAST_PAGES]; /* [cpu][write]: NULL unknown, SLOW, host page */
static unsigned long long bus_fast_reads,bus_fast_writes,bus_fast_fills,bus_fast_slow_pages,bus_fast_flushes,bus_fast_checks;
#define BUS_DEVICE_FIRST 0x4000u                  /* first page of 0x04000000..0x07ffffff */
#define BUS_DEVICE_PAGES 0x4000u
static uint8_t bus_device_table[2][2][BUS_DEVICE_PAGES]; /* [cpu][write]: 0 unknown, 1 no byte mapped, 2 some byte mapped */
static unsigned long long bus_device_skips,bus_device_fills,bus_device_mapped_pages;
#ifndef BUS_FAST_FLAT
#if defined(_MSC_VER)
#define BUS_FAST_FLAT static __forceinline
#elif defined(__GNUC__)
#define BUS_FAST_FLAT static inline __attribute__((always_inline))
#else
#define BUS_FAST_FLAT static inline
#endif
#endif

static int bus_fast_parse(const char* text,unsigned* mode){
    *mode=0;
    if(!text || !*text || !strcmp(text,"0") || !strcmp(text,"off"))return 1;
    if(!strcmp(text,"1")){*mode=1;return 1;}
    if(!strcmp(text,"check")){*mode=2;return 1;}
    return 0;
}
/* Forget every page (mapping inputs changed). */
static void bus_fast_flush(void){
    if(!bus_fast_mode)return;
    memset(bus_fast_table,0,sizeof(bus_fast_table));memset(bus_device_table,0,sizeof(bus_device_table));++bus_fast_flushes;
}
/* 1 when view() maps no byte of [a, a+n) for this access, which then goes straight to the
 * devices; 0 when the per-byte lookups must run (switch off, DMA bus, outside the device
 * pages, page-crossing, or a page with a mapped byte). In check mode the caller still runs
 * the lookups and bus_device_checked stops the run if one answered a byte. */
static inline int bus_fast_device(unsigned writing,uint32_t a,unsigned n){
    if(!bus_fast_mode || dma_bus || a-0x04000000u>=0x04000000u || (a&0xfffu)+n>0x1000u)return 0;
    uint8_t* const entry=&bus_device_table[active][writing][(a>>12)-BUS_DEVICE_FIRST];
    if(!*entry){
        const uint32_t base=a&~0xfffu;const DevAccess access=writing?DEV_DATA_WRITE:DEV_DATA_READ;
        unsigned none=1;
        for(uint32_t i=0;none && i<0x1000u;++i)none=view(active,base+i,access)==NULL;
        *entry=none?1u:2u;++bus_device_fills;bus_device_mapped_pages+=!none;
    }
    if(*entry!=1u)return 0;
    if(bus_fast_mode==2)return 0; /* check: the lookups run; bus_device_checked compares */
    ++bus_device_skips;return 1;
}
/* Check mode: a remembered device page must have no mapped byte (mapped = lookups that answered). */
static inline void bus_device_checked(unsigned writing,uint32_t a,unsigned n,unsigned mapped){
    if(bus_fast_mode!=2 || !mapped || dma_bus || a-0x04000000u>=0x04000000u || (a&0xfffu)+n>0x1000u)return;
    if(bus_device_table[active][writing][(a>>12)-BUS_DEVICE_FIRST]==1u)dev_fail("bus fast path: device page has a mapped byte");
}
/* read_bus_core's whole-access lookup for [a, a+n) (n 2 or 4, inside one page, dma_bus 0):
 * the host bytes it reads from, or NULL when it falls back to per-byte views. */
static const uint8_t* bus_fast_whole(unsigned cpu,uint32_t a,unsigned n){
    size_t span=0;const uint8_t* data=dev_cp15_resolve(&cp15,cpu,a,DEV_DATA_READ,&span);
    if(data)return span<n?NULL:data;
    return locate(cpu,a,n,DEV_R);
}
/* Decide one page (dma_bus is 0 here, as on every fast access). */
static uint8_t* bus_fast_fill(unsigned cpu,unsigned writing,uint32_t page){
    const uint32_t base=page<<12;const DevAccess access=writing?DEV_DATA_WRITE:DEV_DATA_READ;
    uint8_t* const start=view(cpu,base,access);
    const uintptr_t first=(uintptr_t)start;
    int ok=start!=NULL && first<=UINTPTR_MAX-0x1000u;
    for(uint32_t i=1;ok && i<0x1000u;++i)ok=(uintptr_t)view(cpu,base+i,access)==first+i;
    for(uint32_t i=0;ok && !writing && i<0x1000u;++i)
        for(unsigned n=2;ok && n<=4 && i+n<=0x1000u;n+=2){
            const uint8_t* whole=bus_fast_whole(cpu,base+i,n);
            ok=!whole || (uintptr_t)whole==first+i;
        }
    uint8_t* const entry=ok?start:BUS_FAST_SLOW;
    bus_fast_table[cpu][writing][page]=entry;++bus_fast_fills;bus_fast_slow_pages+=!ok;
    return entry;
}
/* Host bytes of an access the fast path may serve, or NULL for the full path. */
static inline uint8_t* bus_fast_at(unsigned writing,uint32_t a,unsigned n){
    if(a>=0x04000000u || (a&0xfffu)+n>0x1000u || dma_bus)return NULL;
    uint8_t* page=bus_fast_table[active][writing][a>>12];
    if(!page)page=bus_fast_fill(active,writing,a>>12);
    return page==BUS_FAST_SLOW?NULL:page+(a&0xfffu);
}
static inline uint32_t bus_fast_load(const uint8_t* p,unsigned n){
    if(n==4){uint32_t v;memcpy(&v,p,4);return v;}
    if(n==2){uint16_t v;memcpy(&v,p,2);return v;}
    return *p;
}
/* Serve a read: returns 1 and the value, or 0 when the full path must run. */
static inline int bus_fast_read(uint32_t a,unsigned n,uint32_t* value){
    if(n!=1 && n!=2 && n!=4)return 0;
    const uint8_t* p=bus_fast_at(0,a,n);
    if(!p)return 0;
    if(bus_fast_mode==2){
        for(unsigned i=0;i<n;++i)if(view(active,a+i,DEV_DATA_READ)!=p+i)dev_fail("bus fast path: read page differs");
        const uint32_t fast=bus_fast_load(p,n),full=read_bus_core(a,n);
        if(fast!=full){fprintf(stderr,"  BUS_FAST cpu=%u address=%08x width=%u fast=%08x full=%08x\n",active,a,n,fast,full);
            dev_fail("bus fast path: read value differs");}
        ++bus_fast_checks;*value=full;return 1;
    }
    last_bus_address=a;last_bus_width=n;last_bus_write=0;last_bus_value=0;
    ++bus_fast_reads;*value=bus_fast_load(p,n);return 1;
}
/* Serve a store: returns 1 when done, 0 when the full path must run. */
static inline int bus_fast_write(uint32_t a,uint32_t v,unsigned n){
    if(n!=1 && n!=2 && n!=4)return 0;
    uint8_t* p=bus_fast_at(1,a,n);
    if(!p)return 0;
    if(bus_fast_mode==2){
        for(unsigned i=0;i<n;++i)if(view(active,a+i,DEV_DATA_WRITE)!=p+i)dev_fail("bus fast path: write page differs");
        write_bus_core(a,v,n);
        if(bus_fast_load(p,n)!=(n==4?v:v&((1u<<(8*n))-1u)))dev_fail("bus fast path: written bytes differ");
        ++bus_fast_checks;return 1;
    }
    last_bus_address=a;last_bus_width=n;last_bus_write=1;last_bus_value=v;
    if(slice_live)++slice_writes; /* native slice spin detector only */
    if(n==4)memcpy(p,&v,4);
    else if(n==2){const uint16_t h=(uint16_t)v;memcpy(p,&h,2);}
    else *p=(uint8_t)v;
    gen_note_write(p,p+n-1); /* write generations and code-write watch, as the full path */
    ++bus_fast_writes;return 1;
}
/* Flat store for bus_write_u*_slow (n is a constant there): bus_fast_write's mode-1 branch
 * for a page that is already remembered as a host page, with nothing called but the
 * (inlined) write note. 0, with nothing done: the caller runs write_bus, which fills an
 * unknown page and serves or takes the full path exactly as before. */
BUS_FAST_FLAT int bus_fast_store(uint32_t a,uint32_t v,unsigned n){
    if(bus_fast_mode!=1 || a>=0x04000000u || (a&0xfffu)+n>0x1000u || dma_bus)return 0;
    uint8_t* const page=bus_fast_table[active][1][a>>12];
    if((uintptr_t)page<=(uintptr_t)BUS_FAST_SLOW)return 0; /* unknown (write_bus fills it) or SLOW */
    uint8_t* const p=page+(a&0xfffu);
    last_bus_address=a;last_bus_width=n;last_bus_write=1;last_bus_value=v;
    if(slice_live)++slice_writes; /* native slice spin detector only */
    if(n==4)memcpy(p,&v,4);
    else if(n==2){const uint16_t h=(uint16_t)v;memcpy(p,&h,2);}
    else *p=(uint8_t)v;
    gen_note_write(p,p+n-1); /* write generations and code-write watch, as the full path */
    ++bus_fast_writes;return 1;
}
/* Flat load for bus_read_u*_slow: bus_fast_read's mode-1 branch for a remembered host page. */
BUS_FAST_FLAT int bus_fast_load_at(uint32_t a,unsigned n,uint32_t* value){
    if(bus_fast_mode!=1 || a>=0x04000000u || (a&0xfffu)+n>0x1000u || dma_bus)return 0;
    const uint8_t* const page=bus_fast_table[active][0][a>>12];
    if((uintptr_t)page<=(uintptr_t)BUS_FAST_SLOW)return 0;
    last_bus_address=a;last_bus_width=n;last_bus_write=0;last_bus_value=0;
    ++bus_fast_reads;*value=bus_fast_load(page+(a&0xfffu),n);return 1;
}
#ifndef BUS_FAST_INLINE_READS
#define BUS_FAST_INLINE_READS 0ull /* loads served by region code's inline copy (runtime/dev_region_lean.h) */
#endif
#ifndef BUS_FAST_INLINE_WRITES
#define BUS_FAST_INLINE_WRITES 0ull /* stores served by --tight4 region code's inline copy */
#endif
static void bus_fast_report(void){
    if(bus_fast_mode)fprintf(stderr,"DEV_BUS_FAST mode=%s reads=%llu writes=%llu checks=%llu fills=%llu slow_pages=%llu flushes=%llu\n",
        bus_fast_mode==2?"check":"1",bus_fast_reads+BUS_FAST_INLINE_READS,bus_fast_writes+BUS_FAST_INLINE_WRITES,bus_fast_checks,bus_fast_fills,bus_fast_slow_pages,bus_fast_flushes);
    if(bus_fast_mode)fprintf(stderr,"DEV_BUS_DEVICE skipped_lookups=%llu fills=%llu mapped_pages=%llu\n",bus_device_skips,bus_device_fills,bus_device_mapped_pages);
}
