// What a listener hears when the sound is interrupted: focus loss, fast-forward, a loaded state, a device that goes away
// and a viewer that is held up. The game plays one steady tone, so every click, gap or delay in what the authored speaker
// plays comes from our own code. No sound device is used.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "dev_window_audio.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

int failures = 0;

void check(bool passed, const char* what) {
    if (!passed) {
        ++failures;
        std::printf("FAIL %s\n", what);
    }
}

constexpr double sample_rate = 32728.0;
constexpr double tone_hz = 440.0;
constexpr double tone_height = 12000.0;
constexpr double pi = 3.14159265358979323846;
constexpr unsigned poll_ms = 4;                 // how often the viewer looks after the sound
constexpr unsigned ring_frames = 8192;          // what the game's mixer keeps for us
constexpr unsigned samples_in_a_picture = 547;  // the game mixes one picture at a time
// The tone itself moves at most 1013 from one sample to the next. More than this is heard as a click.
constexpr int click_step = 1600;

struct TestClock {
    using duration = std::chrono::steady_clock::duration;
    using rep = duration::rep;
    using period = duration::period;
    using time_point = std::chrono::time_point<TestClock, duration>;
    static inline time_point current{std::chrono::seconds(100)};
    static time_point now() { return current; }
};

// Plays what it was given and remembers every sample, also the silence while it has nothing to play.
struct Speaker {
    std::vector<int16_t> queue; // left channel
    std::vector<int16_t> heard;
    HRESULT open_result = S_OK;
    HRESULT state = S_OK;
    std::chrono::milliseconds open_takes{0};
    TestClock::time_point open_at{}; // a helper thread opens the device until then
    unsigned opens = 0;
    unsigned changes = 0;
    bool running = false;
    bool other_is_ready = false; // the new default output is open and waits

    HRESULT open(const WAVEFORMATEX& format, UINT32& capacity) {
        if (TestClock::current < open_at) {
            return E_PENDING;
        }
        if (other_is_ready) {
            check(queue.empty(), "the old output has played everything");
            other_is_ready = running = false;
            ++changes;
        }
        ++opens;
        TestClock::current += open_takes;
        capacity = format.nSamplesPerSec / 5;
        return open_result;
    }
    bool has_replacement() const { return other_is_ready; }
    HRESULT padding(UINT32& frames) {
        frames = static_cast<UINT32>(queue.size());
        return state;
    }
    HRESULT write(const int16_t* stereo, UINT32 frames) {
        for (UINT32 frame = 0; frame < frames; ++frame) {
            queue.push_back(stereo[2 * frame]);
        }
        return state;
    }
    HRESULT start() {
        running = true;
        return state;
    }
    HRESULT clear() {
        running = false;
        queue.clear();
        return state;
    }
    void close() {
        running = false;
        queue.clear();
    }
    void let_time_pass(unsigned frames) {
        const size_t played = running ? std::min<size_t>(frames, queue.size()) : 0;
        heard.insert(heard.end(), queue.begin(), queue.begin() + static_cast<std::ptrdiff_t>(played));
        heard.insert(heard.end(), frames - played, int16_t{0});
        queue.erase(queue.begin(), queue.begin() + static_cast<std::ptrdiff_t>(played));
    }
};

// The game's mixer: a tone in a ring that keeps the newest samples.
std::vector<int16_t> ring;
double tone_angle = 0;

void mix(unsigned frames) {
    for (unsigned frame = 0; frame < frames; ++frame) {
        ring.push_back(static_cast<int16_t>(std::lround(tone_height * std::sin(tone_angle))));
        tone_angle += 2 * pi * tone_hz / sample_rate;
    }
    if (ring.size() > ring_frames) {
        ring.erase(ring.begin(), ring.end() - ring_frames);
    }
}

unsigned read_ring(int16_t* stereo, unsigned capacity) {
    const unsigned count = std::min(capacity, static_cast<unsigned>(ring.size()));
    for (unsigned frame = 0; frame < count; ++frame) {
        stereo[2 * frame] = ring[frame];
        stereo[2 * frame + 1] = ring[frame];
    }
    ring.erase(ring.begin(), ring.begin() + count);
    return count;
}

struct Session {
    Speaker speaker;
    viewer_audio::Playback<Speaker, TestClock> player{speaker, viewer_audio::TempoTuning{}};
    double game_samples = 0;
    double speaker_samples = 0;
    double speaker_speed = 1.0;
    std::vector<double> tempos;

    Session() {
        ring.clear();
        tone_angle = 0;
        player.enable(read_ring);
    }
    void pass_time(unsigned milliseconds) {
        TestClock::current += std::chrono::milliseconds(milliseconds);
        speaker_samples += speaker_speed * sample_rate * milliseconds / 1000.0;
        const auto whole = static_cast<unsigned>(speaker_samples);
        speaker_samples -= whole;
        speaker.let_time_pass(whole);
    }
    // The game and the viewer run. `speed`: 3 is fast-forward.
    void run(unsigned milliseconds, bool audible = true, double speed = 1.0) {
        for (unsigned passed = 0; passed < milliseconds; passed += poll_ms) {
            pass_time(poll_ms);
            game_samples += speed * sample_rate * poll_ms / 1000.0;
            while (game_samples >= samples_in_a_picture) {
                mix(samples_in_a_picture);
                game_samples -= samples_in_a_picture;
            }
            player.present(audible);
            tempos.push_back(player.governor().tempo());
        }
    }
    // One long step: the game, the viewer and the polling all wait, only the speaker goes on.
    void hold_up(unsigned milliseconds) { pass_time(milliseconds); }
    void forget_history() {
        speaker.heard.clear();
        tempos.clear();
    }
};

struct Report {
    unsigned clicks = 0;
    int largest_step = 0;
    double longest_gap_ms = 0;
};

Report listen(const std::vector<int16_t>& heard) {
    Report report;
    size_t quiet = 0;
    size_t longest_quiet = 0;
    for (size_t i = 1; i < heard.size(); ++i) {
        const int step = std::abs(heard[i] - heard[i - 1]);
        report.largest_step = std::max(report.largest_step, step);
        report.clicks += step > click_step ? 1 : 0;
        quiet = std::abs(heard[i]) < 100 ? quiet + 1 : 0;
        longest_quiet = std::max(longest_quiet, quiet);
    }
    report.longest_gap_ms = 1000.0 * static_cast<double>(longest_quiet) / sample_rate;
    return report;
}

Report worse(const Report& one, const Report& other) {
    return {one.clicks + other.clicks, std::max(one.largest_step, other.largest_step),
            std::max(one.longest_gap_ms, other.longest_gap_ms)};
}

void print(const char* name, const Report& report) {
    std::printf("%-28s clicks %u, largest step %d, longest silence %.0f ms\n", name, report.clicks,
                report.largest_step, report.longest_gap_ms);
}

Report print(const char* name, const Session& session) {
    const Report report = listen(session.speaker.heard);
    print(name, report);
    return report;
}

void test_start_without_a_click() {
    Session session;
    session.run(2000);
    const Report report = print("start", session);
    check(report.clicks == 0, "the first sound fades in");
    check(report.longest_gap_ms < 250, "sound soon after the start");
}

// A cut is only heard as a click where the wave is not at zero, so the same thing happens at several moments of the wave.
constexpr unsigned moments = 8;
constexpr unsigned moment_ms(unsigned moment) { return 2000 + moment * poll_ms; }

// Focus loss, minimising, a menu and the fast-forward key all end in suspend().
void test_silence_without_a_click() {
    for (const unsigned pause_ms : {20u, 60u, 1000u}) {
        Report worst;
        for (unsigned moment = 0; moment < moments; ++moment) {
            Session session;
            session.run(moment_ms(moment));
            session.forget_history();
            session.run(pause_ms, false);
            session.run(2000);
            worst = worse(worst, listen(session.speaker.heard));
            check(session.speaker.running, "the device plays again");
        }
        print("focus lost and back", worst);
        check(worst.clicks == 0, "focus loss ends the sound with a fade");
        check(worst.longest_gap_ms < pause_ms + 200, "the sound is back soon after the focus");
    }
}

// The game is loading: it mixes nothing for a while and the sound may be fading already when the focus goes.
void test_focus_lost_while_loading() {
    unsigned clicks = 0;
    for (unsigned loading_ms = 0; loading_ms <= 300; loading_ms += poll_ms) {
        Session session;
        session.run(1000);
        session.forget_history();
        session.run(loading_ms, true, 0);
        session.run(200, false);
        session.run(500);
        clicks += listen(session.speaker.heard).clicks;
    }
    check(clicks == 0, "focus loss never cuts a fade");
}

void test_a_menu_stops_the_viewer() {
    Report worst;
    for (unsigned moment = 0; moment < moments; ++moment) {
        Session session;
        session.run(moment_ms(moment));
        session.forget_history();
        session.player.suspend(); // the menu bar opens; nobody polls until it closes
        session.hold_up(3000);
        session.run(2000);
        worst = worse(worst, listen(session.speaker.heard));
    }
    print("menu open for 3 s", worst);
    check(worst.clicks == 0, "a menu ends the sound with a fade");
    check(worst.longest_gap_ms < 3200, "the sound is back after the menu");
}

void test_the_device_stops_in_the_background() {
    Session session;
    session.run(2000);
    session.run(500, false);
    check(!session.speaker.running, "nothing runs on in the background");
}

void test_fast_forward() {
    Session session;
    session.run(2000);
    session.forget_history();
    session.run(1500, false, 3.0);
    session.run(2000);
    Report report = print("fast-forward for 1.5 s", session);
    check(report.clicks == 0, "fast-forward ends and starts the sound with a fade");
    check(report.longest_gap_ms < 1700, "the sound is back after fast-forward");

    // Tapped faster than the sound comes back.
    session.forget_history();
    for (int tap = 0; tap < 10; ++tap) {
        session.run(80, false, 3.0);
        session.run(240);
    }
    session.run(1000);
    report = print("ten short fast-forwards", session);
    check(report.clicks == 0, "tapping fast-forward never clicks");
}

// The mixer starts a different wave with an empty ring, while we still hold some of the old one.
void test_loaded_state() {
    Report worst;
    for (unsigned moment = 0; moment < moments; ++moment) {
        Session session;
        session.run(moment_ms(moment));
        session.forget_history();
        ring.clear();
        tone_angle += pi / 2;
        session.player.suspend(); // dev_window_snapshot_loaded
        session.run(2000);
        worst = worse(worst, listen(session.speaker.heard));
    }
    print("state loaded", worst);
    check(worst.clicks == 0, "a loaded state joins the sounds with a fade");
    check(worst.longest_gap_ms < 200, "the sound of the loaded state follows soon");
}

// The viewer hangs. The device plays what it has (about 60 ms) and can then only fall silent; the way back is ours.
void test_held_up() {
    for (const unsigned hitch_ms : {50u, 200u, 2000u}) {
        Session session;
        session.run(3000);
        session.forget_history();
        session.hold_up(hitch_ms);
        const size_t end_of_hitch = session.speaker.heard.size();
        session.run(3000);
        char name[40];
        std::snprintf(name, sizeof(name), "held up for %u ms", hitch_ms);
        const Report report = print(name, session);
        const double slowest = *std::min_element(session.tempos.begin(), session.tempos.end());
        std::printf("    slowest tempo afterwards %.3f\n", slowest);
        check(report.clicks <= (hitch_ms > 60 ? 1u : 0u), "at most the device itself falling silent");
        const std::vector<int16_t> after(session.speaker.heard.begin() + static_cast<std::ptrdiff_t>(end_of_hitch),
                                         session.speaker.heard.end());
        check(listen(after).clicks == 0, "the sound comes back with a fade");
        check(report.longest_gap_ms < hitch_ms + 100, "the sound is back soon after a hitch");
        check(slowest > 0.85, "the sound after a hitch is not slowed down");
        check(session.player.retained() < session.player.target_frames() * 3 / 2, "no delay is left behind");
    }
}

void test_device_goes_away() {
    Session session;
    session.run(2000);
    session.speaker.state = AUDCLNT_E_DEVICE_INVALIDATED;
    session.run(100);
    session.speaker.state = S_OK;
    session.speaker.open_result = HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    session.run(5000);
    check(session.speaker.opens >= 5 && session.speaker.opens <= 8, "a missing device is looked for once a second");
    session.speaker.open_result = S_OK;
    session.run(1100);
    session.forget_history();
    session.run(2000);
    const Report report = print("another device", session);
    check(report.clicks == 0 && report.longest_gap_ms < 200, "the new device plays");
}

// Headphones are plugged in: the old output plays until the new one is open, then the sound goes on over there.
void test_another_default_output() {
    Report worst;
    double slowest = 1;
    for (unsigned moment = 0; moment < moments; ++moment) {
        Session session;
        session.run(moment_ms(moment));
        session.forget_history();
        session.speaker.other_is_ready = true;
        session.run(3000);
        worst = worse(worst, listen(session.speaker.heard));
        slowest = std::min(slowest, *std::min_element(session.tempos.begin(), session.tempos.end()));
        check(session.speaker.changes == 1 && session.speaker.running, "the new output plays");
        check(session.player.retained() < session.player.target_frames() * 3 / 2, "no delay is left behind");
        check(session.player.stats().drops == 0, "nothing of the sound is skipped");
    }
    print("another default output", worst);
    std::printf("    slowest tempo afterwards %.3f\n", slowest);
    check(worst.clicks == 0, "the change of the output has a fade on both sides");
    check(worst.longest_gap_ms < 50, "the change of the output is short");
    check(slowest > 0.9, "the change of the output does not slow the sound down");
}

// The default changes and changes back at once, while the old output already plays its fade.
void test_default_output_changes_back() {
    Session session;
    session.run(2000);
    session.forget_history();
    session.speaker.other_is_ready = true;
    session.run(20);
    session.speaker.other_is_ready = false;
    session.run(2000);
    Report report = print("default changes back", session);
    check(session.speaker.changes == 0 && report.clicks == 0, "we stay on the old output without a click");
    check(report.longest_gap_ms < 50, "and the sound goes on");

    session.forget_history();
    session.speaker.other_is_ready = true;
    session.run(2000);
    report = print("and changes again", session);
    check(session.speaker.changes == 1 && report.clicks == 0, "a later change has its fade too");
}

// The old output is gone and Windows needs 1.5 s for the new one. The game goes on; its sound of that time is dropped.
void test_silence_until_the_output_is_open() {
    Session session;
    session.run(2000);
    session.forget_history();
    session.speaker.state = AUDCLNT_E_DEVICE_INVALIDATED;
    session.run(poll_ms);
    session.speaker.state = S_OK;
    session.speaker.open_at = TestClock::current + std::chrono::milliseconds(1500);
    session.run(1500);
    session.forget_history();
    session.run(2000);
    const Report report = print("new output after 1.5 s", session);
    const double slowest = *std::min_element(session.tempos.begin(), session.tempos.end());
    const double fastest = *std::max_element(session.tempos.begin(), session.tempos.end());
    std::printf("    tempo afterwards %.3f to %.3f\n", slowest, fastest);
    check(report.clicks == 0 && report.longest_gap_ms < 200, "the sound fades in soon after the output is open");
    check(slowest > 0.9 && fastest < 1.1, "the silence does not count as slow or fast play");
    check(session.player.retained() < session.player.target_frames() * 3 / 2, "no old sound is played");
}

// Another program can hold the device when the game starts. That passes.
void test_device_is_busy_at_first() {
    for (const HRESULT reason : {AUDCLNT_E_DEVICE_IN_USE, AUDCLNT_E_SERVICE_NOT_RUNNING}) {
        Session session;
        session.speaker.open_result = reason;
        session.player.close();
        session.player.enable(read_ring);
        session.run(3000);
        session.speaker.open_result = S_OK;
        session.run(2000);
        session.forget_history();
        session.run(1000);
        check(print("busy device is free again", session).longest_gap_ms < 5, "a busy device is tried again");
    }
}

// Windows can take most of a second to say that another program has the device, and the game waits for the answer.
void test_asking_a_busy_device_does_not_hold_up_the_game() {
    constexpr unsigned answer_ms = 700;
    constexpr unsigned game_ms = 60000;
    Session session;
    session.run(2000);
    session.speaker.state = AUDCLNT_E_DEVICE_INVALIDATED;
    session.speaker.open_result = AUDCLNT_E_DEVICE_IN_USE;
    session.speaker.open_takes = std::chrono::milliseconds(answer_ms);
    session.speaker.opens = 0;
    session.run(game_ms);
    std::printf("%-28s asked %u times in a minute\n", "busy device answers slowly", session.speaker.opens);
    check(session.speaker.opens >= 2, "a busy device is tried again");
    check(session.speaker.opens * answer_ms < game_ms / 10, "asking a busy device does not hold up the game");

    session.speaker.state = S_OK;
    session.speaker.open_result = S_OK;
    session.run(20000);
    session.forget_history();
    session.run(1000);
    check(listen(session.speaker.heard).longest_gap_ms < 5, "the sound is back when the device is free");
}

// The computer sleeps for an hour while the game waits for the answer. That is no reason to wait for a day.
void test_the_computer_sleeps_while_asking() {
    Session session;
    session.run(2000);
    session.speaker.state = AUDCLNT_E_DEVICE_INVALIDATED;
    session.speaker.open_result = AUDCLNT_E_DEVICE_IN_USE;
    session.speaker.open_takes = std::chrono::hours(1);
    session.speaker.opens = 0;
    session.run(1100);
    check(session.speaker.opens == 1, "the output is asked once before the sleep");

    session.speaker.state = S_OK;
    session.speaker.open_result = S_OK;
    session.speaker.open_takes = std::chrono::milliseconds(0);
    session.run(16000);
    session.forget_history();
    session.run(1000);
    check(print("asleep for an hour", session).longest_gap_ms < 5, "the sound is back soon after a sleep");
}

// The clock of a sound card is never quite ours. Two minutes with 0.2 % too much or too little.
void test_clocks_apart() {
    for (const double speed : {0.998, 1.002}) {
        Session session;
        session.speaker_speed = speed;
        session.run(3000);
        session.forget_history();
        session.run(120000);
        const Report report = print("two minutes, clocks apart", session);
        check(report.clicks == 0 && report.longest_gap_ms < 5, "no gap and no click");
        check(session.player.stats().drops == 0 && session.player.stats().fades == 0, "nothing skipped");
        check(session.player.retained() < session.player.target_frames() * 3 / 2, "the delay does not grow");
    }
}

} // namespace

int main() {
    test_start_without_a_click();
    test_silence_without_a_click();
    test_focus_lost_while_loading();
    test_a_menu_stops_the_viewer();
    test_the_device_stops_in_the_background();
    test_fast_forward();
    test_loaded_state();
    test_held_up();
    test_device_goes_away();
    test_another_default_output();
    test_default_output_changes_back();
    test_silence_until_the_output_is_open();
    test_device_is_busy_at_first();
    test_asking_a_busy_device_does_not_hold_up_the_game();
    test_the_computer_sleeps_while_asking();
    test_clocks_apart();
    if (failures > 0) {
        return 1;
    }
    std::puts("dev_window_sound_cuts: PASS");
    return 0;
}
