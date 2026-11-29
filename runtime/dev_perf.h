#ifndef IVALICE_DEV_PERF_H
#define IVALICE_DEV_PERF_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum {DEV_PERF_2D,DEV_PERF_3D,DEV_PERF_WINDOW,DEV_PERF_PAINT,DEV_PERF_SLEEP,DEV_PERF_COUNT};
enum {DEV_CPU_DEVICE,DEV_CPU_SELECT,DEV_CPU_BYTES,DEV_CPU_NATIVE_FN,DEV_CPU_PHASE_COUNT};
enum {DEV_CPU_PATH_NATIVE,DEV_CPU_PATH_DMA,DEV_CPU_PATH_HALT,DEV_CPU_PATH_GX,DEV_CPU_PATH_IRQ_ENTER,DEV_CPU_PATH_IRQ_RETURN,DEV_CPU_PATH_STOP,DEV_CPU_PATH_COUNT};
enum {DEV_DEVICE_TIMER,DEV_DEVICE_MATH_SPI,DEV_DEVICE_RASTER_RTC_WIFI,DEV_DEVICE_VIDEO_AUDIO,
      DEV_DEVICE_CARD,DEV_DEVICE_GEOMETRY_IRQ,DEV_DEVICE_COUNT};
extern unsigned dev_perf_cpu_enabled,dev_perf_cpu_active,dev_perf_cpu_device_enabled;
extern unsigned dev_perf_native_enabled;
/* Close the current device section and start the next one in scheduler order. */
void dev_perf_cpu_device_next(unsigned section);
void dev_perf_cpu_begin(unsigned cpu);
void dev_perf_cpu_phase_begin(unsigned phase);
void dev_perf_cpu_phase_end(unsigned phase);
void dev_perf_cpu_end(unsigned path);
/* Prepare once after reset with validated bank sizes. Record retired native entries. */
void dev_perf_native_prepare(unsigned cpu0_rows,unsigned cpu1_rows);
void dev_perf_native_entry(unsigned cpu,unsigned row,uint32_t pc,unsigned thumb);
/* Opt-in host diagnostics for the single-threaded development adapter.
 * Disabled calls read no host clock. Never changes guest clocks or pixels. */
void dev_perf_reset(void);
uint64_t dev_perf_clock(void);
void dev_perf_add(unsigned,uint64_t);
void dev_perf_pacing(uint64_t actual_ns,uint64_t requested_ns);
void dev_perf_painted(uint64_t frame);
void dev_perf_frame(uint64_t frame);
void dev_perf_stop(void);
#ifdef __cplusplus
}
#endif
#endif
