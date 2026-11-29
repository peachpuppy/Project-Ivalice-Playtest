/* Checked adapter for admitted compiled ARM instructions; no interpreter. */
#ifndef IVALICE_NATIVE_ARM_BRIDGE_H
#define IVALICE_NATIVE_ARM_BRIDGE_H
#include "ivalice_native_context.h"
enum IvnArmKind {IVNA_DATA,IVNA_CALL,IVNA_RETURN,IVNA_TAIL,IVNA_BRANCH,
    IVNA_LOAD,IVNA_STORE,IVNA_SAVE_BLOCK,IVNA_LOAD_BLOCK,IVNA_STORE_BLOCK,IVNA_MRS,IVNA_MSR,IVNA_SERVICE,IVNA_EXCHANGE};
typedef struct IvnArmSite {
    uint32_t pc,word,reads,writes,flags_required,kind,register_list;
    void (*fn)(void);
    uint32_t thumb; /* Default 0 preserves ARM-only admission. */
} IvnArmSite;
typedef struct IvnArmEdge {uint32_t from,to;} IvnArmEdge;
typedef struct IvnArmBank {
    unsigned cpu;unsigned (*compiled_cpu)(void);
    const IvnArmSite* sites;size_t site_count;
    const IvnArmEdge* edges;size_t edge_count;
} IvnArmBank;
typedef struct IvnArmBridge {
    IvnWorld* world;IvnArmBank bank[2];
    void (*reject)(const char*);
    unsigned active,hooks,memory_index,opaque_restored,call_hooks;
    const IvnArmSite* site;
    uint32_t exchange_address,exchange_width,exchange_old,exchange_new;
    uint64_t cycles[2];
    uint64_t compiled_instructions[2];
    uint32_t path_hash[2];
    /* Optional immutable generated identity vs separately admitted manifest.
     * Null leaves mixed-mode port services disabled for all existing targets. */
    const char* (*compiled_bank_sha256[2])(void);
    const char* (*compiled_site_sha256[2])(void);
    const char *port_bank_sha256,*port_site_sha256;
    uint32_t port_pc_convention; /* 1: hook ABI PC=site+2, context PC=site. */
} IvnArmBridge;
/* One admitted compiled instruction. A failure after native entry calls reject;
 * no result is accepted and no recovery/fallback is attempted. Not thread-safe. */
IvnResult ivn_arm_step(IvnArmBridge*,unsigned);
#endif
