"""Ask Windows to run Setup's own programs at full speed.

Who calls it: the scripts of the Windows Setup, for the compilers and other long steps they start.

Setup's programs run below normal priority, so that the PC stays usable. On a laptop with fast and power-saving
cores Windows also takes that as a wish to save power and keeps such programs on the slow cores, even when the fast
ones have nothing to do. Each program can say that it wants full speed. That changes no Windows setting, lasts only
as long as the program runs, and every normal program still goes first. A program does not pass the wish on to the
programs it starts, so it is made for each one.

On battery the choice stays with Windows: a slower Setup is better than an empty battery.
Nothing happens on Linux, or on a Windows without this call (before Windows 10 version 1709).
"""
import ctypes
import os
import subprocess

BELOW_NORMAL = 0x00004000 if os.name == 'nt' else 0

PROCESS_POWER_THROTTLING = 4  # the kind of information SetProcessInformation is given
THROTTLING_VERSION = 1
EXECUTION_SPEED = 1  # the one setting we decide on; leaving its state at 0 means "do not slow down"
ON_BATTERY = 0  # GetSystemPowerStatus: 0 = battery, 1 = mains, 255 = not known


class ThrottlingState(ctypes.Structure):
    _fields_ = [('version', ctypes.c_uint32), ('decided', ctypes.c_uint32), ('slowed', ctypes.c_uint32)]


class PowerStatus(ctypes.Structure):
    _fields_ = [('mains', ctypes.c_ubyte), ('battery', ctypes.c_ubyte), ('charge', ctypes.c_ubyte),
                ('saver', ctypes.c_ubyte), ('seconds_left', ctypes.c_uint32), ('seconds_full', ctypes.c_uint32)]


def windows_calls():
    """-> the Windows library with the calls used here, or None where there is none"""
    return ctypes.WinDLL('kernel32') if os.name == 'nt' else None


def on_battery(calls):
    status = PowerStatus()
    return bool(calls.GetSystemPowerStatus(ctypes.byref(status))) and status.mains == ON_BATTERY


def ask_for_full_speed(process, calls=None):
    """Make the wish for a program started with subprocess.Popen. -> True when Windows accepted it.

    The program works the same without it, only perhaps slower, so a refusal is never an error."""
    try:
        calls = calls or windows_calls()
        if calls is None or on_battery(calls):
            return False
        state = ThrottlingState(THROTTLING_VERSION, EXECUTION_SPEED, 0)
        return bool(calls.SetProcessInformation(ctypes.c_void_p(int(process._handle)), PROCESS_POWER_THROTTLING,
                                                ctypes.byref(state), ctypes.sizeof(state)))
    except (AttributeError, OSError):  # an older Windows does not have the call
        return False


class OwnProcess:
    _handle = -1  # Windows takes this number as "the program that asks"


def ask_for_own_full_speed():
    """The same wish for the calling program itself."""
    return ask_for_full_speed(OwnProcess)


def run_at_full_speed(command, timeout=None, **options):
    """subprocess.run with captured output, below normal priority on Windows, at full speed."""
    with subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, creationflags=BELOW_NORMAL,
                          **options) as process:
        ask_for_full_speed(process)
        try:
            output, errors = process.communicate(timeout=timeout)
        except BaseException:
            process.kill()
            raise
    return subprocess.CompletedProcess(command, process.returncode, output, errors)
