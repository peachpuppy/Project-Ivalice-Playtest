#ifndef IVALICE_DEV_NATIVE_CARD_H
#define IVALICE_DEV_NATIVE_CARD_H
/* Native-mode replacement for one guest cartridge page loop (see
 * docs/DECISIONS_NATIVE_PORT_DIRECTION_01.md). The ARM9 loop at
 * DEV_NATIVE_CARD_LOOP polls ROMCTRL and stores each ready data word:
 *
 *   L: ldr   r3,[r2]            ; r2 = ROMCTRL 0x040001A4
 *      tst   r3,#0x00800000     ; data word ready?
 *      beq   S
 *      ldr   r0,[r1]            ; r1 = data port 0x04100010
 *      cmp   r14,#0x200
 *      strcc r0,[r5,r12,lsl #2]
 *      addcc r14,r14,#4
 *      addcc r12,r12,#1
 *   S: tst   r3,#0x80000000     ; transfer still busy?
 *      bne   L                  ; exit at DEV_NATIVE_CARD_EXIT
 *
 * This module only plans and applies the logical effect of running that loop
 * to the end of the current 512-byte page. The caller checks code bytes, DMA
 * and the destination, writes the words through its ordinary bus, and charges
 * the time. Native mode keeps the guest-visible end state of the loop (memory,
 * registers, flags, card state, card IRQ) but not the per-instruction timing. */
#include "dev_card.h"
#include <stdint.h>
#define DEV_NATIVE_CARD_LOOP 0x0201016Cu
#define DEV_NATIVE_CARD_EXIT 0x02010194u
#define DEV_NATIVE_CARD_WORDS 10u
/* ARM encodings of the ten instructions above, in order (not game data:
 * each is the assembler encoding of the listed instruction). */
extern const uint32_t dev_native_card_loop_words[DEV_NATIVE_CARD_WORDS];
typedef enum DevNativeCardCheck {
    DEV_NATIVE_CARD_OK,
    DEV_NATIVE_CARD_REGISTERS,  /* r1/r2 not the card ports, or r12/r14 out of step */
    DEV_NATIVE_CARD_STATE,      /* not an ARM9-owned busy 512-byte B7 read in step with r12 */
    DEV_NATIVE_CARD_SERIAL,     /* a save-chip serial byte is in flight */
    DEV_NATIVE_CARD_CHECKS      /* number of checks above, for counters */
} DevNativeCardCheck;
typedef struct DevNativeCardPlan {
    unsigned first;        /* index of the first word still to read (= r12) */
    unsigned words;        /* words still to read in this page */
    uint32_t destination;  /* address of the first remaining store (r5 + 4*first) */
    uint32_t last_word;    /* final r0 */
    uint32_t idle_status;  /* final r3: ROMCTRL with busy and ready clear */
    uint64_t end_ticks;    /* card-model time at which the last word is read */
} DevNativeCardPlan;
/* r: R0..R15 at DEV_NATIVE_CARD_LOOP; now: the CPU's system-tick clock. */
DevNativeCardCheck dev_native_card_plan(const DevCard* card,const uint32_t r[16],uint64_t now,DevNativeCardPlan* plan);
/* Response word at word index i of the current transfer. */
uint32_t dev_native_card_word(const DevCard* card,unsigned i);
/* Registers, flags and card state after the loop (memory is the caller's). */
void dev_native_card_apply(DevCard* card,uint32_t r[16],uint32_t* cpsr,const DevNativeCardPlan* plan);
/* Timing option A2 ("exact end"): the ARM9 cycle clock at which the guest loop,
 * started at its head at `cycles` with this card state, retires its final
 * "bne" (the clock at DEV_NATIVE_CARD_EXIT). Model: each loop instruction
 * retires one ARM9 cycle; before each instruction the card is advanced to the
 * ARM9 system tick cycles/2, as the scheduler does, so a word is ready exactly
 * when that tick reaches its deadline, and each read sets the next deadline
 * from the read tick. Requires a plan that returned DEV_NATIVE_CARD_OK. */
uint64_t dev_native_card_exit_cycles(const DevCard* card,uint64_t cycles);
/* Timing option A3 ("exact"): run the loop's own instructions in C from its
 * head, with the same per-instruction effects and clock as reference mode,
 * and stop at the first instruction boundary where reference mode would do
 * anything else: before an instruction whose turn would go to the other CPU
 * (its clock other_cycles, unless other_done), whose tick reaches
 * device_tick (the earliest device event that could change state the ARM9
 * can observe), or that would read the transfer's last word (left to the
 * guest, so completion and the card IRQ happen in an ordinary turn). The
 * first instruction runs unconditionally: its turn has already been chosen.
 * Card fields change exactly as dev_card_advance/dev_card_read would; each
 * stored word goes through store(). On return r[15] is the loop instruction
 * to continue with, *cycles the ARM9 clock, *last_start the clock at the
 * start of the last executed instruction (whose turn advanced devices). */
typedef struct DevNativeCardBounds {uint64_t other_cycles,device_tick;unsigned other_done;
    unsigned stop; /* out: 1 other CPU's turn, 2 device event, 3 final read, 4 loop exit */} DevNativeCardBounds;
typedef void (*DevNativeCardStore)(void* context,uint32_t address,uint32_t value);
unsigned dev_native_card_step(DevCard* card,uint32_t r[16],uint32_t* cpsr,uint64_t* cycles,uint64_t* last_start,
                              DevNativeCardBounds* bounds,DevNativeCardStore store,void* context);
#endif
