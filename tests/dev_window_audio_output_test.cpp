// The sound follows the default output of Windows: headphones plugged in while the game runs get the sound at once,
// not only after the next start. Windows can take more than a second to open an output; the game never waits for that.
// The devices and their list are authored, so no real sound device is opened.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "dev_window_audio.hpp"

#include <audioclient.h>
#include <mmdeviceapi.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <mutex>
#include <thread>
#include <vector>

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            std::fprintf(stderr, "audio output check failed at line %d: %s\n", __LINE__, #condition); \
            std::exit(1); \
        } \
    } while (0)

namespace {

constexpr UINT32 device_frames = 6545; // 200 ms

const std::thread::id game_thread = std::this_thread::get_id();

// These calls can take long, and Windows wants a stream released by the thread that opened it. So none of them may come
// from the game thread.
std::atomic<unsigned> slow_calls_of_the_game{0};
void note_slow_call() { slow_calls_of_the_game += std::this_thread::get_id() == game_thread ? 1u : 0u; }

// The authored objects live until the end of the test, so counting references is only for the balance at the end.
template <class Interface>
struct Authored : Interface {
    std::atomic<int> references{0};
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(++references); }
    ULONG STDMETHODCALLTYPE Release() override {
        note_slow_call();
        return static_cast<ULONG>(--references);
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void**) override { return E_NOINTERFACE; }
};

struct RenderClient : Authored<IAudioRenderClient> {
    std::vector<BYTE> samples = std::vector<BYTE>(device_frames * 4);
    std::atomic<UINT32> written{0};
    std::atomic<UINT32> queued{0};
    HRESULT STDMETHODCALLTYPE GetBuffer(UINT32, BYTE** data) override {
        *data = samples.data();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE ReleaseBuffer(UINT32 frames, DWORD) override {
        written += frames;
        queued += frames;
        return S_OK;
    }
};

struct AudioClient : Authored<IAudioClient> {
    RenderClient render;
    DWORD flags = 0;
    std::atomic<bool> running{false};
    std::atomic<unsigned> starts{0};
    std::atomic<bool> answers{true};            // false: Windows does not answer yet
    std::atomic<HRESULT> answer{S_OK};
    std::atomic<HRESULT> state{S_OK};           // of the open stream
    std::chrono::milliseconds answer_takes{0};
    std::atomic<unsigned> asked{0};
    HRESULT STDMETHODCALLTYPE Initialize(AUDCLNT_SHAREMODE, DWORD stream_flags, REFERENCE_TIME, REFERENCE_TIME,
                                         const WAVEFORMATEX*, LPCGUID) override {
        note_slow_call();
        ++asked;
        flags = stream_flags;
        std::this_thread::sleep_for(answer_takes);
        while (!answers) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return answer;
    }
    HRESULT STDMETHODCALLTYPE GetBufferSize(UINT32* frames) override {
        *frames = device_frames;
        return S_OK;
    }
    // The viewer asks every 4 ms, so that much has been played since.
    HRESULT STDMETHODCALLTYPE GetCurrentPadding(UINT32* frames) override {
        if (running) {
            render.queued -= std::min<UINT32>(render.queued, 131);
        }
        *frames = render.queued;
        return state;
    }
    HRESULT STDMETHODCALLTYPE GetService(REFIID, void** service) override {
        render.AddRef();
        *service = static_cast<IAudioRenderClient*>(&render);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Start() override {
        if (std::this_thread::get_id() == game_thread) { // the helper thread only tries it out
            running = true;
            ++starts;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Stop() override {
        running = false;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Reset() override {
        render.queued = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetStreamLatency(REFERENCE_TIME*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE IsFormatSupported(AUDCLNT_SHAREMODE, const WAVEFORMATEX*, WAVEFORMATEX**) override {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE GetMixFormat(WAVEFORMATEX**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetDevicePeriod(REFERENCE_TIME*, REFERENCE_TIME*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetEventHandle(HANDLE) override { return E_NOTIMPL; }
};

struct Device : Authored<IMMDevice> {
    const wchar_t* id;
    AudioClient client;
    explicit Device(const wchar_t* device_id) : id(device_id) {}
    HRESULT STDMETHODCALLTYPE Activate(REFIID, DWORD, PROPVARIANT*, void** object) override {
        note_slow_call();
        client.AddRef();
        *object = static_cast<IAudioClient*>(&client);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetId(LPWSTR* text) override {
        const size_t bytes = (std::wcslen(id) + 1) * sizeof(wchar_t);
        *text = static_cast<LPWSTR>(CoTaskMemAlloc(bytes));
        std::memcpy(*text, id, bytes);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OpenPropertyStore(DWORD, IPropertyStore**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetState(DWORD*) override { return E_NOTIMPL; }
};

struct DeviceList : Authored<IMMDeviceEnumerator> {
    std::atomic<Device*> default_output{nullptr};
    std::atomic<IMMNotificationClient*> listener{nullptr};
    HRESULT STDMETHODCALLTYPE GetDefaultAudioEndpoint(EDataFlow, ERole, IMMDevice** device) override {
        note_slow_call();
        Device* output = default_output;
        if (!output) {
            return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
        }
        output->AddRef();
        *device = output;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE RegisterEndpointNotificationCallback(IMMNotificationClient* client) override {
        client->AddRef();
        listener = client;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE UnregisterEndpointNotificationCallback(IMMNotificationClient* client) override {
        note_slow_call();
        CHECK(client == listener);
        listener = nullptr;
        client->Release();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE EnumAudioEndpoints(EDataFlow, DWORD, IMMDeviceCollection**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetDevice(LPCWSTR, IMMDevice**) override { return E_NOTIMPL; }

    // As Windows does it: the list first, then a call for each role.
    void change_default(Device* device) {
        default_output = device;
        for (const ERole role : {eConsole, eMultimedia, eCommunications}) {
            listener.load()->OnDefaultDeviceChanged(eRender, role, device ? device->id : nullptr);
        }
    }
};

struct TestClock {
    using duration = std::chrono::steady_clock::duration;
    using rep = duration::rep;
    using period = duration::period;
    using time_point = std::chrono::time_point<TestClock, duration>;
    static inline time_point current{std::chrono::seconds(100)};
    static time_point now() { return current; }
};
using Player = viewer_audio::Playback<viewer_audio::WasapiOutput, TestClock>;

unsigned mixed_sound(int16_t* stereo, unsigned) {
    constexpr unsigned frames = 131; // 4 ms
    std::fill(stereo, stereo + 2 * frames, int16_t{1000});
    return frames;
}

void run(Player& player, unsigned milliseconds) {
    constexpr unsigned poll_ms = 4;
    for (unsigned passed = 0; passed < milliseconds; passed += poll_ms) {
        TestClock::current += std::chrono::milliseconds(poll_ms);
        player.present(true);
    }
}

// The helper thread works in real time, so the game plays on until it is ready.
template <class Condition>
void run_until(Player& player, Condition condition) {
    const auto give_up = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (!condition()) {
        CHECK(std::chrono::steady_clock::now() < give_up);
        run(player, 4);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

template <class Condition>
void wait_for(Condition condition) {
    const auto give_up = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (!condition()) {
        CHECK(std::chrono::steady_clock::now() < give_up);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

// One game with its sound, and three outputs to choose from.
struct Outputs {
    Device speakers{L"speakers"};
    Device headphones{L"headphones"};
    Device television{L"television"};
    DeviceList devices;
    std::unique_ptr<viewer_audio::WasapiOutput> output;
    std::unique_ptr<Player> player;

    Outputs() {
        devices.default_output = &speakers;
        output = std::make_unique<viewer_audio::WasapiOutput>(&devices);
        player = std::make_unique<Player>(*output, viewer_audio::TempoTuning{});
    }
    void start() {
        player->enable(mixed_sound);
        run_until(*player, [&] { return speakers.client.running.load(); });
    }
    void close_window() {
        player.reset();
        output.reset();
    }
    // The helper thread has given everything back, also what it opened after the window was closed.
    ~Outputs() {
        close_window();
        wait_for([&] {
            int references = devices.references;
            for (const Device* device : {&speakers, &headphones, &television}) {
                references += device->references + device->client.references + device->client.render.references;
            }
            return references == 0 && !devices.listener;
        });
        CHECK(!speakers.client.running && !headphones.client.running && !television.client.running);
        CHECK(slow_calls_of_the_game == 0);
    }
};

// The longest time that one call kept the game waiting.
struct Stopwatch {
    std::chrono::duration<double, std::milli> longest{0};
    template <class Call>
    void time(Call call) {
        const auto before = std::chrono::steady_clock::now();
        call();
        const std::chrono::duration<double, std::milli> taken = std::chrono::steady_clock::now() - before;
        CHECK(taken < std::chrono::milliseconds(500)); // Windows takes 1500; the rest is for a busy test machine
        longest = std::max(longest, taken);
    }
    template <class Condition>
    void play_until(Player& player, Condition condition) {
        const auto give_up = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (!condition()) {
            CHECK(std::chrono::steady_clock::now() < give_up);
            time([&] { run(player, 4); });
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
};

// Windows takes 1.5 s for every answer: at the start, for headphones, for a television that refuses, and at the end.
void test_the_game_never_waits_for_windows() {
    Outputs game;
    for (Device* device : {&game.speakers, &game.headphones, &game.television}) {
        device->client.answer_takes = std::chrono::milliseconds(1500);
    }
    Stopwatch watch;
    watch.time([&] { game.player->enable(mixed_sound); });
    watch.play_until(*game.player, [&] { return game.speakers.client.running.load(); });

    game.devices.change_default(&game.headphones);
    watch.play_until(*game.player, [&] { return game.headphones.client.running.load(); });

    game.television.client.answer = AUDCLNT_E_DEVICE_IN_USE;
    game.devices.change_default(&game.television);
    const AudioClient& refusing = game.television.client;
    watch.play_until(*game.player, [&] { return refusing.asked == 1 && refusing.references == 0; });
    CHECK(game.headphones.client.running);

    game.devices.change_default(&game.speakers);
    watch.play_until(*game.player, [&] { return game.speakers.client.asked == 2; });
    watch.time([&] { game.close_window(); });
    std::printf("longest wait of the game: %.1f ms\n", watch.longest.count());
}

// Speakers, then headphones, then speakers again. A call that changes nothing for us must not interrupt the sound.
void test_the_sound_follows_the_default_output() {
    Outputs game;
    game.start();

    game.devices.change_default(&game.speakers); // the same one again
    run(*game.player, 100);
    CHECK(game.speakers.client.running && game.speakers.client.starts == 1);

    // The speakers play on until the headphones are open, and then to the end of their fade.
    game.headphones.client.answers = false;
    game.devices.change_default(&game.headphones);
    run_until(*game.player, [&] { return game.headphones.client.asked == 1; });
    const UINT32 written = game.speakers.client.render.written;
    run(*game.player, 1000);
    CHECK(game.speakers.client.running && game.speakers.client.render.written > written + 20000);
    game.headphones.client.answers = true;
    run_until(*game.player, [&] { return game.headphones.client.running.load(); });
    CHECK(game.speakers.client.render.queued == 0);
    wait_for([&] { return !game.speakers.client.running && game.speakers.client.references == 0; });

    game.devices.change_default(&game.speakers);
    run_until(*game.player, [&] { return game.speakers.client.running && !game.headphones.client.running; });

    game.devices.change_default(nullptr); // nothing left: the open device goes on until it reports an error itself
    run(*game.player, 100);
    CHECK(game.speakers.client.running);
}

// Only the newest default counts, however quickly it changes.
void test_two_changes_quickly() {
    Outputs game;
    game.start();
    game.headphones.client.answers = false;
    game.devices.change_default(&game.headphones);
    run_until(*game.player, [&] { return game.headphones.client.asked == 1; });
    game.devices.change_default(&game.television);
    game.headphones.client.answers = true;
    run_until(*game.player, [&] { return game.television.client.running.load(); });
    CHECK(game.headphones.client.starts == 0);

    // There and back: the television never stops.
    game.speakers.client.answers = false;
    game.devices.change_default(&game.speakers);
    run_until(*game.player, [&] { return game.speakers.client.asked == 2; });
    game.devices.change_default(&game.television);
    game.speakers.client.answers = true;
    wait_for([&] { return game.speakers.client.references == 0; });
    run(*game.player, 500);
    CHECK(game.television.client.running && game.television.client.starts == 1 && game.speakers.client.starts == 1);
}

// Another program has the headphones for itself: better the speakers than silence. The headphones are free later.
void test_the_new_default_refuses() {
    Outputs game;
    game.start();
    game.headphones.client.answer = AUDCLNT_E_DEVICE_IN_USE;
    game.devices.change_default(&game.headphones);
    const AudioClient& refusing = game.headphones.client;
    run_until(*game.player, [&] { return refusing.asked == 1 && refusing.references == 0; });
    const UINT32 written = game.speakers.client.render.written;
    run(*game.player, 1000);
    CHECK(game.speakers.client.running && game.speakers.client.starts == 1);
    CHECK(game.speakers.client.render.written > written + 20000);

    game.headphones.client.answer = S_OK;
    run_until(*game.player, [&] { return game.headphones.client.running.load(); });
}

// The cable of the headphones is pulled: silence until the speakers are open, then they play at once.
void test_the_open_output_is_gone() {
    Outputs game;
    game.start();
    game.devices.change_default(&game.headphones);
    run_until(*game.player, [&] { return game.headphones.client.running.load(); });

    game.speakers.client.answers = false;
    game.headphones.client.state = AUDCLNT_E_DEVICE_INVALIDATED;
    game.devices.change_default(&game.speakers);
    run_until(*game.player, [&] { return game.speakers.client.asked == 2; });
    run(*game.player, 3000);
    CHECK(game.speakers.client.starts == 1);
    game.speakers.client.answers = true;
    run_until(*game.player, [&] { return game.speakers.client.running.load(); });
    CHECK(game.speakers.client.asked == 2);
}

// The window closes while Windows is still opening an output. ~Outputs checks that the late answer is given back.
void test_close_while_opening() {
    for (const bool is_first_output : {true, false}) {
        Outputs game;
        Device& opening = is_first_output ? game.speakers : game.headphones;
        if (!is_first_output) {
            game.start();
        }
        opening.client.answers = false;
        if (is_first_output) {
            game.player->enable(mixed_sound);
        } else {
            game.devices.change_default(&opening);
        }
        wait_for([&] { return opening.client.asked == 1; });
        game.close_window();
        CHECK(opening.client.references == 1);
        opening.client.answers = true;
    }
}

// The volume mixer of Windows is the only volume control of the game, so its setting has to last.
void test_windows_remembers_the_volume() {
    Outputs game;
    game.start();
    CHECK((game.speakers.client.flags & AUDCLNT_STREAMFLAGS_NOPERSIST) == 0);
    CHECK((game.speakers.client.flags & AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM) != 0); // any sample rate and speaker layout
}

} // namespace

int main() {
    test_the_game_never_waits_for_windows();
    test_the_sound_follows_the_default_output();
    test_two_changes_quickly();
    test_the_new_default_refuses();
    test_the_open_output_is_gone();
    test_close_while_opening();
    test_windows_remembers_the_volume();
    std::puts("dev_window_audio_output: PASS");
    return 0;
}
