#ifndef IVALICE_DEV_ROM_H
#define IVALICE_DEV_ROM_H
#include "dev_card.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct DevRom DevRom;
/* UTF8 path; read-only, exact prepared header/length binding. If that file does not fit, the one named by
 * IVALICE_GAME_FILE is tried under the same conditions. */
DevRom* dev_rom_open(const char*,const uint8_t*,size_t,uint64_t);
int dev_rom_read(void*,uint64_t,uint8_t*,size_t);
void dev_rom_close(DevRom*);
/* 1 when the opt-in IVALICE_DEV_ROM_RAM=1 snapshot is active for this handle. */
int dev_rom_in_ram(const DevRom*);
#ifdef __cplusplus
}
#endif
#endif
