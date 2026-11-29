# Authored native context expectations

## Following-delay order and counted callbacks — 2026-11-02

New authored coverage requires request < completion < wrapper BX < peer signal <
observing acknowledgement. Thirty-six combinations span both callback-counting
contracts, positive durations 1/4/10, quanta 1/2/4 and both CPU orders. Baseline is
explicitly sampled in the positive fixture; a deliberately late baseline must hit
its bound without an acknowledgement. These are not game boot schedules.
Queues, heads, data words, control, IF/IE/IME remain exactly as authored, apart
from the two intended sync fields. Completed service outputs stay unavailable.
Clock/turn counts equal retired steps; missing, double and cross-CPU counter
changes reject. A scratch interval covering copied wrapper code must reject
before mutation. No DS BIOS bytes or original execution are involved.

## Conditional synchronization extensions — 2026-11-02

Authored outcomes for the later native bridge are independent arithmetic/control
expectations: preserve an unknown saved register across a nested call; perform two
ordered guest returns with exact SP restoration; retain known control bits across
MRS/masked MSR; copy a byte and compute `2*11+7=29`; execute a three-iteration
decrement loop; exercise shifts 0/1/31/32/33/255; publish a halfword synchronization
value from compiled CPU1 and read its nibble from compiled CPU0. None uses game data.
All relevant CPU values/validity, peer isolation, event effects and bounds are
checked. Unknown carry survives MOVS without becoming a justified ADC input.

Core extensions: exact initialized-word admission seals only that word against
all physical write aliases; mismatched/unknown bytes and data-only maps reject.
Unknown stack words may be preserved symbolically in a declared writable stack,
but ordinary reads, partial opaque words and opaque control targets reject.
Observed stack-pop return targets must match the top typed CPU/mode/SP frame.
An older live Supervisor frame must prevent scratch exclusion even if its current
bank SP was reset. Rejections in core APIs leave the fixture unchanged.

The native adapter stops the whole test on a post-entry ABI/return violation;
it does not promise transactional rollback after an instruction has executed.
Bad native edges/returns, alignment, initialized reads, CPU identity, unknown
operands and budgets have authored controls. Actual producer handoff checks use
authored data and independent consumer allocation; no expected-state substitution.

## Initial authored context contract

Written before the implementation. No game input, BIOS instruction stream or
model-generated expected output is used. C protocol fixtures test checked native
support, not ARM translation or DS BIOS equivalence.

Use two CPUs with distinct registers, banked stack pointers and budgets, explicit
shared RAM aliases, read-only authored instruction sites, opaque bytes, guards,
whole declared scratch partitions and nonempty IPC queues/pending latches.

- A word stored through CPU 1's alias is exactly visible through CPU 0's mapping;
  uninitialized/opaque/scratch reads, code writes and unmapped widths fail without
  changing memory, output arguments, counters or IPC state.
- Calls preserve exact CPU/mode/return-tag/SP frame identity. ARM BL to an ARM
  veneer, BX tail to Thumb, service continuation and BX return are separate steps.
  Only the final BX removes the guest frame. Invalid order/mode/CPU rejects.
- System/IRQ/Supervisor stack banks remain distinct. Unknown incoming bank SP
  remains unknown. Unsupported FIQ/exception state is rejected without mutation.
- An enabled service at the authored Thumb site takes known positive R0. A delay
  of 3 begun at time 0 completes at 3, never at 2. Duration 1 completes at 1.
  While delayed, CPU 1 cannot read/write/execute; CPU 0 can execute bounded native
  callbacks. Completion does not produce an IPC write or clear queues/latches.
- Service completion leaves R4-R11, active SP/LR and control state unchanged;
  R0-R3/R12 and all NZCV become unavailable. Reading them fails without producing
  an output. Overwriting NZ alone does not make carry valid; overwriting carry
  separately does. Supervisor LR/status and declared scratch become unavailable.
- Unknown/zero/high-bit/over-budget arguments, wrong site/mode/service/CPU,
  overlap with code/live stack, incomplete scratch partitions and event/deadline
  exhaustion fail before service mutation. Scratch partitions are fixture state,
  not a measured or assumed DS BIOS scratch footprint.
- Named round-robin policies with quanta 1 and 2 preserve per-CPU state/counters.
  A peer store is the only source of the expected remote nibble. Both CPUs waiting
  without an already scheduled event returns BLOCKED; runaway callbacks hit limits.

Every rejection snapshots the world and backing arrays where applicable. Explicit
expected event kinds/times and final register/memory values are handwritten in the
C tests. Existing ARM9 profiles and their rejection behavior must remain unchanged.
