"""Authored recurrence evidence stays conditional on complete relevant state."""
from copy import deepcopy
from pathlib import Path
import sys
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from startup_state_checks import ArchitecturalRecurrence


class StartupStateTests(unittest.TestCase):
    def test_bookkeeping_alone_does_not_change_architectural_state(self):
        d=ArchitecturalRecurrence();s={'sync':[0,0],'events':0,'event_limit':100}
        self.assertFalse(d.observe(4,[0]*16,0xdf,[8],{12:1},s))
        s['events']=1;self.assertTrue(d.observe(4,[0]*16,0xdf,[8],{12:1},s))

    def test_cpu_frame_memory_and_peer_changes_prevent_match(self):
        original=(4,[0]*16,0xdf,[8],{12:1},{'sync':[0,0],'interrupt_flags':[0,0],'events':0})
        for field in ('cpu','flags','frame','memory','peer','irq'):
            detector=ArchitecturalRecurrence();self.assertFalse(detector.observe(*original));v=list(deepcopy(original))
            if field=='cpu':v[1][0]=1
            elif field=='flags':v[2]^=0x20000000
            elif field=='frame':v[3][0]=12
            elif field=='memory':v[4][12]=2
            elif field=='peer':v[5]['sync'][1]=0x100
            else:v[5]['interrupt_flags'][0]=1
            self.assertFalse(detector.observe(*v))
