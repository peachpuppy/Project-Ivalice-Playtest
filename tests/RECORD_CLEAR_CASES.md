# Authored shared-record continuation specification

These invented instructions, addresses and values extend EXMEM_STAGE_CASES.md.
They are not a recovered game routine or an original execution admission.
This specification precedes authored translation/native execution.

The actual public149 fixture leaves CPU1 pending, CPU0 at authored offset768,
three frames per CPU, a shared word containing input17 or29 and explicit device
state. CPU0 R0 is that identifier, R8 the shared pointer, R9 null callback. The
earlier IPC/EXMEM checks and actual-state forks run unchanged. Extra instructions
are opt-in; default legacy tests still stop149 and never dispatch offset768.

Success retirement offsets, in order (including false predicates):

```
768,800,804,808,
832,836,840,844,848,852,856,
932,936,940,944,948,
860,864,868,872,876,880,884,888,
952,956,960,964,968,972,
892,896
```

The veneer loads body address from offset1020 into R12, sets R2=0 and BX tails.
Body saves R4–R8 and LR in ascending six-word slots at oldSP-24. It reads a
halfword at R8, compares R0, and conditionally restores/returns on mismatch.
Success compares selector, calls mask helperA, checks the null callback, defines
R5=0, writes word[R8]=0 and halfword[R8+4]=0, compares selector again, calls
mask helperB, sets R0=0 and restores R4–R8/PC. No generic callback or alternate
helper is implemented. Helpers each read CPSR, form its control with I/F masks
set, write CPSR control only, preserve R0 and return. B has one extra MOV.

Independent success equations:32 retirements (four predicate-false slots included),
16 accesses (one literal, one halfword, six saves, two stores, six restores),
seven events at relative retirement indices0,3,10,15,23,29,31. Events are outer
CALL, TAIL, helperA CALL/RETURN, helperB CALL/RETURN, outer RETURN. Depths are
3→4→4→5→4→5→4→3. Final stop is offset772 BEFORE its undefined sentinel executes.
R0=0,R2=0,R12=body,R14=offset892,R15=stop,SP unchanged,R4–R8 restored. All other
GPR raw values and known masks remain; NZCV=Z|C and all flags known. Control=0xdf,
all banks unchanged. Inactive slots retain outer frame(tag772,oldSP) and last
helper frame(tag892,oldSP-24). Stack retains six saved words, not erased bytes.
Whole-memory expected permission changes consist only of checked instruction/
return seals. Literal/data inputs are not indiscriminately marked executable.

Supported authored mismatch input is R0=identifier+1, established before the
parent native path. Retirement prefix through offset844 is eight instructions,
14 accesses and three events at indices0,3,7. R0 and LR(tag772) retained; R2=0,
R12=body, PC=stop. NZCV=C with all flags known. Shared bytes unchanged,24 stack
bytes contain the saved values and are restored logically. No helper executes.
This validates reusable rejection/return support; it does not admit the original
success-only path for mismatched identifiers.

Expected state starts as a disjoint copy of independently checked actual149
output, solely to preserve unchanged fields and unknown raw witnesses. Only the
above independently specified CPU/stack/permissions/event equations are applied
to expected storage. Expected storage never seeds actual execution. Full existing
state comparison includes both CPUs, known masks/flags/control/banks/all frames,
every RAM byte/state/permission, mappings/targets/guards, IPC/EXMEM, pending peer,
history, scheduler and origin limits. Compiled count and address fingerprint are
checked separately. Both helpers have explicit input/output checkpoints.

Normal local maxima64 steps/ticks/turns,32 accesses,8 records. Exact tests use
32/32/32/16/7 (mismatch8/8/8/14/3). One-short local and stricter inherited-budget
variants must reject before dispatch/effects. Authored lifetime-boundary variants
start with497 or498 prior synthetic observer records before the two actual entry
calls; the actual149 histories become505 or506. The unchanged512 lifetime cap
then allows exactly seven events or rejects one short. No history is dropped or
inserted at the live continuation. Extra initial records are authored supplied
history, not claims about DS chronology. A separate exact inherited-limit test
imposes stricter limits inside the original4096 envelope before continuation,
never replenishing any counter. Normal cases preserve all origin limits.

All48 keys (two identifiers,first CPU0/1,quantum1/2/4,four EXMEM views) execute
with success and, separately, supported mismatch. Unsupported callback/selector/
targets, bad code/literal/known masks/stack/returns, physical aliases, clobbers,
peer/IPC changes, fake DONE and limit shortages must fail terminally. No interpreter,
DS runner, new hardware model or new peer instruction is involved.
