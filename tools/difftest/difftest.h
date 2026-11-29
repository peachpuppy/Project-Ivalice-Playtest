/* difftest.h - shared pieces of the function-level differential test harness.
 *
 * One test case = one guest function + one seeded input. The same case is run
 * twice, each time in a fresh memory sandbox built from the same seed:
 *   1. by the project's independent reference interpreter (armref.c);
 *   2. by the translator's generated C for that function (difftest_native_host.c).
 * Everything observable is recorded and compared: final registers and CPSR,
 * how the run ended, the retired instruction count, and an ordered log of
 * every memory read, memory write, stubbed call and SWI.
 */
#ifndef IVALICE_DIFFTEST_H
#define IVALICE_DIFFTEST_H

#include <stdint.h>

#define DT_MAGIC_RETURN 0x0FF00000u /* LR given to the function under test */
#define DT_STACK_TOP    0x02FFF000u
#define DT_HEAP_BASE    0x02400000u
#define DT_EVENT_KEEP   512u        /* events kept verbatim for diagnostics */
#define DT_MAX_PAGES    2048u       /* 4 KiB sandbox pages written per run */

typedef enum DtOutcome {
    DT_RETURNED = 1,   /* returned to the magic LR */
    DT_EXITED,         /* branched out of the function without a call (tail jump) */
    DT_STEP_LIMIT,     /* instruction budget exhausted (both sides must agree) */
    DT_UNSUPPORTED,    /* outside the declared scope (coprocessor, mode change...) */
    DT_UNPREDICTABLE,  /* interpreter met an architecturally UNPREDICTABLE form */
    DT_UNDEFINED,      /* undefined instruction */
    DT_NATIVE_UNLOWERED, /* generated code called runtime_unimplemented_op */
    DT_NATIVE_NO_ENTRY,  /* no generated entry for a PC inside the function */
    DT_NATIVE_BAD_ENTRY, /* generated body refused the PC (bad resume label) */
    DT_SANDBOX_FULL      /* the case touched too many pages */
} DtOutcome;

typedef enum DtEventKind { DT_EV_READ = 1, DT_EV_WRITE, DT_EV_CALL, DT_EV_SWI } DtEventKind;

typedef struct DtEvent {
    uint32_t kind, size, addr, value;
    uint32_t r[4];   /* calls/SWIs: r0-r3 at the call */
    uint32_t sp, lr; /* calls/SWIs */
} DtEvent;

typedef struct DtPage {
    uint32_t key; /* page number + 1; 0 = free */
    uint8_t data[4096];
    uint8_t written[4096];
} DtPage;

typedef struct DtSandbox {
    uint64_t seed;
    const uint8_t* image; /* read-only code/data image, may be NULL */
    uint32_t image_base, image_size;
    DtPage* pages;        /* DT_MAX_PAGES entries */
    unsigned page_count;
    int overflow;
    uint32_t io_reads;
    /* event log */
    uint64_t hash;
    uint32_t events;
    DtEvent keep[DT_EVENT_KEEP];
    /* call/SWI stub results */
    uint32_t calls;
    int unaligned;
    uint32_t code_start, code_end; /* the function under test */
    int code_written;              /* the run stored into its own instructions */
} DtSandbox;

typedef struct DtFunction {
    uint32_t start, end; /* [start, end): instructions that belong to the function */
    uint32_t thumb;
    const char* name;
} DtFunction;

typedef struct DtResult {
    DtOutcome outcome;
    const char* reason;
    uint32_t exit_pc;
    uint32_t r[16];
    uint32_t cpsr;
    uint64_t steps;
} DtResult;

typedef struct DtCase {
    uint32_t r[16];
    uint32_t cpsr;
    uint64_t seed;
} DtCase;

/* sandbox.c */
void dt_sandbox_reset(DtSandbox* s, uint64_t seed, const uint8_t* image, uint32_t base, uint32_t size);
/* Extra read-only images (overlays, copied code) seen by every sandbox, checked
 * after the primary image, earlier segments first. */
typedef struct DtSegment { uint32_t base, size; const uint8_t* data; } DtSegment;
void dt_sandbox_set_segments(const DtSegment* segments, unsigned count);
uint32_t dt_read(DtSandbox* s, uint32_t addr, unsigned size);   /* logged */
void dt_write(DtSandbox* s, uint32_t addr, uint32_t value, unsigned size); /* logged */
uint32_t dt_fetch(DtSandbox* s, uint32_t addr, unsigned size);  /* not logged */
uint32_t dt_stub_call(DtSandbox* s, DtEventKind kind, uint32_t target, const uint32_t r[16]);
uint64_t dt_mix(uint64_t x);
uint32_t dt_seeded_word(const DtSandbox* s, uint32_t aligned);

/* native host (difftest_native_host.c) */
typedef struct DtNativeConfig {
    int unwind_each;  /* 1: return to the loop after every instruction (production) */
    uint64_t step_limit;
} DtNativeConfig;
void dt_native_run(const DtFunction* f, const DtCase* c, DtSandbox* s, const DtNativeConfig* cfg, DtResult* out);
#endif
