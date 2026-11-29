#ifndef IVALICE_DEV_FRAME_PROFILE_H
#define IVALICE_DEV_FRAME_PROFILE_H
/* Opt-in per-frame host-time profile that works with region blocks on
 * (IVALICE_DEV_FRAME_PROFILE=<path prefix>, needs IVALICE_DEV_NATIVE_SLICE).
 * Design and use: docs/DEV_LOG_BLOCKS_ON_PROFILE_20261125.md.
 *
 * It only reads the host time-stamp counter and runtime counters; nothing the
 * guest can see changes. Each timed section is exclusive: a section nested inside
 * another (for example the 2D renderer inside a device advance inside a slice) is
 * subtracted from the outer one through `carved`, so the sections of a frame add up
 * to its host time.
 *
 * The state lives in dev_perf.cpp so that the video, geometry and test targets that
 * already link dev_perf also link it. When `on` is 0 a mark costs one load and a
 * branch and reads no clock. */
#include <stdint.h>
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
#include <intrin.h>
#define DEV_FPROF_TSC 1
#elif (defined(__GNUC__) || defined(__clang__)) && (defined(__x86_64__) || defined(__i386__))
#include <x86intrin.h>
#define DEV_FPROF_TSC 1
#else
#include <time.h>
#endif
#ifdef __cplusplus
extern "C" {
#endif
/* Sections. The CPU ones hold slice time net of everything nested; a slice is
 * "irq" if it starts in IRQ mode and "halt" if it starts halted and is one turn. */
enum {
    DEV_FPROF_ARM9_RUN,DEV_FPROF_ARM9_IRQ,DEV_FPROF_ARM9_HALT,
    DEV_FPROF_ARM7_RUN,DEV_FPROF_ARM7_IRQ,DEV_FPROF_ARM7_HALT,
    DEV_FPROF_DEVICE9,DEV_FPROF_DEVICE7, /* advance_devices on the slice's CPU, net of the
                                            sections below (timers, raster, card, video line loop, ...) */
    DEV_FPROF_GEOMETRY,  /* geometry engine command processing (dev_geometry_time) */
    DEV_FPROF_RENDER2D,  /* 2D scanlines and the VBlank finish */
    DEV_FPROF_RENDER3D,  /* 3D frame render at line 215 */
    DEV_FPROF_AUDIO,     /* dev_audio_time calls that cross a 1024-tick sample step */
    DEV_FPROF_GX_MMIO,   /* guest reads/writes of geometry registers, net */
    DEV_FPROF_OUTSIDE,   /* main loop between slices: replay input, RAM tools, ... */
    DEV_FPROF_COUNT
};
typedef struct DevFrameProfileState {
    unsigned on;
    uint64_t carved;                    /* ticks already charged to some section */
    uint64_t ticks[DEV_FPROF_COUNT];    /* running totals since the run started */
} DevFrameProfileState;
extern DevFrameProfileState dev_fprof;
typedef struct DevFprofMark {uint64_t t,carved;} DevFprofMark;
static inline uint64_t dev_fprof_now(void){
#ifdef DEV_FPROF_TSC
    return (uint64_t)__rdtsc();
#else
    struct timespec ts;clock_gettime(CLOCK_MONOTONIC,&ts);
    return (uint64_t)ts.tv_sec*1000000000u+(uint64_t)ts.tv_nsec;
#endif
}
static inline DevFprofMark dev_fprof_enter(void){
    DevFprofMark m;m.t=0;m.carved=0;
    if(dev_fprof.on){m.t=dev_fprof_now();m.carved=dev_fprof.carved;}
    return m;
}
/* Charges the exclusive time since `m` to `section`; returns it (0 when off). */
static inline uint64_t dev_fprof_leave(unsigned section,DevFprofMark m){
    if(!m.t)return 0;
    const uint64_t span=dev_fprof_now()-m.t,inner=dev_fprof.carved-m.carved;
    const uint64_t own=span>inner?span-inner:0;
    dev_fprof.ticks[section]+=own;dev_fprof.carved+=own;
    return own;
}
#ifdef __cplusplus
}
#endif
#endif
