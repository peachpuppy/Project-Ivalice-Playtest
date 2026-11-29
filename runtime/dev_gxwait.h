#ifndef IVALICE_DEV_GXWAIT_H
#define IVALICE_DEV_GXWAIT_H
/* Geometry busy-read classes for the IVALICE_DEV_NATIVE_GXWAIT census (see
 * docs/DEV_LOG_NATIVE_GX_SPI_20261123.md). Original code, no third-party
 * source. GXSTAT bit 27 ("geometry engine busy") stays set while
 *   FLUSH    a SWAP_BUFFERS flush waits for VBlank (the frame swap itself),
 *   QUEUED   commands are still queued in the FIFO, pipe or stall queue,
 *   LATENCY  everything is applied and only execution latency is left,
 *   DISABLED the geometry engine is switched off.
 * The census never changes the engine; native mode never changes it either:
 * it only steps the guest's own polling loop on the exact clock
 * (dev_native_poll.h), so the engine reaches not-busy exactly as in
 * reference mode. */
enum {DEV_GXWAIT_FLUSH,DEV_GXWAIT_QUEUED,DEV_GXWAIT_LATENCY,DEV_GXWAIT_DISABLED,DEV_GXWAIT_CLASSES};
#define DEV_GXWAIT_BUSY (1u<<27)
static inline unsigned dev_gxwait_class(int geometry_enabled,int flush_pending,int commands_queued){
    return !geometry_enabled?DEV_GXWAIT_DISABLED:flush_pending?DEV_GXWAIT_FLUSH:commands_queued?DEV_GXWAIT_QUEUED:DEV_GXWAIT_LATENCY;
}
#endif
