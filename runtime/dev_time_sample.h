#ifndef IVALICE_DEV_TIME_SAMPLE_H
#define IVALICE_DEV_TIME_SAMPLE_H
/* Opt-in host-time sampler that keeps region blocks on (diagnostic only).
 * IVALICE_DEV_TIME_SAMPLE=<path prefix> starts a helper thread that, about every
 * IVALICE_DEV_TIME_SAMPLE_US microseconds (default 1000, 100..100000, with +-25%
 * jitter so it cannot lock onto a periodic part of the run), suspends the thread
 * that runs the game, reads its instruction pointer and call stack (x64 unwind
 * data), and resumes it. Nothing the guest can see changes; the run thread only
 * loses the few microseconds it is suspended (reported as the overhead).
 *
 * Files: <prefix>.samples.bin (raw stacks), <prefix>.modules.txt (loaded modules),
 * <prefix>.meta.txt (interval, counts, overhead, thread and process CPU times).
 * The report tool tools/time_sample_report.py turns them into a time budget with
 * the executable's PDB. Windows x64 only; elsewhere the switch prints a notice and
 * does nothing. Use: docs/DEV_LOG_TIME_BUDGET_20261126.md.
 *
 * The implementation lives in dev_time_sample.inc, included by dev_perf.cpp. */
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Called on the thread that runs the game. `tags` are up to 2 words the sampler
 * copies (low byte) into each sample, for example the active CPU; NULL entries are
 * skipped. `frames` returns the guest frame counter (read while the thread is
 * suspended); it may be NULL. */
void dev_time_sample_setup(const unsigned* const* tags,unsigned tag_count,uint64_t (*frames)(void));
/* IVALICE_DEV_TIME_SAMPLE_THREAD=3d (default `game`): sample the 3D render thread instead;
 * that thread calls this at each frame (staged GPU3D_Soft.cpp, prepare_dev_soft3d_source.py)
 * and the first call starts sampling it. Otherwise it does nothing. */
void dev_time_sample_adopt_thread(void);
/* Stops the helper thread and writes the files. Safe to call more than once. */
void dev_time_sample_finish(void);
#ifdef __cplusplus
}
#endif
#endif
