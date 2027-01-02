// Play on screens from 30 to 240 Hz, on a simulated clock, with the loop of dev_window_present_wide(): does the game
// keep the speed of the DS, how many pictures are seen, how old are they, and does the sound go on? Every screen is
// played twice, with SlowScreen and without it. From 59.94 Hz on both must show the same pictures at the same moments.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "dev_window_audio.hpp"
#include "dev_window_slow_screen.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

namespace {

using std::chrono::microseconds;
using std::chrono::milliseconds;
using std::chrono::nanoseconds;

int failures = 0;

void check(bool passed, const std::string& where, const char* what) {
    if (!passed) {
        ++failures;
        std::printf("FAIL %s: %s\n", where.c_str(), what);
    }
}

struct TestClock {
    using duration = nanoseconds;
    using rep = duration::rep;
    using period = duration::period;
    using time_point = std::chrono::time_point<TestClock>;
    static inline time_point current{std::chrono::seconds(100)};
    static time_point now() { return current; }
};
using Time = TestClock::time_point;

double milliseconds_of(nanoseconds time) { return static_cast<double>(time.count()) / 1e6; }

// ---- the sound: only counted, not listened to (dev_window_sound_cuts_test.cpp does that)

constexpr double sample_rate = 32728.0;
unsigned samples_ready = 0; // mixed by the game, not yet fetched

unsigned read_samples(int16_t* stereo, unsigned capacity) {
    const unsigned count = std::min(capacity, samples_ready);
    std::fill(stereo, stereo + 2 * count, int16_t{100});
    samples_ready -= count;
    return count;
}

struct Speaker {
    double queued = 0;
    bool is_running = false;
    Time played_until{};

    HRESULT open(const WAVEFORMATEX& format, UINT32& capacity) {
        capacity = format.nSamplesPerSec / 5;
        return S_OK;
    }
    bool has_replacement() const { return false; }
    HRESULT padding(UINT32& frames) {
        const double seconds = std::chrono::duration<double>(TestClock::now() - played_until).count();
        played_until = TestClock::now();
        queued = is_running ? std::max(0.0, queued - seconds * sample_rate) : queued;
        frames = static_cast<UINT32>(queued);
        return S_OK;
    }
    HRESULT write(const int16_t*, UINT32 frames) {
        queued += frames;
        return S_OK;
    }
    HRESULT start() {
        is_running = true;
        return S_OK;
    }
    HRESULT clear() {
        is_running = false;
        queued = 0;
        return S_OK;
    }
    void close() { clear(); }
};

// ---- the screen

struct Screen {
    const char* name;
    double refresh_hz; // 0: variable refresh, a picture is seen as soon as it is there
    // How many pictures can be on their way. Handing over one more waits for a refresh. 0: never waits, the newest wins.
    unsigned room;
};

struct Shown {
    unsigned picture;
    Time seen;
    Time started; // when the game began to work on it, which is also when it looked at the buttons
    bool operator==(const Shown&) const = default;
};

class ScreenModel {
public:
    explicit ScreenModel(const Screen& screen) : screen_(screen) {}
    void change_to(const Screen& screen) { screen_ = screen; }
    double refresh_hz() const { return screen_.refresh_hz; }

    // Ends when the call that hands over the picture ends.
    void show(unsigned picture, Time started) {
        const Time given = TestClock::current;
        const Time earliest = refresh_after(given);
        const Time seen = screen_.room > 0 ? std::max(earliest, refresh_after(last_seen_)) : earliest;
        last_seen_ = seen;
        shown.push_back({picture, seen, started});
        if (screen_.room > 0 && shown.size() >= screen_.room) {
            const Time has_room = shown[shown.size() - screen_.room].seen;
            const nanoseconds late_wake = microseconds(20 + picture * 7919 % 300);
            TestClock::current = std::max(given, has_room > given ? has_room + late_wake : given);
        }
    }
    std::vector<Shown> shown;

private:
    // A picture has to be there a little before the refresh.
    Time refresh_after(Time time) const {
        if (screen_.refresh_hz <= 0) {
            return time;
        }
        constexpr nanoseconds lead = microseconds(1500);
        const double period = 1e9 / screen_.refresh_hz;
        const auto ready = static_cast<double>((time + lead).time_since_epoch().count());
        const auto number = static_cast<int64_t>(ready / period) + 1;
        return Time(nanoseconds(static_cast<int64_t>(static_cast<double>(number) * period)));
    }
    Screen screen_;
    Time last_seen_{};
};

// ---- the game and the loop of the viewer

enum class Scene { quiet, busy, changing };

nanoseconds work_for(Scene scene, unsigned picture) {
    const bool is_busy = scene == Scene::busy || (scene == Scene::changing && picture / 300 % 4 == 3);
    return microseconds(is_busy ? 11000 + picture % 5 * 500 : 4500 + picture % 7 * 150);
}

struct Game {
    explicit Game(const Screen& on_screen, Scene played = Scene::quiet) : screen(on_screen), scene(played) {}
    Screen screen;
    Scene scene;
    std::optional<Screen> second_screen; // from the middle on
    bool is_screen_named = true; // the system tells the refresh rate, but not a frame limit
    bool leaves_out = true;
    bool is_fast_forward = false;
    bool has_hold_ups = false;
    bool has_sound = true;
    unsigned pictures = 3600;
};

struct Result {
    double speed = 0; // 1 is the speed of the DS
    double seen_per_second = 0;
    double longest_picture_ms = 0;
    double mean_age_ms = 0; // from the look at the buttons to the refresh
    unsigned sound_breaks = 0;
    double sound_tempo = 0;
    uint64_t left_out = 0;
    double refresh_hz = 0; // what SlowScreen believes at the end
    std::vector<Shown> shown;
};

class Viewer {
public:
    explicit Viewer(const Game& game) : game_(game), screen_(game.screen) {
        pacer_.origin = TestClock::current;
        if (game.is_fast_forward) {
            pacer_.press();
        }
        samples_ready = 0;
        if (game.has_sound) {
            sound_.enable(read_samples);
        }
    }

    Result play() {
        const Time begin = TestClock::current;
        for (unsigned picture = 1; picture <= game_.pictures; ++picture) {
            if (game_.second_screen && picture == game_.pictures / 2) {
                screen_.change_to(*game_.second_screen);
            }
            const Time started = TestClock::current;
            work(picture);
            present(picture, started);
        }
        return measure(TestClock::current - begin);
    }

private:
    void work(unsigned picture) {
        Time end = TestClock::current + work_for(game_.scene, picture);
        if (game_.has_hold_ups && picture % 1200 == 0) {
            end += milliseconds(100);
        }
        for (Time poll = TestClock::current + milliseconds(4); poll < end; poll += milliseconds(4)) {
            TestClock::current = poll;
            sound_.present(!game_.is_fast_forward);
        }
        TestClock::current = end;
        samples_ready += static_cast<unsigned>(sample_rate * 0.016715) + picture % 2;
    }
    void pace(unsigned picture) {
        pacer_.max_debt = slow_screen_.max_debt();
        const Time due = pacer_.deadline(picture, TestClock::current);
        if (due > TestClock::current) {
            constexpr nanoseconds late_wake = microseconds(80);
            TestClock::current = due + late_wake;
        }
    }
    bool is_drawn(unsigned picture) {
        const Time now = TestClock::current;
        return !slow_screen_.leaves_out(pacer_.planned_end(picture, now), now) &&
               fast_paint_.due(game_.is_fast_forward, now);
    }
    // As dev_window_present_wide() of both windows.
    void present(unsigned picture, Time started) {
        slow_screen_.frame_finished(TestClock::now());
        if (slow_screen_.asks_for_screen()) {
            const double refresh_hz = screen_.refresh_hz();
            const double named_hz = refresh_hz > 0 ? std::max(60.0, refresh_hz) : 0;
            slow_screen_.screen_is(game_.is_screen_named ? named_hz : 0);
        }
        const bool waits_first = !slow_screen_.found();
        if (waits_first) {
            pace(picture);
        }
        if (is_drawn(picture)) {
            TestClock::current += milliseconds(1); // drawing
            if (game_.leaves_out) {
                slow_screen_.picture_given(TestClock::now());
            }
            screen_.show(picture, started);
            if (game_.leaves_out) {
                slow_screen_.picture_taken(TestClock::now());
            }
        }
        sound_.present(!game_.is_fast_forward);
        if (!waits_first) {
            pace(picture);
        }
        slow_screen_.frame_started(TestClock::now());
    }
    Result measure(nanoseconds used) {
        Result result;
        const auto period = nanoseconds(viewer_pacing::frame_period);
        result.speed = milliseconds_of(period) * game_.pictures / milliseconds_of(used);
        result.left_out = slow_screen_.left_out();
        result.refresh_hz = slow_screen_.found() ? 1000.0 / milliseconds_of(slow_screen_.refresh()) : 0;
        result.sound_breaks = sound_.stats().underruns + sound_.stats().fades;
        result.sound_tempo = sound_.stats().steps ? sound_.stats().tempo_sum / sound_.stats().steps : 0;
        result.shown = screen_.shown;
        // Of two pictures for the same refresh only the second is seen.
        std::vector<Shown> seen;
        for (const Shown& shown : result.shown) {
            if (!seen.empty() && seen.back().seen == shown.seen) {
                seen.pop_back();
            }
            seen.push_back(shown);
        }
        double age_ms = 0;
        for (size_t i = 0; i < seen.size(); ++i) {
            age_ms += milliseconds_of(seen[i].seen - seen[i].started);
            const double length_ms = i > 0 ? milliseconds_of(seen[i].seen - seen[i - 1].seen) : 0;
            result.longest_picture_ms = std::max(result.longest_picture_ms, length_ms);
        }
        result.mean_age_ms = age_ms / static_cast<double>(seen.size());
        result.seen_per_second = 1000.0 * static_cast<double>(seen.size()) / milliseconds_of(used);
        return result;
    }

    Game game_;
    ScreenModel screen_;
    viewer_pacing::Pacer<TestClock> pacer_;
    viewer_pacing::FastPaint<TestClock> fast_paint_;
    viewer_pacing::SlowScreen<TestClock> slow_screen_;
    Speaker speaker_;
    viewer_audio::Playback<Speaker, TestClock> sound_{speaker_, viewer_audio::TempoTuning{}};
};

Result play(Game game, bool leaves_out) {
    TestClock::current = Time(std::chrono::seconds(100)); // the same start for both runs
    game.leaves_out = leaves_out;
    return Viewer(game).play();
}

void print(const std::string& name, const Result& before, const Result& after) {
    const auto line = [](const char* when, const Result& result) {
        std::printf("  %-7s speed %.3f, %4.1f pictures/s, longest %5.1f ms, age %5.1f ms, sound breaks %2u tempo %.3f, "
                    "left out %llu\n",
                    when, result.speed, result.seen_per_second, result.longest_picture_ms, result.mean_age_ms,
                    result.sound_breaks, result.sound_tempo, static_cast<unsigned long long>(result.left_out));
    };
    std::printf("%s\n", name.c_str());
    line("without", before);
    line("with", after);
}

const char* name_of(Scene scene) {
    return scene == Scene::quiet ? "quiet" : scene == Scene::busy ? "busy" : "changing";
}

std::string title(const Screen& screen, Scene scene) {
    return std::string(screen.name) + ", room for " + std::to_string(screen.room) + ", " + name_of(scene);
}

// A system that does not name the refresh rate: a quiet scene shows it as well.
void test_unknown_screens() {
    for (const double refresh_hz : {30.0, 40.0, 50.0, 58.0}) {
        for (const unsigned room : {1u, 2u, 3u}) {
            const std::string name = "unknown screen of " + std::to_string(static_cast<int>(refresh_hz)) + " Hz";
            Game game(Screen{name.c_str(), refresh_hz, room});
            game.is_screen_named = false;
            game.has_sound = false;
            const Result after = play(game, true);
            check(after.speed > 0.99, name, "the game keeps its speed");
        }
    }
}

// The game keeps its speed, and the pictures come as fast as the screen can show them.
void test_slow_screens() {
    for (const Screen& kind : {Screen{"30 Hz", 30, 0}, Screen{"40 Hz", 40, 0}, Screen{"45 Hz", 45, 0},
                               Screen{"48 Hz", 48, 0}, Screen{"50 Hz", 50, 0}, Screen{"55 Hz", 55, 0},
                               Screen{"59 Hz", 59, 0}}) {
        for (const unsigned room : {0u, 1u, 2u, 3u}) {
            for (const Scene scene : {Scene::quiet, Scene::changing, Scene::busy}) {
                Screen screen = kind;
                screen.room = room;
                Game game(screen, scene);
                game.has_sound = scene == Scene::changing;
                const Result before = play(game, false);
                const Result after = play(game, true);
                const std::string name = title(screen, scene);
                print(name, before, after);
                check(after.speed > 0.995 && after.speed < 1.002, name, "the game keeps its speed");
                check(after.sound_breaks <= (screen.refresh_hz < 40 ? 1u : 0u), name, "the sound goes on");
                // In a busy scene the wait for the screen and the work do not fit together: fewer and later pictures.
                const double later_ms = scene == Scene::busy ? 5 : 0.5;
                check(after.mean_age_ms <= before.mean_age_ms + later_ms, name, "the buttons act no later than before");
                const double share = scene == Scene::busy ? 0.4 : scene == Scene::quiet ? 0.98 : 0.85;
                check(after.seen_per_second > share * screen.refresh_hz, name,
                      "the screen gets as many pictures as it can show");
                if (room == 0) {
                    check(after.shown == before.shown, name, "a screen that never waits is left alone");
                } else if (screen.refresh_hz < 58) {
                    check(before.speed < 0.95, name, "without SlowScreen the game is slowed down");
                }
            }
        }
    }
}

void test_fast_enough_screens() {
    for (const Screen& kind : {Screen{"59.94 Hz", 60 / 1.001, 0}, Screen{"60 Hz", 60, 0}, Screen{"75 Hz", 75, 0},
                               Screen{"90 Hz", 90, 0}, Screen{"120 Hz", 120, 0}, Screen{"144 Hz", 144, 0},
                               Screen{"240 Hz", 240, 0}, Screen{"variable refresh", 0, 0}}) {
        for (const unsigned room : {0u, 1u, 2u, 3u}) {
            for (const Scene scene : {Scene::quiet, Scene::changing, Scene::busy}) {
                for (const bool is_fast_forward : {false, true}) {
                    Screen screen = kind;
                    screen.room = room;
                    Game game(screen, scene);
                    game.is_screen_named = room != 2;
                    game.pictures = scene == Scene::changing ? 36000 : 7200; // ten minutes, two minutes
                    game.has_hold_ups = true;
                    game.has_sound = false; // it changes nothing about the pictures
                    game.is_fast_forward = is_fast_forward;
                    const Result before = play(game, false);
                    const Result after = play(game, true);
                    const std::string name = title(screen, scene) + (is_fast_forward ? ", fast-forward" : "");
                    check(after.shown == before.shown, name, "the same pictures at the same moments");
                    check(after.left_out == 0, name, "nothing is left out");
                    if (room == 1 && !is_fast_forward) {
                        print(name, before, after);
                    }
                }
            }
        }
    }
}

// The limit is changed in the menu of a Steam Deck, the battery saver begins, or the window goes to another screen.
void test_changing_screens() {
    constexpr double changes[][2] = {{60, 40}, {40, 60}, {50, 40}, {40, 50}, {30, 60},   {60, 144},
                                     {144, 60}, {144, 48}, {48, 144}, {40, 0}, {58, 60}, {60, 58}};
    for (const auto& [first_hz, second_hz] : changes) {
        for (const unsigned room : {1u, 2u, 3u}) {
            const std::string name = std::to_string(static_cast<int>(first_hz)) + " Hz, then " +
                                     std::to_string(static_cast<int>(second_hz)) + " Hz, room for " +
                                     std::to_string(room);
            Game game(Screen{name.c_str(), first_hz, room});
            game.has_sound = false;
            game.second_screen = Screen{name.c_str(), second_hz, room};
            const Result before = play(game, false);
            const Result after = play(game, true);
            print(name, before, after);
            check(after.speed > 0.995, name, "the game keeps its speed");
            check(after.longest_picture_ms < 100, name, "no picture stands still");
            const bool is_slow = second_hz > 0 && second_hz < 59.8;
            const bool is_right = is_slow ? after.refresh_hz > second_hz - 0.5 && after.refresh_hz < second_hz + 0.5
                                          : after.refresh_hz == 0;
            check(is_right, name, "the new screen is recognised");
        }
    }
}

void test_fast_forward_on_a_slow_screen() {
    for (const double refresh_hz : {40.0, 50.0}) {
        const std::string name = "fast-forward at " + std::to_string(static_cast<int>(refresh_hz)) + " Hz";
        Game game(Screen{name.c_str(), refresh_hz, 1});
        game.is_fast_forward = true;
        const Result before = play(game, false);
        const Result after = play(game, true);
        print(name, before, after);
        check(after.speed > 1.8, name, "fast-forward is fast");
    }
}

// A slow computer is not a slow screen: nothing is left out where the game itself takes too long.
void test_hold_ups() {
    Game game(Screen{"40 Hz with hold-ups", 40, 1}, Scene::changing);
    game.has_hold_ups = true;
    const Result before = play(game, false);
    const Result after = play(game, true);
    print(game.screen.name, before, after);
    check(after.speed > 0.98 && after.speed < 1.0, game.screen.name, "a hold-up is not caught up with");
}

} // namespace

int main() {
    test_slow_screens();
    test_unknown_screens();
    test_fast_enough_screens();
    test_changing_screens();
    test_fast_forward_on_a_slow_screen();
    test_hold_ups();
    if (failures > 0) {
        std::printf("%d failures\n", failures);
        return 1;
    }
    std::puts("dev_window_slow_screens: PASS");
    return 0;
}
