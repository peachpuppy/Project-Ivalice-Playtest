"""Two bounded groups of the SAME 19 authored readiness methods. No launch."""
from pathlib import Path
import sys
import unittest

def groups():
    suite=unittest.defaultTestLoader.discover(str(Path(__file__).parent),pattern='test_exmem_proposal.py')
    def leaves(s):
        for item in s:
            if isinstance(item,unittest.TestSuite):yield from leaves(item)
            else:yield item
    tests=sorted(leaves(suite),key=lambda t:t.id())
    if len(tests)!=19 or len({t.id() for t in tests})!=19:
        raise ValueError('readiness method set changed; review both bounded groups')
    return tests[::2],tests[1::2]

if __name__=='__main__':
    if len(sys.argv)!=2 or sys.argv[1] not in ('1','2'):raise SystemExit('expected authored test part 1 or 2')
    part=int(sys.argv[1]);tests=groups()[part-1]
    result=unittest.TextTestRunner(verbosity=2).run(unittest.TestSuite(tests))
    if not result.wasSuccessful():raise SystemExit(1)
    print('EXMEM_PROPOSAL_PART_PASS part=%d methods=%d'%(part,len(tests)))
