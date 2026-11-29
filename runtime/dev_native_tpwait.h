#ifndef IVALICE_DEV_NATIVE_TPWAIT_H
#define IVALICE_DEV_NATIVE_TPWAIT_H
/* Native-mode replacement for one ARM9 busy-wait (see
 * docs/DEV_LOG_NATIVE_SEARCH_TP_20261123.md). The touch-panel wait routine
 * (NitroSDK TP_WaitBusy) is called with r0 = a mask of request bits:
 *
 *   E:  ldr   r1,[pc,#0xc]        ; r1 = touch-panel state (literal below)
 *   L:  ldrh  r2,[r1,#0x3a]       ; u16 busy bits
 *       tst   r2,r0
 *       bne   L                   ; spin while any requested bit is set
 *       bx    lr                  ; DEV_NATIVE_TPWAIT_EXIT
 *       .word state
 *
 * The bits are cleared only in IRQ context, by the touch reply callback that
 * runs from the IPC receive-FIFO interrupt. While a bit is set and that
 * interrupt can be delivered, nothing the loop does can end it before the next
 * IRQ; native mode therefore halts ARM9 until an IRQ instead of spinning, then
 * re-checks at the loop head. This module holds the decision and the exit
 * check; the caller reads the flag, halts and counts. */
#include <stdint.h>
#define DEV_NATIVE_TPWAIT_ENTRY 0x0200DFF0u
#define DEV_NATIVE_TPWAIT_LOOP 0x0200DFF4u
#define DEV_NATIVE_TPWAIT_EXIT 0x0200E000u
/* Five instructions plus the literal word at 0x0200E004 (six words). */
#define DEV_NATIVE_TPWAIT_WORDS 6u
#define DEV_NATIVE_TPWAIT_FLAG_OFFSET 0x3Au
#define DEV_NATIVE_TPWAIT_IPC_RECEIVE_IRQ (1u<<18)
/* ARM encodings of the five instructions above and the address literal, in
 * order. The literal is a RAM address (where the SDK placed its touch-panel
 * state), checked so that r1 is known at the loop head; it is not game data. */
extern const uint32_t dev_native_tpwait_words[DEV_NATIVE_TPWAIT_WORDS];
#define DEV_NATIVE_TPWAIT_STATE 0x021209D0u
typedef enum DevNativeTpWaitDecision {
    DEV_NATIVE_TPWAIT_CLEAR,        /* no requested bit set: the loop exits now */
    DEV_NATIVE_TPWAIT_HALT,         /* bit set and the IPC IRQ can be delivered: halt until an IRQ */
    DEV_NATIVE_TPWAIT_REGISTERS,    /* r1 is not the state address, or r0 is zero: spin */
    DEV_NATIVE_TPWAIT_IRQ_MASKED,   /* CPSR.I set: spin */
    DEV_NATIVE_TPWAIT_IME_OFF,      /* IME clear: spin */
    DEV_NATIVE_TPWAIT_NO_FIFO_IRQ,  /* IE lacks the IPC receive-FIFO bit: spin */
    DEV_NATIVE_TPWAIT_DECISIONS
} DevNativeTpWaitDecision;
/* At DEV_NATIVE_TPWAIT_LOOP: r = R0..R15, flags = the u16 at r1+0x3A,
 * ime/ie = ARM9 IME and IE. */
DevNativeTpWaitDecision dev_native_tpwait_decide(const uint32_t r[16],uint32_t cpsr,uint32_t flags,uint32_t ime,uint32_t ie);
/* At DEV_NATIVE_TPWAIT_EXIT: the state the loop must leave, given r0 and the
 * stack pointer at entry. Returns 1 when r0, r1, r13 are unchanged, the
 * loaded bits do not overlap the mask, and "tst" left N=0 Z=1. */
int dev_native_tpwait_exit_ok(uint32_t entry_r0,uint32_t entry_r13,const uint32_t r[16],uint32_t cpsr);
#endif
