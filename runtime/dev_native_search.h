#ifndef IVALICE_DEV_NATIVE_SEARCH_H
#define IVALICE_DEV_NATIVE_SEARCH_H
/* Native-mode replacement for one pure, read-only ARM9 table search (see
 * docs/DECISIONS_NATIVE_PORT_DIRECTION_01.md and
 * docs/DEV_LOG_NATIVE_SEARCH_TP_20261123.md). The routine at
 * DEV_NATIVE_SEARCH_ENTRY is called with r0 = list, r1 = key:
 *
 *   E:  mov   r12,#0
 *       b     T
 *   L:  ldr   r2,[r0,#4]          ; array of entry pointers
 *       ldr   r3,[r2,r12,lsl #2]  ; e = array[i]
 *       ldr   r2,[r3]             ; *e
 *       ldrh  r2,[r2]             ; u16 id = **e
 *       cmp   r2,r1
 *       moveq r0,r3
 *       bxeq  lr                  ; match: return e (DEV_NATIVE_SEARCH_MATCH_EXIT)
 *       add   r12,r12,#1
 *   T:  ldr   r2,[r0,#8]          ; count, re-read every pass
 *       cmp   r12,r2
 *       bcc   L
 *       mov   r0,#0
 *       bx    lr                  ; miss: return 0 (DEV_NATIVE_SEARCH_MISS_EXIT)
 *
 * This module only computes the result through a caller-supplied read
 * function and applies the exit state. The caller checks the code words,
 * proves every address is plain RAM, and charges the time. */
#include <stdint.h>
#define DEV_NATIVE_SEARCH_ENTRY 0x020B1888u
#define DEV_NATIVE_SEARCH_MATCH_EXIT 0x020B18A8u
#define DEV_NATIVE_SEARCH_MISS_EXIT 0x020B18C0u
#define DEV_NATIVE_SEARCH_WORDS 15u
/* Larger counts fall back to the guest loop (a bound on host work per call). */
#define DEV_NATIVE_SEARCH_MAX_COUNT 65536u
/* ARM encodings of the fifteen instructions above, in order (not game data:
 * each is the assembler encoding of the listed instruction). */
extern const uint32_t dev_native_search_words[DEV_NATIVE_SEARCH_WORDS];
/* Reads one naturally aligned 2- or 4-byte value with no side effect.
 * Returns 0 when the address is not plain memory (the search then falls back). */
typedef int (*DevNativeSearchRead)(void* context,uint32_t address,unsigned width,uint32_t* value);
typedef enum DevNativeSearchCheck {
    DEV_NATIVE_SEARCH_OK,
    DEV_NATIVE_SEARCH_COUNT,   /* count above DEV_NATIVE_SEARCH_MAX_COUNT */
    DEV_NATIVE_SEARCH_MEMORY,  /* an address is unaligned or not plain memory */
    DEV_NATIVE_SEARCH_CHECKS   /* number of checks above, for counters */
} DevNativeSearchCheck;
typedef struct DevNativeSearchPlan {
    unsigned found;          /* 1: match at index; 0: miss */
    uint32_t index;          /* final r12 on a match */
    uint32_t count;          /* list count (final r2 and r12 on a miss) */
    uint32_t entry;          /* match: final r0 and r3 */
    uint32_t value;          /* match: final r2 (the u16 id, zero-extended) */
    uint32_t last_entry;     /* miss with count>0: final r3 (array[count-1]) */
    uint64_t instructions;   /* guest instructions the routine retires, incl. the return */
} DevNativeSearchPlan;
/* r: R0..R15 at DEV_NATIVE_SEARCH_ENTRY. */
DevNativeSearchCheck dev_native_search_plan(const uint32_t r[16],DevNativeSearchRead read,void* context,DevNativeSearchPlan* plan);
/* Registers, flags, mode bit and pc after the routine's return. */
void dev_native_search_apply(uint32_t r[16],uint32_t* cpsr,const DevNativeSearchPlan* plan);
#endif
