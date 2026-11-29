"""Offline architectural recurrence evidence; no scheduler or execution fallback."""
import json


class ArchitecturalRecurrence:
    def __init__(self):self.seen={};self.match=None
    def observe(self,pc,registers,flags,frames,writes,device):
        # Event/instruction counters are verification limits, not guest state.
        # This claim requires fixed external inputs and no timer/interrupt
        # delivery; callers must not apply it to an asynchronous real system.
        visible={k:v for k,v in device.items() if k not in ('events','event_limit')}
        key=(pc,tuple(registers),flags,tuple(frames),tuple(sorted(writes.items())),json.dumps(visible,sort_keys=True))
        if key in self.seen:
            self.match={'first_observation':self.seen[key],'repeat_observation':len(self.seen),'pc':pc}
            return True
        self.seen[key]=len(self.seen);return False
