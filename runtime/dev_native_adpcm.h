#ifndef IVALICE_DEV_NATIVE_ADPCM_H
#define IVALICE_DEV_NATIVE_ADPCM_H
/* Native-mode replacement for the guest's IMA-ADPCM block decoder at ARM9
 * 0x02020080 (docs/DEV_LOG_NATIVE_ADPCM_20261124.md). In battles it is the
 * busiest named routine (7-10% of ARM9 samples). Entry registers:
 *   r0 = source bytes (two 4-bit codes per byte, high nibble first),
 *   r1 = destination (16-bit samples), r2 = sample count (signed),
 *   r3 = state {int32 predictor, int32 step index}.
 * The loop (one guest instruction per scheduler turn in reference mode):
 *
 *   stmdb sp!,{r3-r11,lr}      ldr r4,=step_table     mov r10,#0
 *   mov lr,#0x800000           ldmia r3,{r5,r6}       mov r7,r10
 *   ldr r4,[r4,r6,lsl #2]      ldr r9,=index_table    rsb lr,lr,#0
 *   ldr r12,=clamp_high        b   test
 * L:cmp r10,#0 ; movne r8,r7 ; ldrbeq r7,[r0],#1 ; sub r2,r2,#1
 *   moveq r8,r7,lsr #4 ; andeq r7,r7,#15 ; cmp r10,#0 ; moveq r10,#1
 *   ldr r11,[r9,r8,lsl #2] ; movne r10,#0 ; adds r6,r6,r11 ; movmi r6,#0
 *   cmp r6,#88 ; movgt r6,#88 ; mov r11,r4,asr #3
 *   tst r8,#4 ; addne r11,r11,r4 ; tst r8,#2 ; addne r11,r11,r4,asr #1
 *   tst r8,#1 ; addne r11,r11,r4,asr #2 ; tst r8,#8 ; subne r5,r5,r11 ; addeq r5,r5,r11
 *   cmp r5,lr ; movlt r5,lr ; cmp r5,r12 ; movgt r5,r12
 *   add r11,r5,#0x80 ; ldr r4,=step_table ; mov r8,r11,asr #7
 *   add r8,r11,r8,lsr #24 ; mov r8,r8,asr #8 ; ldr r4,[r4,r6,lsl #2] ; strh r8,[r1],#2
 * test: cmp r2,#0 ; bgt L ; stmia r3,{r5,r6} ; ldmia sp!,{r3-r11,pc}
 *
 * This module only plans and replays one call: every guest load and store,
 * in the loop's own order and width (the three literal-pool loads included),
 * goes through the caller's bus, and the exit registers and NZCV flags are
 * set exactly as the loop leaves them. The code words below are ARM assembler
 * encodings of the listed instructions; the literal pool (table addresses)
 * is read from guest memory, not stored here. It contains no game data. */
#include <stdint.h>
#define DEV_NATIVE_ADPCM_ENTRY 0x02020080u
#define DEV_NATIVE_ADPCM_WORDS 50u            /* 0x02020080..0x02020144 */
#define DEV_NATIVE_ADPCM_LITERALS 0x02020148u /* step table, index table, clamp high */
#define DEV_NATIVE_ADPCM_MAX_SAMPLES 0x100000u
#define DEV_NATIVE_ADPCM_ADDRESS_LIMIT 0x10000000u
#define DEV_NATIVE_ADPCM_MAX_INDEX 88u
extern const uint32_t dev_native_adpcm_code[DEV_NATIVE_ADPCM_WORDS];
typedef struct DevNativeAdpcmBus {
    void* context;
    uint32_t (*read)(void* context,uint32_t address,unsigned bytes);
    void (*write)(void* context,uint32_t address,uint32_t value,unsigned bytes);
} DevNativeAdpcmBus;
typedef enum DevNativeAdpcmCheck {
    DEV_NATIVE_ADPCM_OK,
    DEV_NATIVE_ADPCM_COUNT,   /* more than DEV_NATIVE_ADPCM_MAX_SAMPLES */
    DEV_NATIVE_ADPCM_ALIGN,   /* SP, state, table or destination misaligned */
    DEV_NATIVE_ADPCM_INDEX,   /* starting step index outside 0..88 */
    DEV_NATIVE_ADPCM_ADDRESS, /* a range reaches the address limit */
    DEV_NATIVE_ADPCM_CHECKS
} DevNativeAdpcmCheck;
typedef struct DevNativeAdpcmPlan {
    uint32_t samples;                  /* iterations (0 when r2 <= 0)        */
    uint32_t source,source_bytes;      /* bytes the loop reads with ldrb     */
    uint32_t destination,destination_bytes;
    uint32_t stack;                    /* SP-40: the 10-word save area       */
    uint32_t state;                    /* r3: 8 bytes, read then written     */
    uint32_t step_table,index_table;   /* from the literal pool              */
    uint32_t guest_instructions;       /* what the reference loop retires    */
    uint64_t cost;                     /* declared ARM9 cycles               */
} DevNativeAdpcmPlan;
/* Declared native cost (not measured DS timing). */
#define DEV_NATIVE_ADPCM_CALL_CYCLES 8u
#define DEV_NATIVE_ADPCM_SAMPLE_CYCLES 8u
/* r = R0..R15 at the entry. Reads the literal pool and the state's step index
 * through bus (the caller has already checked those are plain memory). */
DevNativeAdpcmCheck dev_native_adpcm_plan(const uint32_t r[16],const DevNativeAdpcmBus* bus,DevNativeAdpcmPlan* plan);
/* Replay the planned call, then set R0..R15 (R15 from the popped PC; CPSR T
 * from its bit 0, as LDM with PC does on ARMv5) and the NZCV bits of *cpsr. */
void dev_native_adpcm_run(const DevNativeAdpcmPlan* plan,uint32_t r[16],uint32_t* cpsr,const DevNativeAdpcmBus* bus);
/* Exact-timing mode ("exact", like the card page loop's A3): execute the
 * routine's own instructions in C from r[15] (any instruction of the routine,
 * ARM state), one at a time, with the same register, flag, memory and clock
 * effects as the translated code: each instruction adds max(1, tick) ARM9
 * cycles, where tick is what its translated body passes to runtime_tick
 * (code-fetch cycles, data cycles per access, combine; a taken branch only its
 * pipeline refill; the final LDM with PC both). The first instruction always
 * runs; before every later one the step stops when cycles/2 >= tick_bound (the
 * next device event or slice end, as the caller computes it), when the routine
 * has returned, or when a table index would leave its table. The timing
 * callbacks are the runtime's own functions in the game build. */
typedef struct DevNativeAdpcmTiming {
    void* context;
    uint32_t (*code)(void* context,uint32_t pc);                                /* nds_code_numc */
    uint32_t (*mem)(void* context,uint32_t address,uint32_t width,uint32_t seq); /* runtime_mem_cycles */
    uint32_t (*refill)(void* context,uint32_t target);                          /* arm9_refill_cycles */
    uint32_t (*combine)(uint32_t code,uint32_t data,uint32_t internal,uint32_t has_data); /* arm9_cycle_combine */
} DevNativeAdpcmTiming;
enum {DEV_NATIVE_ADPCM_STOP_BOUND=1,DEV_NATIVE_ADPCM_STOP_EXIT,DEV_NATIVE_ADPCM_STOP_INDEX,DEV_NATIVE_ADPCM_STOP_PC};
/* Returns the number of instructions executed; *stop says why it stopped. */
unsigned dev_native_adpcm_step(uint32_t r[16],uint32_t* cpsr,uint64_t* cycles,uint64_t tick_bound,
                               const DevNativeAdpcmBus* bus,const DevNativeAdpcmTiming* timing,unsigned* stop);
/* Shadow overlay: replays a call without changing memory. Writes land in
 * private copies of the stack, state and destination ranges; reads come from
 * those copies once written, otherwise from peek (no side effects). */
typedef struct DevNativeAdpcmShadow {
    void* context;
    int (*peek)(void* context,uint32_t address,uint8_t* value);
    uint32_t base[3],bytes[3];
    uint8_t* data[3];
    uint8_t* written[3];
    unsigned failed;
} DevNativeAdpcmShadow;
int dev_native_adpcm_shadow_begin(DevNativeAdpcmShadow* shadow,const DevNativeAdpcmPlan* plan,void* context,
                                  int (*peek)(void* context,uint32_t address,uint8_t* value));
DevNativeAdpcmBus dev_native_adpcm_shadow_bus(DevNativeAdpcmShadow* shadow);
/* 1 when every written byte equals memory as peek now sees it; *address = first difference. */
int dev_native_adpcm_shadow_compare(const DevNativeAdpcmShadow* shadow,uint32_t* address);
void dev_native_adpcm_shadow_end(DevNativeAdpcmShadow* shadow);
#endif
