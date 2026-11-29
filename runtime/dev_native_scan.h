#ifndef IVALICE_DEV_NATIVE_SCAN_H
#define IVALICE_DEV_NATIVE_SCAN_H
/* Native-mode replacement for two guest linear key scans
 * (docs/DEV_LOG_NATIVE_SCAN_20261124.md):
 *
 * ITEM (ARM9 0x020F14E4, shop overlay; 9% of ARM9 samples while "Buy" lists items)
 *   L: ldrh r2,[r0]        ; 16-bit item id of entry
 *      cmp  r2,#0 ; beq N  ; empty entries are skipped
 *      cmp  r2,r4          ; r4 = wanted id
 *      addeq sp,sp,#4 ; ldmeq sp!,{r3,r4,pc}     (found: return r0 = entry)
 *   N: add r3,r3,#1 ; add r0,r0,#4
 *      cmp r3,r1 ; blt L    ; r1 = entry count
 * QUEST (ARM9 0x0203C0A4, a key -> handler table walk; 4% in the quest window)
 *   L: ldr r12,[r2] ; cmp r12,r1 ; bne N
 *      ldr r2,[r2,#4] ; blx r2 ; mov r4,r0 ; b end  (found: call the handler)
 *   N: add lr,lr,#1 ; add r2,r2,#8
 *      cmp lr,r3 ; blt L
 *
 * At the loop head, native mode runs the remaining iterations at once and
 * stops at one of two guest instructions, which the guest then executes as
 * usual: the found path's first instruction after the compare (ITEM 0x020F14F4,
 * QUEST 0x0203C0B0) with the flags of that equal compare, or the instruction
 * after the loop (ITEM 0x020F150C, QUEST 0x0203C0D0) with the flags of the
 * last counter compare. Registers are exactly what the loop leaves. Every
 * entry load goes through the caller's bus in the loop's order and width. The
 * code words below are ARM assembler encodings of the listed instructions. */
#include <stdint.h>
enum {DEV_NATIVE_SCAN_ITEM,DEV_NATIVE_SCAN_QUEST,DEV_NATIVE_SCANS};
#define DEV_NATIVE_SCAN_MAX_ENTRIES 0x100000u
#define DEV_NATIVE_SCAN_ADDRESS_LIMIT 0x10000000u
typedef struct DevNativeScan {
    const char* name;
    uint32_t head,words;          /* loop head and code words checked from it */
    const uint32_t* code;
    uint32_t found_pc,end_pc;
    unsigned pointer,counter,limit,key,loaded; /* register numbers */
    unsigned width,stride,skip_zero;
    unsigned per_entry,per_zero,to_found;      /* guest instructions per step */
} DevNativeScan;
extern const DevNativeScan dev_native_scans[DEV_NATIVE_SCANS];
/* Scan index whose loop head is pc, or -1. */
int dev_native_scan_at(uint32_t pc);
typedef enum DevNativeScanCheck {
    DEV_NATIVE_SCAN_OK,
    DEV_NATIVE_SCAN_COUNT,   /* more than DEV_NATIVE_SCAN_MAX_ENTRIES remaining */
    DEV_NATIVE_SCAN_ALIGN,   /* entry pointer misaligned for the load width */
    DEV_NATIVE_SCAN_ADDRESS, /* the scanned range reaches the address limit */
    DEV_NATIVE_SCAN_CHECKS
} DevNativeScanCheck;
typedef struct DevNativeScanPlan {
    unsigned scan;
    uint32_t first,bytes;   /* range the remaining iterations may read */
    uint32_t entries;       /* at most this many iterations (at least 1) */
} DevNativeScanPlan;
DevNativeScanCheck dev_native_scan_plan(unsigned scan,const uint32_t r[16],DevNativeScanPlan* plan);
typedef struct DevNativeScanBus {void* context;uint32_t (*read)(void* context,uint32_t address,unsigned bytes);} DevNativeScanBus;
typedef struct DevNativeScanResult {
    unsigned found,iterations;
    uint32_t guest_instructions;
} DevNativeScanResult;
/* Run from the loop head: updates R0..R15 (R15 = exit PC) and NZCV of *cpsr. */
DevNativeScanResult dev_native_scan_run(const DevNativeScanPlan* plan,uint32_t r[16],uint32_t* cpsr,const DevNativeScanBus* bus);
/* Exact-timing mode (like the card page loop's A3): from the loop head, run
 * the loop's own instructions in C one at a time with the same register, flag
 * and clock effects as the translated code (each instruction adds max(1, tick);
 * tick = combine(code, data) or, for a taken branch, only its refill). The
 * first instruction always runs; before every later one it stops when
 * cycles/2 >= tick_bound, at the found path (found_pc with Z set) or at the
 * loop exit (end_pc). Returns instructions executed; *stop as below. */
typedef struct DevNativeScanTiming {
    void* context;
    uint32_t (*code)(void* context,uint32_t pc);
    uint32_t (*mem)(void* context,uint32_t address,uint32_t width,uint32_t seq);
    uint32_t (*refill)(void* context,uint32_t target);
    uint32_t (*combine)(uint32_t code,uint32_t data,uint32_t internal,uint32_t has_data);
} DevNativeScanTiming;
enum {DEV_NATIVE_SCAN_STOP_BOUND=1,DEV_NATIVE_SCAN_STOP_FOUND,DEV_NATIVE_SCAN_STOP_END};
unsigned dev_native_scan_step(unsigned scan,uint32_t r[16],uint32_t* cpsr,uint64_t* cycles,uint64_t tick_bound,
                              const DevNativeScanBus* bus,const DevNativeScanTiming* timing,unsigned* stop);
/* Declared native cost (not measured DS timing). */
#define DEV_NATIVE_SCAN_CALL_CYCLES 4u
#define DEV_NATIVE_SCAN_ENTRY_CYCLES 2u
#endif
