// Authored tests for the viewer's high-resolution pacing wait
// (runtime/dev_window_wait_win32.hpp). The due-time arithmetic is portable; on
// Windows the wait itself is exercised without any window: it must never return
// before the requested time, and its lateness is reported (bounded loosely so a
// busy test machine does not fail it).
#include "dev_window_wait_win32.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <vector>

namespace {
int failures = 0;
void check(bool ok, const char* what, int line) {
    if (!ok) { ++failures; std::fprintf(stderr, "FAIL line %d: %s\n", line, what); }
}
#define CHECK(x) check((x), #x, __LINE__)
}  // namespace

int main() {
    using std::chrono::nanoseconds;
    using std::chrono::microseconds;
    using std::chrono::milliseconds;
    CHECK(viewer_wait::relative_due_100ns(nanoseconds(0)) == 0);
    CHECK(viewer_wait::relative_due_100ns(nanoseconds(-5)) == 0);
    CHECK(viewer_wait::relative_due_100ns(nanoseconds(1)) == -1);      // something left: at least one unit
    CHECK(viewer_wait::relative_due_100ns(nanoseconds(99)) == -1);
    CHECK(viewer_wait::relative_due_100ns(nanoseconds(100)) == -1);
    CHECK(viewer_wait::relative_due_100ns(nanoseconds(199)) == -1);    // rounded toward zero, never later
    CHECK(viewer_wait::relative_due_100ns(microseconds(16715)) == -167150);
    CHECK(viewer_wait::relative_due_100ns(milliseconds(2)) == -20000);
#ifdef _WIN32
    viewer_wait::HighResolutionWait wait;
    std::printf("wait mode: %s\n", wait.name());
    std::vector<double> late;
    for (int i = 0; i < 60; ++i) {
        const auto due = std::chrono::steady_clock::now() + microseconds(500 + 100 * i);
        wait.until(due);
        const auto after = std::chrono::steady_clock::now();
        CHECK(after >= due);                                         // never early
        late.push_back(std::chrono::duration<double, std::milli>(after - due).count());
    }
    wait.until(std::chrono::steady_clock::now() - milliseconds(1));  // past: returns at once
    std::sort(late.begin(), late.end());
    std::printf("lateness ms: median=%.3f max=%.3f\n", late[late.size() / 2], late.back());
    CHECK(late.back() < 50.0);
#endif
    std::printf("dev_window_wait failures=%d\n", failures);
    return failures ? 1 : 0;
}
