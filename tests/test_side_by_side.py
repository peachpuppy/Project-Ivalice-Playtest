"""Work in several processes gives the same results in the same order as work done one after another, and a system
that cannot start processes still gets its results."""
from concurrent.futures.process import BrokenProcessPool
import contextlib
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import threading
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import side_by_side  # noqa: E402

BASES = list(range(40))
SETUP_CLOSED_BY_FORCE = '''
import os, sys
sys.path.insert(0, sys.argv[1])
import side_by_side
if __name__ == '__main__':
    with side_by_side.SideBySide(2) as work:
        work.map(pow, [1, 2], [1, 1], 2)
        print(*work.pool._processes, flush=True)
        os._exit(7)
'''
WANTED = [base ** 2 for base in BASES]


class Map(unittest.TestCase):
    def results(self, jobs):
        with side_by_side.SideBySide(jobs) as work:
            return work.map(pow, BASES, BASES, 2)

    def test_one_process_and_several_give_the_same_list(self):
        self.assertEqual(self.results(1), WANTED)
        self.assertEqual(self.results(3), WANTED)

    def test_without_process_support_the_work_is_still_done(self):
        with patch.object(side_by_side.concurrent.futures, 'ProcessPoolExecutor', side_effect=OSError('no /dev/shm')):
            self.assertEqual(self.results(3), WANTED)

    def test_a_process_ended_by_the_system_does_not_lose_the_work(self):
        with patch.object(side_by_side.concurrent.futures.ProcessPoolExecutor, 'submit', side_effect=BrokenProcessPool()):
            self.assertEqual(self.results(3), WANTED)

    def test_a_mistake_in_the_work_keeps_its_own_message(self):
        with side_by_side.SideBySide(2) as work:
            with self.assertRaisesRegex(ValueError, 'invalid literal'):
                work.map(int, ['1', 'x'], [1, 1])

    def test_processes_end_when_setup_is_closed_by_force(self):
        with tempfile.TemporaryDirectory() as folder:
            program = Path(folder) / 'setup_stand_in.py'
            program.write_text(SETUP_CLOSED_BY_FORCE)
            setup = subprocess.Popen([sys.executable, '-B', str(program), str(Path(side_by_side.__file__).parent)],
                                     stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
            processes = [int(number) for number in setup.stdout.readline().split()]
            self.assertEqual(setup.wait(30), 7)
            # The processes inherited the output: reading comes to its end when the last one of them has ended.
            reading = threading.Thread(target=setup.stdout.read, daemon=True)
            reading.start()
            reading.join(20)
            left_behind = reading.is_alive()
            if left_behind:
                for process in processes:
                    with contextlib.suppress(OSError):
                        os.kill(process, signal.SIGTERM)
            reading.join()
            setup.stdout.close()
        self.assertEqual(len(processes), 2)
        self.assertFalse(left_behind)

    def test_portions_hold_every_task_once_and_are_even(self):
        portions = side_by_side.equal_portions([9, 1, 1, 1, 6, 3], 3)
        self.assertEqual(sorted(number for portion in portions for number in portion), list(range(6)))
        self.assertEqual(portions[:2], [[0], [4]])  # 9 and 6 alone, 3 + 1 + 1 + 1 together


if __name__ == '__main__':
    unittest.main()
