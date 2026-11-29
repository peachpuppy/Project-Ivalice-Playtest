#ifndef IVALICE_DEV_NATIVE_MI_H
#define IVALICE_DEV_NATIVE_MI_H
/* Native-mode replacement for the guest's NitroSDK MI copy/fill routines (see
 * docs/DECISIONS_NATIVE_PORT_DIRECTION_01.md and
 * docs/DEV_LOG_NATIVE_MATH_MI_20261123.md). Each routine is a short ARM loop
 * that the reference scheduler runs one guest instruction per turn, e.g.
 * MIi_CpuCopy16 (r0 = source, r1 = destination, r2 = byte size, signed):
 *
 *      mov   r12,#0
 *   L: cmp   r12,r2
 *      blt   +0 ; b +0 ; ldrh r3,[r0,r12]     (branch pairs = "ldrlth")
 *      blt   +0 ; b +0 ; strh r3,[r1,r12]
 *      blt   +0 ; b +0 ; add  r12,r12,#2
 *      blt   L
 *      bx    lr
 *
 * This module only recognises a routine (by entry PC; the caller compares the
 * code words), plans one call from the entry registers, and replays it: every
 * guest load and store, in the loop's own order and width, goes through the
 * caller's bus, and the exit registers and NZCV flags are set exactly as the
 * loop leaves them. It reads no game data; the code words below are the ARM
 * assembler encodings of the listed instructions. */
#include <stdint.h>
enum {
    DEV_NATIVE_MI_CLEAR16,    /* 0x020093B8 MIi_CpuClear16(value, dst, size)  */
    DEV_NATIVE_MI_COPY16,     /* 0x020093E0 MIi_CpuCopy16(src, dst, size)     */
    DEV_NATIVE_MI_CLEAR32,    /* 0x02009414 MIi_CpuClear32(value, dst, size)  */
    DEV_NATIVE_MI_COPY32,     /* 0x02009430 MIi_CpuCopy32(src, dst, size)     */
    DEV_NATIVE_MI_CLEAR_FAST, /* 0x02009458 MIi_CpuClearFast(value, dst, size) */
    DEV_NATIVE_MI_COPY_FAST,  /* 0x020094B4 MIi_CpuCopyFast(src, dst, size)   */
    DEV_NATIVE_MI_ROUTINES
};
/* Largest size handled natively; anything larger runs the guest loop. */
#define DEV_NATIVE_MI_MAX_BYTES 0x400000u
/* Every address a planned call touches stays below this, so the loops'
 * signed compares never wrap. */
#define DEV_NATIVE_MI_ADDRESS_LIMIT 0x10000000u
typedef struct DevNativeMiRoutine {
    const char* name;
    uint32_t entry;
    unsigned words;
    const uint32_t* code;
} DevNativeMiRoutine;
extern const DevNativeMiRoutine dev_native_mi_routines[DEV_NATIVE_MI_ROUTINES];
/* Routine index whose entry is pc, or -1. */
int dev_native_mi_routine(uint32_t pc);
typedef enum DevNativeMiCheck {
    DEV_NATIVE_MI_OK,
    DEV_NATIVE_MI_SIZE,    /* negative or larger than DEV_NATIVE_MI_MAX_BYTES */
    DEV_NATIVE_MI_ALIGN,   /* an access the loop would make is misaligned */
    DEV_NATIVE_MI_ADDRESS, /* a range reaches DEV_NATIVE_MI_ADDRESS_LIMIT, or LR is not a valid return */
    DEV_NATIVE_MI_CHECKS
} DevNativeMiCheck;
typedef struct DevNativeMiPlan {
    unsigned routine;
    uint32_t source,source_bytes;           /* bytes the loop reads (0 for a fill)     */
    uint32_t destination,destination_bytes; /* bytes the loop writes                   */
    uint32_t stack,stack_bytes;             /* Fast only: register save area below SP,
                                               written by the push and read by the pop */
    uint32_t units;                         /* halfwords or words stored by the loop   */
    uint32_t guest_instructions;            /* what the reference loop would retire    */
    uint64_t cost;                          /* declared ARM9 cycles charged natively   */
} DevNativeMiPlan;
/* Declared native cost: DEV_NATIVE_MI_CALL_CYCLES per call plus
 * DEV_NATIVE_MI_UNIT_CYCLES per stored unit (the CpuSet service's per-element
 * charge). Not measured DS timing. */
#define DEV_NATIVE_MI_CALL_CYCLES 8u
#define DEV_NATIVE_MI_UNIT_CYCLES 4u
/* r: R0..R15 at the routine's entry. */
DevNativeMiCheck dev_native_mi_plan(unsigned routine,const uint32_t r[16],DevNativeMiPlan* plan);
typedef struct DevNativeMiBus {
    void* context;
    uint32_t (*read)(void* context,uint32_t address,unsigned bytes);
    void (*write)(void* context,uint32_t address,uint32_t value,unsigned bytes);
} DevNativeMiBus;
/* Replay the planned call through bus, then set R0..R15 (R15 = LR, with the
 * Thumb bit taken from LR bit 0 as BX does) and the NZCV bits of *cpsr. */
void dev_native_mi_run(const DevNativeMiPlan* plan,uint32_t r[16],uint32_t* cpsr,const DevNativeMiBus* bus);
/* Shadow overlay: replays a call without changing memory. Writes land in
 * private copies of the destination and stack ranges; reads come from those
 * copies once written, otherwise from peek (current memory, no side effects).
 * After the real loop has returned, compare checks every written byte against
 * memory as peek now sees it. */
typedef struct DevNativeMiShadow {
    void* context;
    int (*peek)(void* context,uint32_t address,uint8_t* value);
    uint32_t base[2],bytes[2];
    uint8_t* data[2];
    uint8_t* written[2];
    unsigned failed; /* a peek failed during the replay */
} DevNativeMiShadow;
int dev_native_mi_shadow_begin(DevNativeMiShadow* shadow,const DevNativeMiPlan* plan,void* context,
                               int (*peek)(void* context,uint32_t address,uint8_t* value));
DevNativeMiBus dev_native_mi_shadow_bus(DevNativeMiShadow* shadow);
/* 1 when every written byte equals current memory; *address = first difference. */
int dev_native_mi_shadow_compare(const DevNativeMiShadow* shadow,uint32_t* address);
void dev_native_mi_shadow_end(DevNativeMiShadow* shadow);
#endif
