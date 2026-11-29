#pragma once
/* Original high-resolution pacing wait for the Windows development viewer.
 * Host-side only: it decides how precisely the viewer thread wakes after a
 * paced frame. Guest clocks, devices and headless runs never call it, and the
 * Linux SDL viewer does not use it.
 *
 * Why: with the default Windows timer resolution, std::this_thread::sleep_until
 * wakes on average ~12 ms late on the development PC (15.6 ms timer tick). That
 * uses up the pacer's one-frame debt tolerance, so uneven frames near the 16.7 ms
 * budget drop the schedule and lose frames (docs/DEV_LOG_NATIVE_SLICE_20261123.md).
 *
 * Order of preference:
 *   1. a high-resolution waitable timer (Windows 10 1803+), process-local;
 *   2. timeBeginPeriod(1) for the window's lifetime (winmm loaded at run time,
 *      so the build gains no link dependency), then std::this_thread::sleep_until;
 *   3. plain std::this_thread::sleep_until. */
#include <chrono>
#include <cstdint>
#include <thread>

namespace viewer_wait {

// Relative due time for SetWaitableTimer: negative 100 ns units, rounded toward
// zero (never later than requested), at least one unit when anything remains.
// Returns 0 when nothing remains (no wait).
inline int64_t relative_due_100ns(std::chrono::nanoseconds remaining) {
    if (remaining.count() <= 0) return 0;
    const int64_t units = remaining.count() / 100;
    return -(units > 0 ? units : 1);
}

}  // namespace viewer_wait

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

namespace viewer_wait {

class HighResolutionWait {
public:
    enum class Mode { high_resolution_timer, timer_period_1ms, default_sleep };
    HighResolutionWait() {
        timer_ = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                        TIMER_MODIFY_STATE | SYNCHRONIZE);
        if (timer_) { mode_ = Mode::high_resolution_timer; return; }
        winmm_ = LoadLibraryW(L"winmm.dll");
        if (winmm_) {
            begin_ = reinterpret_cast<Period>(reinterpret_cast<void*>(GetProcAddress(winmm_, "timeBeginPeriod")));
            end_ = reinterpret_cast<Period>(reinterpret_cast<void*>(GetProcAddress(winmm_, "timeEndPeriod")));
            if (begin_ && end_ && begin_(1) == 0) { mode_ = Mode::timer_period_1ms; return; }
            FreeLibrary(winmm_); winmm_ = nullptr; begin_ = end_ = nullptr;
        }
    }
    ~HighResolutionWait() {
        if (timer_) CloseHandle(timer_);
        if (mode_ == Mode::timer_period_1ms) end_(1);
        if (winmm_) FreeLibrary(winmm_);
    }
    HighResolutionWait(const HighResolutionWait&) = delete;
    HighResolutionWait& operator=(const HighResolutionWait&) = delete;

    // Wait until `due` on the steady clock; returns at once if it has passed.
    // The timer runs on the interrupt clock, which can end a hair before the
    // steady clock agrees; the remainder is waited again (a few rounds at most).
    void until(std::chrono::steady_clock::time_point due) {
        for (int round = 0; timer_ && round < 4; ++round) {
            const auto now = std::chrono::steady_clock::now();
            if (due <= now) return;
            LARGE_INTEGER relative{};
            relative.QuadPart = relative_due_100ns(std::chrono::duration_cast<std::chrono::nanoseconds>(due - now));
            if (!SetWaitableTimer(timer_, &relative, 0, nullptr, nullptr, FALSE) ||
                WaitForSingleObject(timer_, INFINITE) != WAIT_OBJECT_0) break;
        }
        if (std::chrono::steady_clock::now() < due) std::this_thread::sleep_until(due);
    }
    Mode mode() const { return mode_; }
    const char* name() const {
        return mode_ == Mode::high_resolution_timer ? "high-resolution-timer"
             : mode_ == Mode::timer_period_1ms ? "timer-period-1ms" : "default-sleep";
    }

private:
    using Period = UINT(WINAPI*)(UINT);
    HANDLE timer_ = nullptr;
    HMODULE winmm_ = nullptr;
    Period begin_ = nullptr, end_ = nullptr;
    Mode mode_ = Mode::default_sleep;
};

}  // namespace viewer_wait
#endif
