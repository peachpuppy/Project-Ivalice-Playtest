#ifndef IVALICE_DEV_BOOT_H
#define IVALICE_DEV_BOOT_H
#include "runtime_arm.h"
#include "ivalice_ipc.h"
#include "ivalice_exmem.h"
#include "dev_card.h"
#include "dev_native_bank.h"
#include <stddef.h>
enum {DEV_R=1,DEV_W=2,DEV_X=4};
typedef struct DevRamRegion {uint32_t base,size,cpu_mask,permissions;} DevRamRegion;
typedef struct DevImageSegment {uint32_t address,cpu_mask;const uint8_t* bytes;size_t size;} DevImageSegment;
typedef struct DevStop {uint32_t pc,thumb;} DevStop;
typedef struct DevBlockBank {const NdsDispatchEntry* rows;void (*const* verified)(void);unsigned count;} DevBlockBank;
#define DEV_MAX_NATIVE_INSTRUCTIONS 64000000000ull
typedef struct DevBootProfile {
    const char* name;
    DevNativeBank banks[2];
    const DevRamRegion* ram;size_t ram_count;
    const DevImageSegment* images;size_t image_count;
    ArmCpuState cpu[2];DevStop stops[2];
    IvaliceIpcState ipc;
    IvaliceExmemParameters exmem;
    DevCardSerial card_backup; /* optional independently owned save device */
    DevCardSource card_source; /* read-only cartridge data; native banks are prepared separately */
    unsigned long long instruction_limit;
    unsigned wall_seconds; /* 0=default5,1..7200=bounded development run */
    void (*missing_copy)(unsigned,uint32_t,unsigned,uint32_t,uint32_t,size_t);
    unsigned copy_source_image[2]; /* 1-based designated code source;0=all visible images */
    unsigned cycle_scheduler; /* opt-in coarse CPU-clock ordering */
    unsigned ds_wram,initial_wramcnt;
    unsigned main_ram_mirrors; /* DS4MiB backing repeated across0x02000000..0x02ffffff. */
    unsigned empty_gba_slot; /* explicit absence; no cartridge bytes supplied */
    unsigned native_irq; /* original IRQ ABI wrapper, no BIOS instructions */
    unsigned virtual_spi_settings; /* sparse authored configuration, no firmware */
    unsigned memory_trace; /* opt-in bounded failure metadata; keep private for game profiles */
    unsigned memory_watch_kind,memory_watch_backing; /* 0=off,1=ITCM,2=DTCM,3=RAM */
    uint32_t memory_watch_offset; /* one physical word; no game-specific default */
    unsigned memory_watch_trigger; /* optional selected-access-hit window, 0=off */
    unsigned memory_watch_reads; /* 0=watch writes,1=watch reads */
    /* Optional exact block functions (tools/prepare_block_bank.py), used only
     * with IVALICE_DEV_BLOCKS=1. rows are sorted like a native bank; verified[i]
     * is the per-instruction function row i's code was proven identical to. */
    DevBlockBank blocks[2];
} DevBootProfile;
typedef struct DevBootReport {
    unsigned window_closed; /* explicit user close, not a guest return */
    ArmCpuState cpu[2];unsigned long long instructions,thumb_instructions,calls,mmio_writes;
    unsigned long long cpu_instructions[2],dma_units[2];
    unsigned long long irq_entries[2],irq_returns[2];
    unsigned long long halt_entries[2],halt_wakes[2],halt_ticks[2];
    unsigned long long card_transfers,card_words,card_rom_words,card_serial_bytes,geometry_stall_ticks;
} DevBootReport;
/* Linked native banks only; failures print a recent trace and terminate86.
 * Initial SYS mode and explicit BIOS-free memory/device assumptions required.
 * No guest decoder/interpreter; optional read-only card data and original IRQ ABI. */
int dev_boot_merge_bank(DevNativeBank*,const DevNativeBank*,NdsDispatchEntry*,size_t);
void dev_boot_run(const DevBootProfile*,DevBootReport*);
uint32_t dev_boot_peek_ram(unsigned,uint32_t,unsigned);
void dev_boot_shutdown(void);
#endif
