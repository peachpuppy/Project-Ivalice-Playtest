# Authored port-delay protocol expectations (written before implementation)

The fixtures below contain project-authored instructions only. They define a PC
port API, **IvalicePortDelayV1**, not DS BIOS behavior or real boot state.
Generation, compilation and Windows execution are separate checks.

CPU 0 starts its round counter at 1. It reads IPCSYNC until the peer's nibble
matches that counter, writes the same counter as its outgoing nibble, increments
the counter and repeats for rounds 1, 2 and 3, then returns through its root frame.
CPU 1 saves an unavailable R5 and its root LR on its checked stack. Each round it
copies a known positive duration from R6 to R0, calls an ARM veneer, transfers to
a Thumb `SVC 3; BX LR` wrapper, publishes its counter only after the wrapper
returns, waits for CPU 0's acknowledgement, and increments its counter. Its final
stack load restores unavailable R5 and returns through the root frame.

Independent expectations, derived from that authored protocol:

- Exactly three requests, completions, wrapper returns and stores per CPU;
  CPU 0's acknowledgement for each round follows its observing poll exit.
- Per round: request < completion < compiled Thumb BX < compiled CPU 1 store
  < CPU 0 observing branch exit < compiled CPU 0 acknowledgement. CPU 1 must
  observe that acknowledgement before making the next request.
- Delay completion preserves the pending caller frame. Only the later BX removes
  it. The outer root and opaque stack save survive all three requests.
- The API changes no guest bytes, validity masks, permissions, IPC queues,
  control registers or interrupt latches. It emits lifecycle events, never an
  IPC event. Completion makes R0-R3/R12 and each NZCV flag unavailable; preserves
  R4-R11, active SP/LR, processor control and bank SPs; invalidates SVC LR/SPSR.
- Final outgoing nibbles are both 3; both round counters are 4. Both root frames
  are popped. CPU 1 R5 remains unavailable, R0/R2/R12 unavailable; R1=0x300,
  R3=3, active SP restored and LR is the last wrapper continuation. Both final
  flag masks are fully known, with Z and C set. All other known registers retain
  their specified initial values. Payload RAM, guards and aliases remain intact;
  only the two saved stack words change, with the unavailable word still opaque.
- Each successful scheduler turn retires exactly one generated instruction;
  total turns equal the sum of CPU instruction counts. Time advances during
  busy polling. CPU-static identities and timing/path counters remain separate.

Run both CPU start orders, quanta 1/2/4 and durations 1/4/10 (18 combinations).
Check missing/double instruction charges, event/duration/step/deadline limits,
wrong identity/hash/site/mode/PC convention, unavailable input or flags/status,
bad frames/returns, duplicate request/completion, older SVC frames, alias code
writes and unknown memory. Rejections at API admission must precede mutation.
Late baseline and absent peer response must hit a bound without inventing an
acknowledgement. Starting-state parameter tests establish this contract only;
they do not establish any original game's actual starting state.

The late-baseline control uses a separate authored compiled routine: it samples
the already-published peer nibble, then polls while that value stays equal. A
halted peer produces no new edge, so no acknowledgement may be written.

The profile is disabled by default, incompatible with the older scratch profile,
and not enabled by any private target. An original experiment requires separate
approval and a source/hash/state-bound admission package.
