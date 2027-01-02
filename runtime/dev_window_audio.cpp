#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "dev_window_audio.hpp"
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace viewer_audio {

// What the game thread and the helper thread tell each other. Both own it, because the helper can still wait for an
// answer of Windows when the window is closed already.
struct OutputRequests {
    WAVEFORMATEX format{};
    IMMDeviceEnumerator* authored_devices = nullptr;

    std::mutex mutex; // for everything below; held for moments only, never while Windows is asked
    std::condition_variable news;
    bool is_wanted = false; // the game has no output
    bool has_default_changed = false;
    bool is_closing = false;
    std::wstring used_device;     // what the game plays on, empty without an output
    OpenOutput ready;             // open, but the game has not changed over to it yet
    HRESULT refusal = S_OK;       // why the wanted output did not open
    std::vector<OpenOutput> old;  // the game has left these
};

// Windows calls this from a thread of its own. It only leaves a note for the helper thread.
class DefaultOutputListener final : public IMMNotificationClient {
public:
    explicit DefaultOutputListener(std::shared_ptr<OutputRequests> shared) : requests(std::move(shared)) {}

    ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG left = --references;
        if (left == 0) {
            delete this;
        }
        return left;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
        if (id != __uuidof(IUnknown) && id != __uuidof(IMMNotificationClient)) {
            *object = nullptr;
            return E_NOINTERFACE;
        }
        *object = static_cast<IMMNotificationClient*>(this);
        AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override {
        if (flow == eRender && role == eMultimedia) {
            const std::lock_guard lock(requests->mutex);
            requests->has_default_changed = true;
            requests->news.notify_one();
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }

private:
    ~DefaultOutputListener() = default; // Release() deletes it
    std::atomic<ULONG> references{1};
    std::shared_ptr<OutputRequests> requests;
};

static std::wstring id_of(IMMDevice* device) {
    LPWSTR text = nullptr;
    if (FAILED(device->GetId(&text)) || !text) {
        return {};
    }
    std::wstring id = text;
    CoTaskMemFree(text);
    return id;
}

static HRESULT open_stream(IMMDevice* device, const WAVEFORMATEX& format, OpenOutput& output) {
    HRESULT hr = device->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr,
                                  reinterpret_cast<void**>(&output.client));
    if (FAILED(hr)) {
        return hr;
    }
    // Without NOPERSIST Windows remembers the volume that the player gave the game in the volume mixer.
    constexpr DWORD flags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    // 200 ms of endpoint capacity. Playback keeps only ~62 ms queued; the
    // headroom lets a late viewer update refill without failing the write.
    hr = output.client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 2000000, 0, &format, nullptr);
    if (FAILED(hr)) {
        return hr;
    }
    hr = output.client->GetBufferSize(&output.capacity);
    if (FAILED(hr)) {
        return hr;
    }
    hr = output.client->GetService(IID_PPV_ARGS(&output.render));
    if (FAILED(hr)) {
        return hr;
    }
    // The first start of a stream takes Windows up to 35 ms, a later one about 5. So the slow one happens here, with
    // nothing to play, and not in the game.
    hr = output.client->Start();
    return FAILED(hr) ? hr : output.client->Stop();
}

static void release(OpenOutput& output) {
    if (output.client) {
        output.client->Stop();
    }
    if (output.render) {
        output.render->Release();
    }
    if (output.client) {
        output.client->Release();
    }
    output = {};
}

// The helper thread. Windows wants a stream released by the thread that opened it, so the game hands them back.
class OutputOpener {
public:
    explicit OutputOpener(std::shared_ptr<OutputRequests> shared) : requests(std::move(shared)) {}

    void run() {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        std::unique_lock lock(requests->mutex);
        while (!requests->is_closing) {
            if (requests->is_wanted || requests->has_default_changed) {
                look_for_output(lock);
            } else if (!requests->old.empty()) {
                release_old(lock);
            } else {
                wait_for_news(lock);
            }
        }
        requests->old.push_back(std::exchange(requests->ready, {}));
        release_old(lock);
        lock.unlock();
        forget_devices();
        if (SUCCEEDED(com)) {
            CoUninitialize();
        }
    }

private:
    using Lock = std::unique_lock<std::mutex>;

    void wait_for_news(Lock& lock) {
        if (!was_refused) {
            requests->news.wait(lock);
        } else if (requests->news.wait_for(lock, std::chrono::seconds(5)) == std::cv_status::timeout) {
            requests->has_default_changed = true; // the new default may be free by now
        }
    }
    void release_old(Lock& lock) {
        std::vector<OpenOutput> old = std::exchange(requests->old, {});
        lock.unlock();
        for (OpenOutput& output : old) {
            release(output);
        }
        lock.lock();
    }
    // When the default has changed again in the meantime, run() comes back here before the game can take the output.
    void look_for_output(Lock& lock) {
        requests->has_default_changed = false;
        OpenOutput output = std::exchange(requests->ready, {});
        const std::wstring used = requests->used_device;
        lock.unlock();
        const HRESULT hr = open_default(used, output);
        lock.lock();

        was_refused = FAILED(hr) && !requests->used_device.empty(); // the game stays on the output it has
        if (output.client) {
            requests->ready = std::move(output);
            requests->refusal = S_OK;
            requests->is_wanted = false;
        } else if (FAILED(hr) && requests->is_wanted) {
            requests->refusal = hr;
            requests->is_wanted = false;
        }
    }
    // `output` is what we opened last, or empty. It stays when it is still the default.
    HRESULT open_default(const std::wstring& used, OpenOutput& output) {
        IMMDevice* device = nullptr;
        HRESULT hr = find_devices();
        if (SUCCEEDED(hr)) {
            hr = devices->GetDefaultAudioEndpoint(eRender, eMultimedia, &device);
        }
        if (FAILED(hr)) {
            release(output);
            return hr;
        }
        const std::wstring id = id_of(device);
        if (!output.client || output.device_id != id) {
            release(output);
            // Windows also announces changes that leave us with the same device, for example when the player has chosen
            // one for this game alone in the volume mixer.
            if (used.empty() || used != id) {
                hr = open_stream(device, requests->format, output);
                output.device_id = id;
            }
            if (FAILED(hr)) {
                release(output);
            }
        }
        device->Release();
        return hr;
    }
    HRESULT find_devices() {
        if (devices) {
            return S_OK;
        }
        if (requests->authored_devices) {
            devices = requests->authored_devices;
            devices->AddRef();
        } else {
            const HRESULT hr =
                CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&devices));
            if (FAILED(hr)) {
                return hr;
            }
        }
        listener = new DefaultOutputListener(requests);
        if (FAILED(devices->RegisterEndpointNotificationCallback(listener))) { // then we stay on this device
            listener->Release();
            listener = nullptr;
        }
        return S_OK;
    }
    void forget_devices() {
        if (listener) {
            devices->UnregisterEndpointNotificationCallback(listener);
            listener->Release();
        }
        if (devices) {
            devices->Release();
        }
    }

    std::shared_ptr<OutputRequests> requests;
    IMMDeviceEnumerator* devices = nullptr;
    DefaultOutputListener* listener = nullptr;
    bool was_refused = false; // the new default did not open
};

HRESULT WasapiOutput::open(const WAVEFORMATEX& format, UINT32& capacity) {
    if (!requests) {
        requests = std::make_shared<OutputRequests>();
        requests->format = format;
        requests->authored_devices = authored_devices;
        // Nobody waits for this thread: the window closes at once, even while Windows is still opening an output.
        std::thread([shared = requests] { OutputOpener(shared).run(); }).detach();
    }
    const std::lock_guard lock(requests->mutex);
    if (requests->ready.client) {
        if (output.client) {
            requests->old.push_back(output);
            requests->news.notify_one();
        }
        output = std::exchange(requests->ready, {});
        requests->used_device = output.device_id;
        capacity = output.capacity;
        return S_OK;
    }
    if (output.client) {
        return E_PENDING; // the default is this one again, so we stay
    }
    if (FAILED(requests->refusal)) {
        return std::exchange(requests->refusal, S_OK);
    }
    requests->is_wanted = true;
    requests->news.notify_one();
    return E_PENDING;
}
bool WasapiOutput::has_replacement() const {
    if (!requests) {
        return false;
    }
    const std::lock_guard lock(requests->mutex);
    return requests->ready.client != nullptr;
}
HRESULT WasapiOutput::padding(UINT32& frames) { return output.client->GetCurrentPadding(&frames); }
HRESULT WasapiOutput::write(const int16_t* stereo, UINT32 frames){
    BYTE* dest=nullptr;
    HRESULT hr=output.render->GetBuffer(frames,&dest);
    if(FAILED(hr))return hr;
    std::memcpy(dest,stereo,frames*2*sizeof(int16_t));
    return output.render->ReleaseBuffer(frames,0);
}
HRESULT WasapiOutput::start(){return output.client->Start();}
HRESULT WasapiOutput::clear(){
    HRESULT hr=output.client->Stop();
    return FAILED(hr)?hr:output.client->Reset();
}
void WasapiOutput::close() {
    if (!output.client) {
        return;
    }
    const std::lock_guard lock(requests->mutex);
    requests->old.push_back(std::exchange(output, {}));
    requests->used_device.clear();
    requests->news.notify_one();
}
WasapiOutput::~WasapiOutput() {
    close();
    if (requests) {
        const std::lock_guard lock(requests->mutex);
        requests->is_closing = true;
        requests->news.notify_one();
    }
}
} // namespace viewer_audio
