#ifndef IVALICE_DEV_NATIVE_POLL_H
#define IVALICE_DEV_NATIVE_POLL_H
/* Exact native stepping of a three-instruction device poll loop (see
 * docs/DEV_LOG_NATIVE_GX_SPI_20261123.md), in the style of the card A3 step:
 *
 *   L:   ldr  rV,[rA]        ; device status
 *        tst  rV,#MASK       ; still busy?
 *        bne  L
 *
 * The loop's own instructions run in C with the reference scheduler's clock
 * (per-instruction costs measured from the guest's own iterations). Each
 * step stops at the first instruction boundary where reference mode would do
 * anything else: the other CPU's turn, a device bound, or the read that finds
 * the device ready (the rest of that pass is left to the guest). Original
 * code; no game data. */
#include <stdint.h>
typedef struct DevPollLoop {
    uint32_t head;          /* address of the ldr */
    unsigned value_reg;     /* rV */
    unsigned address_reg;   /* rA */
    uint32_t address;       /* required value of rA */
    uint32_t mask;          /* tst immediate */
    unsigned carry;         /* shifter carry of that immediate: 0 clear, 1 set, 2 unchanged */
    uint32_t offset;        /* the load reads address + offset (ldrh rV,[rA,#offset]) */
    unsigned mask_reg;      /* 0: tst rV,#mask; k: tst rV,r(k-1) (register mask, carry unchanged) */
} DevPollLoop;
/* Mask the step tests with: the immediate, or the mask register's value. */
static inline uint32_t dev_native_poll_mask(const DevPollLoop* loop,const uint32_t r[16]){
    return loop->mask_reg?r[loop->mask_reg-1u]:loop->mask;
}
/* Cycles each instruction adds to the CPU clock (taken branch for bne). */
typedef struct DevPollCosts {uint32_t load,test,branch;} DevPollCosts;
typedef struct DevPollBounds {
    uint64_t other_cycles;  /* other CPU's clock, in its own units */
    uint64_t device_tick;   /* earliest device event, system ticks */
    unsigned other_done;    /* the other CPU has stopped for good */
    unsigned arm7;          /* 0: stepping ARM9 (clock = 2 x ticks), 1: stepping ARM7 (clock = ticks) */
    unsigned stop;          /* out: 1 other CPU's turn, 2 device bound, 3 ready read, 4 read asked to stop */
} DevPollBounds;
/* Performs the poll's device read at CPU clock `cycles` (that turn's own
 * device catch-up included) and may ask to stop after this instruction. */
typedef uint32_t (*DevPollRead)(void* context,uint64_t cycles,unsigned* stop_after);
/* Reference scheduler rule: would the stepped CPU, with its clock at c, get
 * the next turn? (The ARM9 wins a tie unless its cycle count is odd.) */
int dev_native_poll_runs(const DevPollBounds* bounds,uint64_t c);
/* r[15] must equal loop->head. Returns instructions retired; updates r, the
 * NZCV bits of *cpsr, *cycles (next turn's clock) and *last_start (clock at
 * which the last retired instruction's turn began). */
unsigned dev_native_poll_step(const DevPollLoop* loop,const DevPollCosts* costs,uint32_t r[16],uint32_t* cpsr,
                              uint64_t* cycles,uint64_t* last_start,DevPollBounds* bounds,DevPollRead read,void* context);
/* Same step for a poll whose value cannot change while the step runs (inside a
 * native slice no other CPU, DMA unit or device advance runs between the
 * loop's reads, and the polled device or memory has no read side effects):
 * the first read is real; when it is busy and asks no stop, every later read
 * of this step returns that same value without calling `read`, and whole
 * passes that would end before the bound are skipped arithmetically (only
 * when bounds->other_done, i.e. a slice step). Registers, flags, clocks,
 * retired count and stop reason are exactly those of dev_native_poll_step
 * with a device that returns that value at every read. *reused (added to)
 * counts the reads not performed. IVALICE_DEV_NATIVE_WAIT_JUMP. */
unsigned dev_native_poll_step_held(const DevPollLoop* loop,const DevPollCosts* costs,uint32_t r[16],uint32_t* cpsr,
                                   uint64_t* cycles,uint64_t* last_start,DevPollBounds* bounds,DevPollRead read,void* context,
                                   unsigned long long* reused);
/* The held step entered in the middle of a busy pass: at the tst (start 1, r[15] =
 * head + 4; rV must hold a busy value) or at the bne (start 2, r[15] = head + 8; Z
 * must be clear, i.e. the branch is taken). The entry instructions run on the same
 * clock as the guest's would (costs->test, costs->branch), then the step continues
 * as dev_native_poll_step_held. Returns 0 (nothing changed) when the entry
 * condition does not hold: the guest instruction then runs instead. */
unsigned dev_native_poll_step_from(const DevPollLoop* loop,const DevPollCosts* costs,unsigned start,uint32_t r[16],uint32_t* cpsr,
                                   uint64_t* cycles,uint64_t* last_start,DevPollBounds* bounds,DevPollRead read,void* context,
                                   unsigned long long* reused);
/* The G3X_GetClipMtx retry loop: a caller loop that calls a function which
 * returns -1 while GXSTAT bit 27 is set. One busy pass is these eleven ARM
 * instructions (index: address):
 *    0 020B2EC8  mov   r0,r4
 *    1 020B2ECC  bl    02004F78            ; lr = 020B2ED0
 *    2 02004F78  stmdb sp!,{r3,lr}
 *    3 02004F7C  ldr   r2,[pc,#0x20]       ; literal 0x04000600 at 02004FA4
 *    4 02004F80  mov   r1,r0
 *    5 02004F84  ldr   r0,[r2]             ; GXSTAT
 *    6 02004F88  tst   r0,#0x8000000
 *    7 02004F8C  mvnne r0,#0
 *    8 02004F90  ldmne sp!,{r3,pc}
 *    9 020B2ED0  cmp   r0,#0
 *   10 020B2ED4  bne   020B2EC8
 * The read that finds the engine ready ends the step at index 6; the rest of
 * that call (copying the clip matrix) is left to the guest. Stack stores and
 * loads go through the caller's memory callbacks in guest order. */
#define DEV_NATIVE_CLIP_OPS 11u
extern const uint32_t dev_native_clip_pc[DEV_NATIVE_CLIP_OPS];
typedef struct DevClipCosts {uint32_t op[DEV_NATIVE_CLIP_OPS];} DevClipCosts;
typedef uint32_t (*DevPollLoad)(void* context,uint32_t address);
typedef void (*DevPollStore)(void* context,uint32_t address,uint32_t value);
/* r[15] must be 020B2EC8 (ARM). Same bounds, stops and clock rules as
 * dev_native_poll_step (bounds->arm7 must be 0). */
unsigned dev_native_clip_step(const DevClipCosts* costs,uint32_t r[16],uint32_t* cpsr,uint64_t* cycles,uint64_t* last_start,
                              DevPollBounds* bounds,DevPollRead read,DevPollLoad load,DevPollStore store,void* context);
#endif
