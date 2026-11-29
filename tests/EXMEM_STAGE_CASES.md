# Authored connected EXMEM stage expectations

Written before implementation, 2026-11-03. These instructions and inputs are
project-authored; none describe a game's actual boot state.

The producer and consumer first retire a compiled BL each. Their actual resulting
world (including three live frames each), backing bytes, initialized masks,
permissions and history are copied into independent test instances. Expectations
are observations to compare, never replacement starting states.

CPU 0 stores either 17 or 29 into previously unknown shared RAM and its stack,
then retires 118 NOPs. CPU 1 reads that physical word through a different mapped
address, stores it on its stack, retires 17 NOPs, transfers to Thumb, and requests
a 1,024-tick IvalicePortDelayV1 delay. CPU 0 runs alone for the first 45
instructions. Subsequent scheduling uses either first CPU and quanta 1, 2 or 4.
The old checkpoint follows 141 instructions: 120 CPU 0, 21 CPU 1.

At that checkpoint compare the entire CPU/control/banked/frame state, pending
request, IPC, memory/masks/permissions, mappings/targets, budgets, scheduling,
clock and ordered history. Only then supply one of four EXMEM view pairs:
`0000/007F`, `A093/A0E4`, `4855/482A`, `E8FF/E881`. Idle cartridge state is an
explicit parameter. No request completes, state is reseeded or budget renewed.

The next eight compiled ARM instructions read EXMEM into r1, OR `0800`, set
r6=42 and r7=9, write EXMEM, read it, OR `0080`, and write it. Thus I/O offsets
are exactly **0,4,5,7**, unlike the older six-instruction bridge fixture. The
stop is global, immediately before a following BL which must never execute or
be sealed as executable. The final CPU 0 view is its supplied view OR `0880`;
CPU 1's local timing bits remain its own. All other state is preserved except
the declared r1/r6/r7/PC, eight CPU 0 instructions/ticks, four memory operations,
the eight admitted instruction permissions and four ordered journal records.

Starting after the two BLs: time=1002, turns=702, steps=11/21, memory=7/9.
Before/after the stage: time=1143/1151, turns=843/851,
steps=131/42 then139/42, memory=9/11 then13/11. Request retirement offsets
from stage origin are 86,87,89 for CPU0-first quanta1,2,4 and85 for every
CPU1-first quantum. Deadline is origin+offset+1024. The new I/O timestamps are
origin+141,145,146,148. Four retained records precede the stage; tail+request
make six at the checkpoint and the new I/O makes ten at the final drain.

Exactly 48 unique keys are required: two producer inputs × two first CPUs ×
three quanta × four EXMEM fixtures. Rejection controls must exercise malformed
keys and duplicate/missing keys, wrong old state (known masks, frames, control,
pending request, RAM/masks/permissions, aliases, IPC, counters/time/deadline),
unexpected transition/blocking/completion, unsupported/unknown model inputs,
journal capacity/order, execution limits and final-stop integrity. Deep copies
must share neither mutable backing nor journal storage. Guards must survive.

Tests use the existing compiled-instruction bridge, strict return checks and
counted scheduler. No fixture supplies an interpreted instruction result.
All native callbacks are trusted project code; a failed run is terminal and is
not an atomic transaction or a general native-code sandbox.

## Exact-budget review regression (2026-11-03)

At the inline checkpoint CPU0 steps=131 and turns=843. Exactly eight remaining
slots means final step cap139 and turn cap851 must succeed, separately and
together, with no extra slot. An ample-budget control must also succeed. Give
all these cases exactly four remaining CPU0 data operations and four journal
slots. One-short step/turn/both, data-operation or journal capacity must reject
at the old141 checkpoint before EXMEM initialization or prefix accounting changes.
For these impossible-success cases the unused after-view is the valid old141
observation; no legal149 after-state exists under that one-short cap.

A pending V1 request must fit entirely inside the world's time budget at request
entry. Consequently the connected fixture cannot consistently have both a
pending deadline beyond its final stop and time_limit exactly at that stop.
Do not relax V1 to force that test. Instead exercise the same reached-stop
boundary with the eight actual compiled prefix instructions alone: explicitly
supplied authored CPU0 PC/model, no pending peer service, firstCPU0/quantum8.
Test all seven combinations of exact step/turn/time caps and an ample control.
The CPU1 remains runnable but must never retire before the global stop, even
when it would be selected next. One-short versions of all seven combinations
retire exactly seven instructions, then reject before the final ownership write.
Check complete state/history, unchanged peer, guards and never-sealed next BL.
