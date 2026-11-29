/* difftest_main.c - driver for function-level differential tests.
 *
 * usage: difftest IMAGE.bin BASE_HEX [--cases N] [--seed S] [--steps L]
 *                 [--mode unwind|inline|both] [--first I] [--count K]
 *
 * For each function listed in difftest_config.h and each seeded case, runs the
 * reference interpreter and the generated native code from identical starting
 * states and prints one JSON line per function with the tally and the first
 * disagreements (address, inputs, differing field, both values).
 */
#include "armref.h"
#include "difftest.h"
#include "difftest_config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char* outcome_name(DtOutcome o) {
    switch (o) {
    case DT_RETURNED: return "returned";
    case DT_EXITED: return "exited";
    case DT_STEP_LIMIT: return "step_limit";
    case DT_UNSUPPORTED: return "unsupported";
    case DT_UNPREDICTABLE: return "unpredictable";
    case DT_UNDEFINED: return "undefined";
    case DT_NATIVE_UNLOWERED: return "native_unlowered";
    case DT_NATIVE_NO_ENTRY: return "native_no_entry";
    case DT_NATIVE_BAD_ENTRY: return "native_bad_entry";
    case DT_SANDBOX_FULL: return "sandbox_full";
    }
    return "?";
}

/* ---- reference side --------------------------------------------------------- */

static uint32_t bus_read(void* ctx, uint32_t a, unsigned n) { return dt_read((DtSandbox*)ctx, a, n); }
static void bus_write(void* ctx, uint32_t a, uint32_t v, unsigned n) { dt_write((DtSandbox*)ctx, a, v, n); }
static uint32_t bus_fetch(void* ctx, uint32_t a, unsigned n) { return dt_fetch((DtSandbox*)ctx, a, n); }

static void interp_run(const DtFunction* f, const DtCase* c, DtSandbox* s, uint64_t limit, DtResult* out) {
    ArmRefCpu cpu;
    ArmRefBus bus = {s, bus_read, bus_write, bus_fetch};
    memcpy(cpu.r, c->r, sizeof cpu.r);
    cpu.cpsr = c->cpsr;
    uint64_t steps = 0;
    int was_call = 0;
    out->reason = "";
    out->exit_pc = 0;
    for (;;) {
        const uint32_t pc = cpu.r[15], t = (cpu.cpsr & ARMREF_T) ? 1u : 0u;
        if (pc == DT_MAGIC_RETURN) { out->outcome = DT_RETURNED; break; }
        if (pc < f->start || pc >= f->end) {
            if (was_call) {
                was_call = 0;
                cpu.r[0] = dt_stub_call(s, DT_EV_CALL, pc | t, cpu.r);
                const uint32_t lr = cpu.r[14];
                if (lr & 1u) { cpu.cpsr |= ARMREF_T; cpu.r[15] = lr & ~1u; }
                else { cpu.cpsr &= ~ARMREF_T; cpu.r[15] = lr & ~3u; }
                continue;
            }
            out->outcome = DT_EXITED;
            out->exit_pc = pc | t;
            break;
        }
        if (steps >= limit) { out->outcome = DT_STEP_LIMIT; break; }
        ArmRefStep info;
        const ArmRefStatus st = armref_step(&cpu, &bus, &info);
        if (info.unaligned) s->unaligned = 1;
        if (st == ARMREF_UNSUPPORTED) { out->outcome = DT_UNSUPPORTED; out->reason = info.reason; break; }
        if (st == ARMREF_UNPREDICTABLE) { out->outcome = DT_UNPREDICTABLE; out->reason = info.reason; break; }
        if (st == ARMREF_UNDEFINED) { out->outcome = DT_UNDEFINED; out->reason = info.reason; break; }
        ++steps;
        if (st == ARMREF_SWI) cpu.r[0] = dt_stub_call(s, DT_EV_SWI, info.swi, cpu.r);
        was_call = info.is_call;
    }
    memcpy(out->r, cpu.r, sizeof out->r);
    out->cpsr = cpu.cpsr;
    out->steps = steps;
    if (s->overflow) out->outcome = DT_SANDBOX_FULL;
}

/* ---- inputs ------------------------------------------------------------------- */

static uint64_t g_rng;
static uint32_t rnd(void) { g_rng = dt_mix(g_rng + 0x9e3779b97f4a7c15ull); return (uint32_t)(g_rng >> 16); }

static uint32_t pick(uint32_t image_base, uint32_t image_size) {
    static const uint32_t edge[] = {0, 1, 2, 3, 4, 7, 8, 15, 16, 31, 32, 33, 0xff, 0x100, 0x7fff, 0x8000,
                                    0xffff, 0x10000, 0x7fffffff, 0x80000000u, 0x80000001u, 0xfffffffeu,
                                    0xffffffffu, 0xfffffff0u};
    switch (rnd() % 7u) {
    case 0: return rnd() % 16u;
    case 1: return edge[rnd() % (sizeof edge / sizeof edge[0])];
    case 2: return rnd();
    case 3: return DT_HEAP_BASE + (rnd() % 0x4000u) * 4u;             /* aligned heap pointer */
    case 4: return (uint32_t)-(int32_t)(1u + rnd() % 16u);
    case 5: return image_size ? image_base + ((rnd() % image_size) & ~3u) : rnd(); /* into the image */
    default: return rnd() % 1024u;
    }
}

static void make_case(const DtFunction* f, unsigned k, uint64_t seed, uint32_t base, uint32_t size, DtCase* c) {
    g_rng = dt_mix(seed ^ ((uint64_t)f->start << 20) ^ k);
    c->seed = dt_mix(g_rng ^ 0x5eedull);
    for (unsigned r = 0; r < 13; ++r) c->r[r] = (k == 0 && r < 4) ? 0u : pick(base, size);
    c->r[13] = DT_STACK_TOP - (rnd() % 64u) * 8u;
    c->r[14] = DT_MAGIC_RETURN;
    c->r[15] = f->start;
    c->cpsr = (k == 0 ? 0u : (rnd() & 0xf0000000u)) | 0x1fu | (f->thumb ? ARMREF_T : 0u);
    if (k % 13u == 7u) c->cpsr |= ARMREF_Q;
}

/* ---- comparison ---------------------------------------------------------------- */

typedef struct Diff { char field[32]; uint64_t a, b; } Diff;

static int compare(const DtResult* a, const DtSandbox* sa, const DtResult* b, const DtSandbox* sb, Diff* d) {
    if (a->outcome != b->outcome) { strcpy(d->field, "outcome"); d->a = a->outcome; d->b = b->outcome; return 1; }
    if (a->exit_pc != b->exit_pc) { strcpy(d->field, "exit_pc"); d->a = a->exit_pc; d->b = b->exit_pc; return 1; }
    const unsigned keep_a = sa->events < DT_EVENT_KEEP ? sa->events : DT_EVENT_KEEP;
    const unsigned keep_b = sb->events < DT_EVENT_KEEP ? sb->events : DT_EVENT_KEEP;
    const unsigned keep = keep_a < keep_b ? keep_a : keep_b;
    for (unsigned i = 0; i < keep; ++i)
        if (memcmp(&sa->keep[i], &sb->keep[i], sizeof(DtEvent)) != 0) {
            const DtEvent* x = &sa->keep[i]; const DtEvent* y = &sb->keep[i];
            static const char* kinds[] = {"?", "read", "write", "call", "swi"};
            const char* fld = x->kind != y->kind ? "kind" : x->addr != y->addr ? "addr" : x->size != y->size ? "size" :
                              x->value != y->value ? "value" : "regs";
            snprintf(d->field, sizeof d->field, "event%u.%s.%s", i, kinds[x->kind <= 4u ? x->kind : 0], fld);
            if (!strcmp(fld, "kind")) { d->a = x->kind; d->b = y->kind; }
            else if (!strcmp(fld, "addr")) { d->a = x->addr; d->b = y->addr; }
            else if (!strcmp(fld, "size")) { d->a = x->size; d->b = y->size; }
            else if (!strcmp(fld, "value")) { d->a = x->value; d->b = y->value; }
            else { d->a = x->r[0]; d->b = y->r[0]; }
            return 1;
        }
    if (sa->events != sb->events) { strcpy(d->field, "event_count"); d->a = sa->events; d->b = sb->events; return 1; }
    if (sa->hash != sb->hash) { strcpy(d->field, "event_hash"); d->a = sa->hash; d->b = sb->hash; return 1; }
    for (unsigned r = 0; r < 16; ++r)
        if (a->r[r] != b->r[r]) { snprintf(d->field, sizeof d->field, "r%u", r); d->a = a->r[r]; d->b = b->r[r]; return 1; }
    if (a->cpsr != b->cpsr) { strcpy(d->field, "cpsr"); d->a = a->cpsr; d->b = b->cpsr; return 1; }
    if (a->steps != b->steps) { strcpy(d->field, "instructions"); d->a = a->steps; d->b = b->steps; return 1; }
    return 0;
}

static void dump(const char* side, const DtResult* r, const DtSandbox* s) {
    fprintf(stderr, "== %s outcome=%s reason=%s exit=0x%08x steps=%llu cpsr=0x%08x events=%u\n", side, outcome_name(r->outcome),
            r->reason ? r->reason : "", r->exit_pc, (unsigned long long)r->steps, r->cpsr, s->events);
    for (unsigned i = 0; i < 16; ++i) fprintf(stderr, " r%u=%08x", i, r->r[i]);
    fprintf(stderr, "\n");
    for (unsigned i = 0; i < s->events && i < DT_EVENT_KEEP; ++i) {
        const DtEvent* e = &s->keep[i];
        fprintf(stderr, "  #%u kind=%u size=%u addr=%08x value=%08x r0=%08x\n", i, e->kind, e->size, e->addr, e->value, e->r[0]);
    }
}

static void trace(const DtResult* a, const DtSandbox* sa, const DtResult* b, const DtSandbox* sb) {
    dump("reference", a, sa);
    dump("native", b, sb);
}

/* Extra read-only images: one "BASE_HEX PATH" per line. */
static DtSegment g_extra[64];
static int load_segments(const char* path) {
    FILE* list = fopen(path, "r");
    char line[1024];
    unsigned n = 0;
    if (!list) { fprintf(stderr, "cannot open segment list\n"); return 1; }
    while (n < 64 && fgets(line, sizeof line, list)) {
        char file[1000];
        unsigned base;
        if (sscanf(line, "%x %999[^\r\n]", &base, file) != 2) continue;
        FILE* fp = fopen(file, "rb");
        if (!fp) { fprintf(stderr, "cannot open segment %s\n", file); fclose(list); return 1; }
        fseek(fp, 0, SEEK_END);
        const long size = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        uint8_t* data = (uint8_t*)malloc(size > 0 ? (size_t)size : 1u);
        if (!data || fread(data, 1, (size_t)size, fp) != (size_t)size) { fclose(fp); fclose(list); return 1; }
        fclose(fp);
        g_extra[n].base = base; g_extra[n].size = (uint32_t)size; g_extra[n].data = data;
        ++n;
    }
    fclose(list);
    dt_sandbox_set_segments(g_extra, n);
    return 0;
}

static int comparable(DtOutcome o) {
    return o == DT_RETURNED || o == DT_EXITED || o == DT_STEP_LIMIT;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: %s IMAGE.bin BASE_HEX [--cases N] [--seed S] [--steps L] [--mode unwind|inline|both] [--first I] [--count K]\n", argv[0]);
        return 2;
    }
    unsigned cases = 64, first = 0, count = 0xffffffffu;
    uint64_t seed = 1, steps = 200000;
    int modes = 1; /* 1 unwind, 2 inline, 3 both */
    int trace_case = -1;
    const char* segments_path = NULL;
    for (int i = 3; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--cases")) cases = (unsigned)strtoul(argv[i + 1], 0, 0);
        else if (!strcmp(argv[i], "--seed")) seed = strtoull(argv[i + 1], 0, 0);
        else if (!strcmp(argv[i], "--steps")) steps = strtoull(argv[i + 1], 0, 0);
        else if (!strcmp(argv[i], "--first")) first = (unsigned)strtoul(argv[i + 1], 0, 0);
        else if (!strcmp(argv[i], "--count")) count = (unsigned)strtoul(argv[i + 1], 0, 0);
        else if (!strcmp(argv[i], "--trace-case")) trace_case = (int)strtol(argv[i + 1], 0, 0);
        else if (!strcmp(argv[i], "--unaligned-rule")) armref_armv4_halfwords = !strcmp(argv[i + 1], "armv4");
        else if (!strcmp(argv[i], "--arch")) armref_v4t = !strcmp(argv[i + 1], "v4t");
        else if (!strcmp(argv[i], "--segments")) segments_path = argv[i + 1];
        else if (!strcmp(argv[i], "--mode")) modes = !strcmp(argv[i + 1], "inline") ? 2 : !strcmp(argv[i + 1], "both") ? 3 : 1;
        else { fprintf(stderr, "unknown option %s\n", argv[i]); return 2; }
    }
    FILE* fp = fopen(argv[1], "rb");
    if (!fp) { fprintf(stderr, "cannot open image\n"); return 2; }
    fseek(fp, 0, SEEK_END);
    const long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    uint8_t* image = (uint8_t*)malloc(size > 0 ? (size_t)size : 1u);
    if (!image || fread(image, 1, (size_t)size, fp) != (size_t)size) { fprintf(stderr, "cannot read image\n"); return 2; }
    fclose(fp);
    const uint32_t base = (uint32_t)strtoul(argv[2], 0, 16);
    if (armref_v4t) armref_armv4_halfwords = 1; /* ARM7: the ARMv4 result is the hardware's */
    if (segments_path && load_segments(segments_path)) return 2;

    static DtSandbox sa, sb;
    unsigned long long total_agree = 0, total_disagree = 0, total_skipped = 0;
    unsigned fn_agree = 0, fn_disagree = 0, fn_skipped = 0;
    for (unsigned fi = first; fi < DT_FUNCTION_COUNT && fi - first < count; ++fi) {
        const DtFunction* f = &DT_FUNCTIONS[fi];
        for (int mode = 1; mode <= 2; ++mode) {
            if (!(modes & mode)) continue;
            DtNativeConfig cfg = {mode == 1, steps};
            unsigned agree = 0, disagree = 0, skipped = 0, unaligned_disagree = 0, unaligned_agree = 0, native_gap = 0;
            char gap_text[96] = "";
            unsigned skip_reasons = 0;
            char skip_text[96] = "";
            char details[3][700];
            unsigned shown = 0;
            for (unsigned k = 0; k < cases; ++k) {
                DtCase c;
                DtResult ra, rb;
                make_case(f, k, seed, base, (uint32_t)size, &c);
                dt_sandbox_reset(&sa, c.seed, image, base, (uint32_t)size);
                dt_sandbox_reset(&sb, c.seed, image, base, (uint32_t)size);
                sa.code_start = sb.code_start = f->start;
                sa.code_end = sb.code_end = f->end;
                interp_run(f, &c, &sa, steps, &ra);
                dt_native_run(f, &c, &sb, &cfg, &rb);
                if ((int)k == trace_case) trace(&ra, &sa, &rb, &sb);
                if (sa.code_written) {
                    /* Self-modifying run: the interpreter fetches the new bytes while the
                     * translated code is fixed. The game runtime revalidates code bytes, so
                     * this is outside a function-level comparison. */
                    ++skipped;
                    if (!skip_reasons++) snprintf(skip_text, sizeof skip_text, "self_modifying: stored into its own code");
                    continue;
                }
                if (rb.outcome == DT_NATIVE_NO_ENTRY || rb.outcome == DT_NATIVE_BAD_ENTRY) {
                    /* The generated code has no resume point for a PC the function reaches:
                     * a coverage gap of the entry layout, reported separately. */
                    if (!native_gap++) snprintf(gap_text, sizeof gap_text, "%s at 0x%08x", outcome_name(rb.outcome), rb.r[15]);
                    continue;
                }
                if (!comparable(ra.outcome) && ra.outcome == rb.outcome) {
                    ++skipped;
                    if (!skip_reasons++) snprintf(skip_text, sizeof skip_text, "%s: %s", outcome_name(ra.outcome), ra.reason);
                    continue;
                }
                if (!comparable(ra.outcome) && rb.outcome != DT_NATIVE_UNLOWERED && rb.outcome != DT_NATIVE_NO_ENTRY &&
                    rb.outcome != DT_NATIVE_BAD_ENTRY) {
                    /* Interpreter declined (scope/unpredictable); native ran. Not a verdict. */
                    ++skipped;
                    if (!skip_reasons++) snprintf(skip_text, sizeof skip_text, "%s: %s", outcome_name(ra.outcome), ra.reason);
                    continue;
                }
                Diff d;
                const int same = !compare(&ra, &sa, &rb, &sb, &d);
                if (sa.unaligned && !armref_armv4_halfwords) {
                    /* A misaligned halfword/doubleword access is UNPREDICTABLE in the
                     * architecture; such cases are tallied apart from real verdicts. */
                    if (same) ++unaligned_agree; else ++unaligned_disagree;
                    if (same || shown >= 3) continue;
                } else {
                    if (same) { ++agree; continue; }
                    ++disagree;
                }
                if (shown < 3) {
                    snprintf(details[shown], sizeof details[shown],
                             "{\"case\":%u,\"field\":\"%s\",\"reference\":\"0x%llx\",\"native\":\"0x%llx\","
                             "\"reference_outcome\":\"%s\",\"native_outcome\":\"%s\",\"native_reason\":\"%s\",\"unaligned\":%d,"
                             "\"inputs\":{\"r0\":\"0x%08x\",\"r1\":\"0x%08x\",\"r2\":\"0x%08x\",\"r3\":\"0x%08x\",\"r4\":\"0x%08x\","
                             "\"r5\":\"0x%08x\",\"r6\":\"0x%08x\",\"r7\":\"0x%08x\",\"sp\":\"0x%08x\",\"cpsr\":\"0x%08x\",\"seed\":\"0x%llx\"}}",
                             k, d.field, (unsigned long long)d.a, (unsigned long long)d.b, outcome_name(ra.outcome),
                             outcome_name(rb.outcome), rb.reason ? rb.reason : "", sa.unaligned, c.r[0], c.r[1], c.r[2], c.r[3],
                             c.r[4], c.r[5], c.r[6], c.r[7], c.r[13], c.cpsr, (unsigned long long)c.seed);
                    ++shown;
                }
            }
            printf("{\"function\":\"0x%08x\",\"name\":\"%s\",\"thumb\":%u,\"arch\":\"%s\",\"mode\":\"%s\",\"halfword_rule\":\"%s\",\"cases\":%u,\"agree\":%u,"
                   "\"disagree\":%u,\"unaligned_agree\":%u,\"unaligned_disagree\":%u,\"native_gap\":%u,\"native_gap_example\":\"%s\","
                   "\"not_comparable\":%u,\"not_comparable_example\":\"%s\",\"disagreements\":[",
                   f->start, f->name, f->thumb, armref_v4t ? "v4t" : "v5te", mode == 1 ? "unwind" : "inline", armref_armv4_halfwords ? "armv4" : "arm946", cases, agree, disagree, unaligned_agree,
                   unaligned_disagree, native_gap, gap_text, skipped, skip_text);
            for (unsigned i = 0; i < shown; ++i) printf("%s%s", i ? "," : "", details[i]);
            printf("]}\n");
            total_agree += agree; total_disagree += disagree; total_skipped += skipped;
            if (disagree) ++fn_disagree;
            else if (agree) ++fn_agree;
            else ++fn_skipped;
        }
    }
    printf("{\"summary\":true,\"function_runs_all_agree\":%u,\"function_runs_with_disagreement\":%u,"
           "\"function_runs_not_comparable\":%u,\"cases_agree\":%llu,\"cases_disagree\":%llu,\"cases_not_comparable\":%llu}\n",
           fn_agree, fn_disagree, fn_skipped, total_agree, total_disagree, total_skipped);
    fflush(stdout);
    return total_disagree ? 1 : 0;
}
