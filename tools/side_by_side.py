"""Call one function for many files in several processes, for Setup steps that read hundreds of MB of text.

Who calls it: tools/prepare_region_blocks.py.

Python runs only one thread at a time, so threads do not help with searching text. The results come back in the
order of the tasks, whatever finishes first. When processes cannot be used (a system without shared memory, or not
enough memory for several of them), the work is done one after another as before: slower, never an error.
"""
import concurrent.futures
from concurrent.futures.process import BrokenProcessPool
import multiprocessing
import os
import threading

from full_speed import ask_for_own_full_speed

MOST_PROCESSES = 8  # each one can hold the text of a whole file, and more did not make Setup faster


def end_with_setup():
    """Wait for the program that started this process and end with it. Without this, a Setup that was closed by force
    left its processes behind, each with its memory."""
    multiprocessing.parent_process().join()
    os._exit(1)


def start_process():
    ask_for_own_full_speed()
    threading.Thread(target=end_with_setup, daemon=True).start()


def equal_portions(sizes, count):
    """Spread the numbers of the tasks over at most `count` portions of about the same size, largest tasks first."""
    portions = [[0, []] for _ in range(count)]
    for number, size in sorted(enumerate(sizes), key=lambda task: -task[1]):
        portion = min(portions, key=lambda portion: portion[0])
        portion[0] += size
        portion[1].append(number)
    return [numbers for _, numbers in portions if numbers]


def run_portion(function, tasks, shared):
    return [function(task, *shared) for task in tasks]


class SideBySide:
    """with SideBySide(jobs) as work: results = work.map(function, tasks, sizes)"""

    def __init__(self, jobs):
        self.processes = min(jobs, MOST_PROCESSES, os.cpu_count() or 1)
        self.pool = None

    def __enter__(self):
        if self.processes > 1:
            try:
                self.pool = concurrent.futures.ProcessPoolExecutor(self.processes, initializer=start_process)
            except (ImportError, NotImplementedError, OSError):
                self.pool = None
        return self

    def __exit__(self, *_):
        if self.pool:
            self.pool.shutdown()

    def map(self, function, tasks, sizes, *shared):
        """-> [function(task, *shared) for each task], in the order of the tasks.

        sizes tells about how much work each task is. Every process gets one portion of about the same size, because
        handing over `shared` and the results again for each of hundreds of tasks took longer than the work."""
        tasks = list(tasks)
        if self.pool and tasks:
            portions = equal_portions(sizes, self.processes)
            try:
                running = [self.pool.submit(run_portion, function, [tasks[number] for number in portion], shared)
                           for portion in portions]
                results = [None] * len(tasks)
                for portion, done in zip(portions, running):
                    for number, result in zip(portion, done.result()):
                        results[number] = result
                return results
            except (BrokenProcessPool, MemoryError, OSError):
                self.pool.shutdown(wait=False)
                self.pool = None  # a real mistake in a file shows up again below, with its own message
        return run_portion(function, tasks, shared)
