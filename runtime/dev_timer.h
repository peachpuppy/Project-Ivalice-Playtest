#ifndef IVALICE_DEV_TIMER_H
#define IVALICE_DEV_TIMER_H
#include <stdint.h>
typedef struct DevTimerChannel {uint16_t reload,counter,control;unsigned fraction;} DevTimerChannel;
typedef struct DevTimer {DevTimerChannel channel[2][4];uint64_t last[2];} DevTimer;
void dev_timer_reset(DevTimer*);
int dev_timer_address(uint32_t);
int dev_timer_read(const DevTimer*,unsigned,uint32_t,unsigned,uint32_t*);
int dev_timer_write(DevTimer*,unsigned,uint32_t,unsigned,uint32_t);
/* Absolute 33MHz system ticks, per CPU; reject a backwards clock. */
int dev_timer_advance(DevTimer*,unsigned,uint64_t,uint32_t*);
#endif
