#ifndef IVALICE_DEV_RASTER_H
#define IVALICE_DEV_RASTER_H
#include <stdint.h>
#define DEV_ARM9_HBLANK_TICK 1606u
typedef struct DevRaster {
    uint64_t time;
    uint16_t control[2];
    uint64_t next_irq_edge;
} DevRaster;
void dev_raster_reset(DevRaster*);
int dev_raster_address(uint32_t);
int dev_raster_read(const DevRaster*,unsigned,uint32_t,unsigned,uint32_t*);
/* VCOUNT synchronization writes are deliberately unavailable. */
int dev_raster_write(DevRaster*,unsigned,uint32_t,unsigned,uint32_t);
int dev_raster_advance(DevRaster*,uint64_t,uint32_t[2]);
#endif
