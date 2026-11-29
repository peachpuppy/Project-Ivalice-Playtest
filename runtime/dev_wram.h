#ifndef IVALICE_DEV_WRAM_H
#define IVALICE_DEV_WRAM_H
#include <stdint.h>
#include <stddef.h>
/* Resolve a CPU address into a named physical descriptor region. Returns0
 * when ARM9 owns no WRAM, or on invalid/cross-mirror bulk requests. */
int dev_wram_address(unsigned cpu,unsigned control,uint32_t address,size_t size,uint32_t* physical);
#endif
