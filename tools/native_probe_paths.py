"""Resolve shared CMake artifacts without assuming the current host platform."""
from pathlib import Path


def native_init_executable(run):
    candidates=[Path(run)/'cmake-build/Release/native_init_test.exe',Path(run)/'cmake-build/native_init_test',
                Path(run)/'cmake-build/Release/native_init_test']
    found=[p for p in candidates if p.is_file()]
    if len(found)!=1:raise ValueError('expected one unambiguous native init executable')
    return found[0]
