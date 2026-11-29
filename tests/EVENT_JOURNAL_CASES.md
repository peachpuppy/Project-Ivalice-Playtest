# Bounded observer journal — authored expectations

An explicit observer journal collects the existing world's event batches without
dropping or reordering entries. Its fixed storage capacity is a lifetime budget.
Collection may reset the consumed batch count only; it must not change CPU, flags,
frames, guest bytes/masks/permissions, IPC state or instruction/time counters.
The caller drains between compiled instructions and after the final scheduler
advance. Existing non-journal targets retain their original total event limit.

Independent examples: CALL at 2, request at 3, completion at 7, BX return at 8,
actual store at 9 must remain those five ordered events after two drains. An empty
drain adds nothing. Insufficient capacity, malformed/out-of-order/future events or
storage overlapping live runtime/guest state must reject before mutation.

The existing translated authored three-round protocol is reused with duration
512, both CPU orders and quanta 1/2/4. Three requests/completions/BX returns and
three actual stores/acknowledgements per CPU must still pass the original complete
state/memory/IPC/ordering checks. More than 256 total events must survive through
an 8-entry batch into a bounded 1024-entry journal. A 16-entry lifetime budget must
stop before completing the protocol, with no fabricated acknowledgement.

A separate idle case parks the observer CPU after four actual compiled peer setup
instructions. The translated SVC/BX run with no peer reply. Completion occurs at
request time + duration, BX alone pops the wrapper frame, and final time is
prefix time + duration + 1. Only two new instructions retire; idle time creates no
fake instructions/IPC writes. These are authored portability/support tests only.
