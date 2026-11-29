/* Native-mode touch-panel busy-wait; see dev_native_tpwait.h. Original code. */
#include "dev_native_tpwait.h"
const uint32_t dev_native_tpwait_words[DEV_NATIVE_TPWAIT_WORDS]={
    0xE59F100Cu, /* E: ldr  r1,[pc,#0xc] */
    0xE1D123BAu, /* L: ldrh r2,[r1,#0x3a] */
    0xE1120000u, /*    tst  r2,r0 */
    0x1AFFFFFCu, /*    bne  L (-4 words) */
    0xE12FFF1Eu, /*    bx   lr */
    DEV_NATIVE_TPWAIT_STATE, /* literal loaded by the first instruction */
};
DevNativeTpWaitDecision dev_native_tpwait_decide(const uint32_t r[16],uint32_t cpsr,uint32_t flags,uint32_t ime,uint32_t ie){
    if(r[1]!=DEV_NATIVE_TPWAIT_STATE)return DEV_NATIVE_TPWAIT_REGISTERS;
    if(!((flags&0xFFFFu)&r[0]))return DEV_NATIVE_TPWAIT_CLEAR;
    if(cpsr&0x80u)return DEV_NATIVE_TPWAIT_IRQ_MASKED;
    if(!(ime&1u))return DEV_NATIVE_TPWAIT_IME_OFF;
    if(!(ie&DEV_NATIVE_TPWAIT_IPC_RECEIVE_IRQ))return DEV_NATIVE_TPWAIT_NO_FIFO_IRQ;
    return DEV_NATIVE_TPWAIT_HALT;
}
int dev_native_tpwait_exit_ok(uint32_t entry_r0,uint32_t entry_r13,const uint32_t r[16],uint32_t cpsr){
    /* "tst r2,r0" with a register operand leaves C and V unchanged; the final
     * pass found no overlap, so N=0 and Z=1. r2 holds a zero-extended u16. */
    return r[0]==entry_r0 && r[1]==DEV_NATIVE_TPWAIT_STATE && r[13]==entry_r13 && r[2]<=0xFFFFu &&
           !(r[2]&r[0]) && (cpsr&0xC0000000u)==0x40000000u;
}
