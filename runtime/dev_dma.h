#ifndef IVALICE_DEV_DMA_H
#define IVALICE_DEV_DMA_H
#include <stdint.h>
typedef enum DevDmaBlank { DEV_DMA_NO_BLANK, DEV_DMA_VBLANK, DEV_DMA_HBLANK } DevDmaBlank;
typedef struct DevDmaChannel {
    uint32_t source,destination,control,current_source,current_destination,remaining;
    unsigned width,source_mode,destination_mode,running,card,geometry,burst;
    DevDmaBlank blank;
    uint32_t reload_count;
} DevDmaChannel;
typedef struct DevDma {
    DevDmaChannel channel[2][4];uint32_t fill[4];uint64_t units[2];unsigned card_ready[2];
    unsigned running_channels; /* One bit per CPU/channel, including channels waiting for a request. */
} DevDma;
typedef struct DevDmaUnit {uint32_t source,destination;unsigned channel,width;} DevDmaUnit;
typedef enum DevDmaResult {DEV_DMA_OK,DEV_DMA_ACCESS,DEV_DMA_TRIGGER,DEV_DMA_SOURCE_MODE} DevDmaResult;
void dev_dma_reset(DevDma*);
void dev_dma_card_request(DevDma*,unsigned,int);
void dev_dma_hblank(DevDma*);
void dev_dma_vblank(DevDma*);
void dev_dma_geometry_request(DevDma*,int);
int dev_dma_address(uint32_t);
DevDmaResult dev_dma_read(const DevDma*,unsigned,uint32_t,unsigned,uint32_t*);
DevDmaResult dev_dma_write(DevDma*,unsigned,uint32_t,unsigned,uint32_t);
/* Nonzero when neither end of a unit is reachable by that CPU's DMA, so the
 * hardware moves nothing. The unit still takes its time and completes. */
int dev_dma_unit_inert(unsigned cpu,const DevDmaUnit*);
/* One bus unit at a time, in channel priority order. CPU registers are untouched. */
int dev_dma_next(const DevDma*,unsigned,DevDmaUnit*);
uint32_t dev_dma_complete(DevDma*,unsigned,unsigned); /* completion IRQ mask */
#endif
