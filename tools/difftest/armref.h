/* armref.h - Project-authored ARMv5TE reference interpreter for
 * function-level differential tests.
 *
 * Written from the ARM Architecture Reference Manual (ARMv5TE, ARM and Thumb)
 * for this project. It shares no decoder, IR or helper code with the pinned
 * ndsrecomp translator, so a decoding or semantic bug in the translator cannot
 * hide behind an identical bug here. It is a test oracle only: it is never
 * linked into the game runtime.
 *
 * Scope: ARM and Thumb data processing, load/store (all addressing forms,
 * halfword/signed/doubleword, LDM/STM, SWP), multiply (incl. long and the v5TE
 * DSP multiplies), saturating add/sub, CLZ, branches with interworking, MRS
 * and MSR on CPSR flag/control fields. Coprocessor instructions, mode changes,
 * SPSR access, user-bank LDM/STM, exception returns and BKPT are reported as
 * ARMREF_UNSUPPORTED. Forms the architecture calls UNPREDICTABLE are reported
 * as ARMREF_UNPREDICTABLE instead of guessing.
 */
#ifndef IVALICE_ARMREF_H
#define IVALICE_ARMREF_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ARMREF_N 0x80000000u
#define ARMREF_Z 0x40000000u
#define ARMREF_C 0x20000000u
#define ARMREF_V 0x10000000u
#define ARMREF_Q 0x08000000u
#define ARMREF_T 0x00000020u

typedef struct ArmRefCpu {
    uint32_t r[16]; /* r[15] = address of the NEXT instruction to execute */
    uint32_t cpsr;
} ArmRefCpu;

/* Data accesses. `addr` is already aligned the way the ARM946E-S bus sees it
 * (word accesses on a multiple of 4, halfwords on a multiple of 2). */
typedef struct ArmRefBus {
    void* ctx;
    uint32_t (*read)(void* ctx, uint32_t addr, unsigned size);
    void (*write)(void* ctx, uint32_t addr, uint32_t value, unsigned size);
    /* Instruction fetch; never logged as a data access. */
    uint32_t (*fetch)(void* ctx, uint32_t addr, unsigned size);
} ArmRefBus;

typedef enum ArmRefStatus {
    ARMREF_OK = 0,
    ARMREF_SWI,           /* SWI executed; info->swi holds the comment field */
    ARMREF_UNSUPPORTED,   /* outside the interpreter's declared scope */
    ARMREF_UNPREDICTABLE, /* architecturally UNPREDICTABLE form */
    ARMREF_UNDEFINED      /* undefined instruction */
} ArmRefStatus;

typedef struct ArmRefStep {
    ArmRefStatus status;
    uint32_t insn;      /* instruction word */
    uint32_t pc;        /* address of the instruction */
    uint32_t swi;       /* SWI comment field (ARM: 24 bits, Thumb: 8 bits) */
    int is_call;        /* BL / BLX executed (LR now holds the return) */
    int unaligned;      /* a halfword/doubleword access was misaligned */
    const char* reason; /* short text for UNSUPPORTED/UNPREDICTABLE/UNDEFINED */
} ArmRefStep;

/* Execute exactly one instruction (a Thumb BL/BLX prefix and its suffix are
 * two instructions, as on the hardware). On ARMREF_SWI the PC already points after the
 * SWI; on the error statuses the CPU state is left unchanged. */
ArmRefStatus armref_step(ArmRefCpu* cpu, const ArmRefBus* bus, ArmRefStep* info);

/* 0 (default): misaligned LDRH/LDRSH follow the ARM946E-S (DS ARM9).
 * 1: follow the ARMv4/ARM7TDMI results, which the pinned translator emits,
 *    so the rest of a function can still be compared on such inputs. */
extern int armref_armv4_halfwords;

/* 0 (default): ARMv5TE, the DS ARM9. 1: ARMv4T, the DS ARM7 (ARM7TDMI): no
 * BLX/CLZ/QADD/DSP multiplies/LDRD/STRD/PLD, no interworking on PC loads,
 * flag-setting multiplies leave C unpredictable. */
extern int armref_v4t;

#ifdef __cplusplus
}
#endif
#endif
