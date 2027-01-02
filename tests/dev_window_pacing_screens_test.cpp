// Ten minutes of play on different screens, on a simulated clock: does the game keep the speed of the DS, does it ever run
// faster than that, and how evenly do the pictures come? Some screens (vsync, gamescope) make each picture wait for the
// next refresh; others take it at once.
#include "dev_window_pacing.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace {

int failures = 0;

void check(bool passed, const char* screen, const char* what) {
    if (!passed) {
        ++failures;
        std::printf("FAIL %s: %s\n", screen, what);
    }
}

using std::chrono::duration_cast;
using std::chrono::microseconds;
using std::chrono::milliseconds;
using std::chrono::nanoseconds;

struct TestClock {
    using duration = nanoseconds;
    using rep = duration::rep;
    using period = duration::period;
    using time_point = std::chrono::time_point<TestClock>;
    static inline time_point current{std::chrono::seconds(100)};
    static time_point now() { return current; }
};

struct Screen {
    const char* name;
    double refresh_hz; // 0: variable refresh, the picture is shown as soon as it is there
    bool waits;        // drawing returns only at the refresh
};

struct Result {
    double speed = 0;             // 1 is the speed of the DS, without the time of the hitches
    double fastest_second = 0;    // pictures of the game in the fastest second
    double longest_picture_ms = 0;  // between two shown pictures, away from the hitches
    double shortest_picture_ms = 1000;
    unsigned lost_pictures = 0;     // replaced before the screen has shown them
};

constexpr unsigned pictures = 35896; // ten minutes
constexpr unsigned hitch_every = 3600;
constexpr nanoseconds hitch = milliseconds(100);

TestClock::time_point next_refresh(TestClock::time_point now, double refresh_hz) {
    if (refresh_hz <= 0) {
        return now;
    }
    const double period_ns = 1e9 / refresh_hz;
    const auto passed = static_cast<double>(now.time_since_epoch().count());
    const auto refresh = static_cast<int64_t>(passed / period_ns) + 1;
    return TestClock::time_point(nanoseconds(static_cast<int64_t>(static_cast<double>(refresh) * period_ns)));
}

// The work for one picture: mostly 5 ms, in busy scenes up to 13 ms.
nanoseconds work_for(unsigned picture) {
    const bool is_busy = picture / 300 % 4 == 3;
    return microseconds(is_busy ? 11000 + picture % 5 * 500 : 4500 + picture % 7 * 150);
}

Result play(const Screen& screen) {
    viewer_pacing::Pacer<TestClock> pacer;
    pacer.origin = TestClock::current;
    std::vector<TestClock::time_point> starts; // when the game begins each picture
    std::vector<TestClock::time_point> shown;
    const auto begin = TestClock::current;
    nanoseconds hitches{0};
    for (unsigned picture = 1; picture <= pictures; ++picture) {
        starts.push_back(TestClock::current);
        TestClock::current += work_for(picture);
        if (picture % hitch_every == 0) {
            TestClock::current += hitch;
            hitches += hitch;
        }
        const auto due = pacer.deadline(picture, TestClock::current);
        constexpr nanoseconds late_wake = microseconds(80); // the system never wakes us exactly
        TestClock::current = std::max(TestClock::current, due + late_wake);
        const auto refresh = next_refresh(TestClock::current, screen.refresh_hz);
        shown.push_back(refresh);
        if (screen.waits) {
            TestClock::current = std::max(TestClock::current, refresh);
        }
    }
    Result result;
    const nanoseconds used = TestClock::current - begin - hitches;
    result.speed = static_cast<double>(pictures * nanoseconds(viewer_pacing::frame_period).count()) /
                   static_cast<double>(used.count());
    size_t first = 0;
    for (size_t last = 0; last < starts.size(); ++last) {
        while (starts[last] - starts[first] >= std::chrono::seconds(1)) {
            ++first;
        }
        result.fastest_second = std::max(result.fastest_second, static_cast<double>(last - first + 1));
    }
    for (size_t i = 1; i < shown.size(); ++i) {
        if ((i + 1) % hitch_every <= 1) {
            continue; // the hitch itself
        }
        const double length_ms = static_cast<double>(duration_cast<microseconds>(shown[i] - shown[i - 1]).count()) / 1000;
        result.lost_pictures += length_ms <= 0 ? 1 : 0;
        result.longest_picture_ms = std::max(result.longest_picture_ms, length_ms);
        result.shortest_picture_ms = std::min(result.shortest_picture_ms, length_ms);
    }
    return result;
}

} // namespace

int main() {
    const Screen screens[] = {
        {"60 Hz", 60, false},        {"60 Hz, waits", 60, true},        {"59.94 Hz", 60 / 1.001, false},
        {"59.94 Hz, waits", 60 / 1.001, true}, {"120 Hz", 120, false},  {"120 Hz, waits", 120, true},
        {"144 Hz", 144, false},      {"144 Hz, waits", 144, true},      {"240 Hz", 240, false},
        {"240 Hz, waits", 240, true}, {"variable refresh", 0, false},
    };
    for (const Screen& screen : screens) {
        const Result result = play(screen);
        std::printf("%-18s speed %.4f, fastest second %.0f pictures, a picture stays %.1f to %.1f ms, never shown %u\n",
                    screen.name, result.speed, result.fastest_second, result.shortest_picture_ms,
                    result.longest_picture_ms, result.lost_pictures);
        const double refresh_ms = screen.refresh_hz > 0 ? 1000 / screen.refresh_hz : 0;
        constexpr double period_ms = 16.715;
        check(result.speed > 0.998 && result.speed < 1.002, screen.name, "ten minutes take ten minutes");
        check(result.fastest_second <= 62, screen.name, "no second runs faster than the DS, also after a hitch");
        check(result.longest_picture_ms <= std::max(2 * refresh_ms, period_ms + refresh_ms) + 0.3, screen.name,
              "no picture stays longer than one refresh too much");
    }
    if (failures > 0) {
        return 1;
    }
    std::puts("dev_window_pacing_screens: PASS");
    return 0;
}
