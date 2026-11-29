"""Compare guest-visible results with the optional register restore shortcut on and off."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


def run(exe, output, mode, reuse, sample):
    env = {key: value for key, value in os.environ.items()
           if not key.startswith("IVALICE_DEV_")}
    env.update(IVALICE_DEV_REUSE_NATIVE_CONTEXT=str(reuse),
               IVALICE_DEV_PERFORMANCE=str(sample), IVALICE_DEV_CPU_SAMPLE=str(sample))
    result = subprocess.run([exe, str(output), mode], env=env, capture_output=True,
                            text=True, timeout=5)
    # Ignore only wall times, including CPU sampling durations. Retain all guest
    # clocks, path counts, register diagnostics, and instruction/bus trace rows.
    wall_time = r"(\b(?:elapsed_seconds|elapsed|seconds|\w+_ms)=)\d+\.\d+"
    stderr = re.sub(wall_time, r"\1<host>", result.stderr)
    return result.returncode, result.stdout, stderr


def main():
    exe, parent, software_3d = sys.argv[1:]
    cases = ["timer-arm9", "timer-arm7", "halt-peer-arm7", "halt-both",
             "irq-native9-resume", "irq-native7-resume", "dma-copy",
             "trace-dma-copy", "trace-dma-timed", "trace-dma-half"]
    if software_3d == "1":
        cases.append("geometry-native")
    with tempfile.TemporaryDirectory(dir=parent) as directory:
        output = Path(directory) / "unused"
        for mode in cases:
            for sample in (0, 1):
                baseline = run(exe, output, mode, 0, sample)
                candidate = run(exe, output, mode, 1, sample)
                expected = 86 if mode.startswith("trace-") else 0
                assert baseline[0] == expected, (mode, baseline)
                if expected:
                    assert "DEV_MEMORY_TRACE_END" in baseline[2], (mode, baseline)
                assert candidate == baseline, (mode, sample, baseline, candidate)


if __name__ == "__main__":
    main()
