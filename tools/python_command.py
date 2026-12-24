"""How one of our Python scripts starts another one.

Used by the scripts that Setup runs. Python on Windows reads and writes text in the letters of the PC's own language
unless it is told otherwise, and fails on a folder like C:\\Users\\Łukasz. "-X utf8" allows every letter. It does not
pass itself on, and the package's Python ignores PYTHONUTF8, so each start has to say it.
"""
import sys


def python_command(script, *arguments):
    return [sys.executable, '-X', 'utf8', '-B', str(script), *map(str, arguments)]
