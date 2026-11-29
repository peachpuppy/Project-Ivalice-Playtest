# Authored exchange readiness expectations

Written before running the new native fixture. No game data or game purposes.
SWP/SWPB exchange initialized mapped RAM with a known source register. The emitted
native instruction supplies the loaded destination and stored value. Checked
preflight supplies neither result nor memory write. One cooperative step contains
both bus operations; no peer step is permitted between them. This is not a
multi-threaded atomic primitive, DS bus/timing model or interrupt/DMA model.

The admitted subset is ARM System mode, R0–R12 operands, address register distinct
from source/destination, aligned word or one byte, RAM only, no I/O, all accessed
bytes initialized, writable and not executable. Destination may equal source.
Flags and their validity, non-destination registers, banks, frames and IPC stay
unchanged. A word needs two available memory operations, before entry.

Independent fixture expectations:

| Case | Loaded destination | New memory | Other effects |
|---|---|---|---|
| Word seed `0xa1b2c3d4`, source `0x11223344` | `0xa1b2c3d4` | bytes `44 33 22 11` | unchanged flags |
| Byte seed `0xd4`, same source | `0x000000d4` | byte `44`; neighbors unchanged | byte zero extension |
| Same source/destination | old memory | original source value | source sampled before destination publication |
| Known-false EQ condition | old destination | unchanged, even when target unavailable | zero data operations |
| CPU 0 exchanges 11, CPU 1 exchanges 29, initial 7 | first gets 7; second gets first writer's value | second writer's value | both CPU orders, shared physical alias |

Two-instruction authored exchange/return sequences retire exactly two steps per
CPU, with one strict root-frame pop per CPU. The two-CPU test advances four logical
ticks/turns, preserves both stacks/banks/complete parameterized nonempty IPC state,
checks all registers, RAM bytes/masks/permissions, counters/path hashes and ordered
returns. No service or peer response is manufactured.

Before-native-entry controls must reject with guest CPU/memory/permissions/events
unchanged: unknown source/address/predicate, unknown or opaque target bytes,
read-only/executable target, alignment/extent violation, current instruction alias,
I/O, insufficient two-operation budget, wrong metadata/kind/register fields. A false
predicate must not trigger the memory preflight. Unsupported combinations fail;
unaligned legacy rotation and SP/LR/PC forms are outside this subset.

Existing unknown-read controls remain relevant to post-sync initialization:
adding exchange support does not initialize other RAM or establish boot state.
