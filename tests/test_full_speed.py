"""Setup asks Windows for full speed for its own programs, and only then: not on battery, not on Linux, and never
with an error when Windows does not know the call."""
import ctypes
import os
from pathlib import Path
import subprocess
import sys
from types import SimpleNamespace
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import full_speed  # noqa: E402

PROGRAM = SimpleNamespace(_handle=1234)
WAIT_FOR_INPUT = [sys.executable, '-c', 'input()']


class WindowsCalls:
    """Stands in for kernel32 and remembers what it was asked."""

    def __init__(self, mains):
        self.mains = mains
        self.wishes = []

    def GetSystemPowerStatus(self, status):
        status._obj.mains = self.mains
        return 1

    def SetProcessInformation(self, handle, kind, state, size):
        self.wishes.append((handle.value, kind, state._obj.version, state._obj.decided, state._obj.slowed, size))
        return 1


class AskForFullSpeed(unittest.TestCase):
    def test_on_mains_power_the_wish_is_made_for_that_program(self):
        calls = WindowsCalls(mains=1)
        self.assertTrue(full_speed.ask_for_full_speed(PROGRAM, calls))
        self.assertEqual(calls.wishes, [(1234, 4, 1, 1, 0, 12)])

    def test_a_desktop_that_does_not_know_its_power_source_counts_as_mains(self):
        calls = WindowsCalls(mains=255)
        self.assertTrue(full_speed.ask_for_full_speed(PROGRAM, calls))

    def test_on_battery_the_choice_stays_with_windows(self):
        calls = WindowsCalls(mains=0)
        self.assertFalse(full_speed.ask_for_full_speed(PROGRAM, calls))
        self.assertEqual(calls.wishes, [])

    def test_a_windows_without_the_call_is_no_error(self):
        calls = SimpleNamespace(GetSystemPowerStatus=WindowsCalls(mains=1).GetSystemPowerStatus)
        self.assertFalse(full_speed.ask_for_full_speed(PROGRAM, calls))

    def test_nothing_happens_on_linux(self):
        with patch.object(full_speed, 'windows_calls', return_value=None):
            self.assertFalse(full_speed.ask_for_full_speed(PROGRAM))

    @unittest.skipUnless(os.name == 'nt', 'needs the real Windows call')
    def test_windows_really_notes_the_wish(self):
        kernel = ctypes.WinDLL('kernel32')
        with subprocess.Popen(WAIT_FOR_INPUT, stdin=subprocess.PIPE) as program:
            with patch.object(full_speed, 'on_battery', return_value=False):
                self.assertTrue(full_speed.ask_for_full_speed(program))
            state = full_speed.ThrottlingState(1, 0, 0)
            read = kernel.GetProcessInformation(ctypes.c_void_p(int(program._handle)), 4, ctypes.byref(state), 12)
            program.communicate(b'\n')
        self.assertTrue(read)
        self.assertEqual((state.decided, state.slowed), (1, 0))


class RunAtFullSpeed(unittest.TestCase):
    def test_gives_back_output_errors_and_exit_code(self):
        script = 'import sys; print("out"); print("err", file=sys.stderr); sys.exit(3)'
        result = full_speed.run_at_full_speed([sys.executable, '-c', script], encoding='utf-8')
        self.assertEqual((result.returncode, result.stdout.strip(), result.stderr.strip()), (3, 'out', 'err'))


if __name__ == '__main__':
    unittest.main()
