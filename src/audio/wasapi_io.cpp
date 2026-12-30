#include "audio/wasapi_io.h"
#include "dsp/dsp_common.h"

#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <algorithm>
#include <cstring>

namespace mc {

namespace {

const GUID kSubFloatGuid = {0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};

void ensureCom() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
}

std::wstring deviceFriendlyName(IMMDevice* dev) {
    IPropertyStore* ps = nullptr;
    std::wstring name = L"(unknown)";
    if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &ps)) && ps) {
        PROPVARIANT pv;
        PropVariantInit(&pv);
        if (SUCCEEDED(ps->GetValue(PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR && pv.pwszVal) {
            name = pv.pwszVal;
        }
        PropVariantClear(&pv);
        ps->Release();
    }
    return name;
}

} // namespace

std::vector<AudioDeviceInfo> enumerateDevices(bool capture) {
    ensureCom();
    std::vector<AudioDeviceInfo> result;
    IMMDeviceEnumerator* en = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&en))) || !en) {
        return result;
    }
    std::wstring defId;
    IMMDevice* def = nullptr;
    if (SUCCEEDED(en->GetDefaultAudioEndpoint(capture ? eCapture : eRender, eConsole, &def)) && def) {
        LPWSTR id = nullptr;
        if (SUCCEEDED(def->GetId(&id)) && id) {
            defId = id;
            CoTaskMemFree(id);
        }
        def->Release();
    }
    IMMDeviceCollection* col = nullptr;
    if (SUCCEEDED(en->EnumAudioEndpoints(capture ? eCapture : eRender, DEVICE_STATE_ACTIVE, &col)) && col) {
        UINT count = 0;
        col->GetCount(&count);
        for (UINT i = 0; i < count; ++i) {
            IMMDevice* d = nullptr;
            if (FAILED(col->Item(i, &d)) || !d) continue;
            AudioDeviceInfo info;
            LPWSTR id = nullptr;
            if (SUCCEEDED(d->GetId(&id)) && id) {
                info.id = id;
                CoTaskMemFree(id);
            }
            info.name = deviceFriendlyName(d);
            info.isDefault = !defId.empty() && info.id == defId;
            result.push_back(info);
            d->Release();
        }
        col->Release();
    }
    en->Release();
    return result;
}

std::wstring defaultDeviceId(bool capture) {
    ensureCom();
    std::wstring result;
    IMMDeviceEnumerator* en = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&en))) || !en) {
        return result;
    }
    IMMDevice* def = nullptr;
    if (SUCCEEDED(en->GetDefaultAudioEndpoint(capture ? eCapture : eRender, eConsole, &def)) && def) {
        LPWSTR id = nullptr;
        if (SUCCEEDED(def->GetId(&id)) && id) {
            result = id;
            CoTaskMemFree(id);
        }
        def->Release();
    }
    en->Release();
    return result;
}

// ---------------- CaptureStream ----------------

CaptureStream::CaptureStream() = default;

CaptureStream::~CaptureStream() { close(); }

bool CaptureStream::open(const std::wstring& deviceId, std::wstring& err) {
    close();
    ensureCom();
    event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!event_) { err = L"CreateEvent failed"; return false; }

    IMMDeviceEnumerator* en = nullptr;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&en));
    if (FAILED(hr) || !en) { err = L"MMDeviceEnumerator failed"; close(); return false; }

    if (!deviceId.empty()) {
        hr = en->GetDevice(deviceId.c_str(), &device_);
    } else {
        hr = en->GetDefaultAudioEndpoint(eCapture, eConsole, &device_);
    }
    en->Release();
    if (FAILED(hr) || !device_) { err = L"capture device not found"; close(); return false; }

    hr = device_->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client_));
    if (FAILED(hr) || !client_) { err = L"IAudioClient activate failed"; close(); return false; }

    WAVEFORMATEX req{};
    req.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    req.nChannels = 1;
    req.nSamplesPerSec = kSampleRate;
    req.wBitsPerSample = 32;
    req.nBlockAlign = static_cast<WORD>(req.nChannels * req.wBitsPerSample / 8);
    req.nAvgBytesPerSec = req.nSamplesPerSec * req.nBlockAlign;
    req.cbSize = 0;

    DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 0, 0, &req, nullptr);
    if (SUCCEEDED(hr)) {
        converted_ = true;
        deviceRate_ = kSampleRate;
        deviceChannels_ = 1;
        deviceBits_ = 32;
        isFloat_ = true;
    } else {
        WAVEFORMATEX* mix = nullptr;
        hr = client_->GetMixFormat(&mix);
        if (FAILED(hr) || !mix) { err = L"GetMixFormat failed"; close(); return false; }
        WAVEFORMATEX copy = *mix;
        deviceRate_ = static_cast<int>(mix->nSamplesPerSec);
        deviceChannels_ = mix->nChannels;
        deviceBits_ = mix->wBitsPerSample;
        isFloat_ = mix->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
        if (mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE && mix->cbSize >= 22) {
            const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(mix);
            isFloat_ = IsEqualGUID(ext->SubFormat, kSubFloatGuid) != 0;
        }
        CoTaskMemFree(mix);
        converted_ = false;
        hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 0, 0, &copy, nullptr);
        if (FAILED(hr)) { err = L"IAudioClient Initialize failed"; close(); return false; }
    }

    hr = client_->SetEventHandle(event_);
    if (FAILED(hr)) { err = L"SetEventHandle failed"; close(); return false; }
    hr = client_->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(&capture_));
    if (FAILED(hr) || !capture_) { err = L"GetService capture failed"; close(); return false; }
    return true;
}

bool CaptureStream::start(std::wstring& err) {
    if (!client_) { err = L"capture stream not open"; return false; }
    HRESULT hr = client_->Start();
    if (FAILED(hr)) { err = L"capture Start failed"; return false; }
    started_ = true;
    return true;
}

void CaptureStream::stop() {
    if (client_ && started_) {
        client_->Stop();
        started_ = false;
    }
}

void CaptureStream::close() {
    if (client_) {
        if (started_) client_->Stop();
        client_->Release();
        client_ = nullptr;
    }
    if (capture_) { capture_->Release(); capture_ = nullptr; }
    if (device_) { device_->Release(); device_ = nullptr; }
    if (event_) { CloseHandle(event_); event_ = nullptr; }
    started_ = false;
    havePrev_ = false;
    resamplePos_ = 0.0;
    resamplePrev_ = 0.0f;
}

void CaptureStream::convertPacket(const BYTE* data, UINT32 frames, DWORD flags, std::vector<float>& out) {
    if (frames == 0) return;
    bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
    if (converted_) {
        size_t base = out.size();
        out.resize(base + frames);
        if (silent) {
            memset(out.data() + base, 0, sizeof(float) * frames);
        } else {
            memcpy(out.data() + base, data, sizeof(float) * frames);
        }
        return;
    }

    // Decode to mono float at device rate.
    monoScratch_.resize(frames);
    if (silent || !data) {
        memset(monoScratch_.data(), 0, sizeof(float) * frames);
    } else {
        int bytesPerSample = deviceBits_ / 8;
        int ch = std::max(1, deviceChannels_);
        const BYTE* p = data;
        for (UINT32 f = 0; f < frames; ++f) {
            float sum = 0.0f;
            for (int c = 0; c < ch; ++c) {
                const BYTE* s = p + (static_cast<size_t>(f) * ch + c) * bytesPerSample;
                float v = 0.0f;
                if (isFloat_ && deviceBits_ == 32) {
                    memcpy(&v, s, 4);
                } else if (isFloat_ && deviceBits_ == 64) {
                    double d;
                    memcpy(&d, s, 8);
                    v = static_cast<float>(d);
                } else if (deviceBits_ == 16) {
                    int16_t iv;
                    memcpy(&iv, s, 2);
                    v = static_cast<float>(iv) / 32768.0f;
                } else if (deviceBits_ == 24) {
                    int32_t iv = s[0] | (s[1] << 8) | (s[2] << 16);
                    if (iv & 0x800000) iv |= ~0xFFFFFF;
                    v = static_cast<float>(iv) / 8388608.0f;
                } else if (deviceBits_ == 32) {
                    int32_t iv;
                    memcpy(&iv, s, 4);
                    v = static_cast<float>(static_cast<double>(iv) / 2147483648.0);
                }
                sum += v;
            }
            monoScratch_[f] = sum / static_cast<float>(ch);
        }
    }

    if (deviceRate_ == kSampleRate) {
        size_t base = out.size();
        out.resize(base + frames);
        memcpy(out.data() + base, monoScratch_.data(), sizeof(float) * frames);
        return;
    }

    // Linear interpolation fallback for devices whose mix format is not 48 kHz.
    double step = static_cast<double>(deviceRate_) / static_cast<double>(kSampleRate);
    for (UINT32 i = 0; i < frames; ++i) {
        float cur = monoScratch_[i];
        if (!havePrev_) {
            resamplePrev_ = cur;
            havePrev_ = true;
            resamplePos_ = 0.0;
        }
        while (resamplePos_ < 1.0) {
            float v = resamplePrev_ + (cur - resamplePrev_) * static_cast<float>(resamplePos_);
            out.push_back(v);
            resamplePos_ += step;
        }
        resamplePos_ -= 1.0;
        resamplePrev_ = cur;
    }
}

int CaptureStream::read(std::vector<float>& out, DWORD timeoutMs, std::wstring& err) {
    if (!capture_ || !started_) { err = L"capture not started"; return -1; }
    DWORD w = WaitForSingleObject(event_, timeoutMs);
    if (w == WAIT_TIMEOUT) return 0;
    if (w != WAIT_OBJECT_0) { err = L"capture wait failed"; return -1; }
    size_t before = out.size();
    UINT32 packetFrames = 0;
    while (true) {
        HRESULT hr = capture_->GetNextPacketSize(&packetFrames);
        if (FAILED(hr)) { err = L"GetNextPacketSize failed"; return -1; }
        if (packetFrames == 0) break;
        BYTE* data = nullptr;
        UINT32 frames = 0;
        DWORD flags = 0;
        hr = capture_->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
        if (FAILED(hr)) { err = L"capture GetBuffer failed"; return -1; }
        convertPacket(data, frames, flags, out);
        capture_->ReleaseBuffer(frames);
    }
    return static_cast<int>(out.size() - before);
}

// ---------------- RenderStream ----------------

RenderStream::RenderStream() {
    ring_.assign(kRingSize, 0.0f);
}

RenderStream::~RenderStream() { close(); }

bool RenderStream::open(const std::wstring& deviceId, std::wstring& err) {
    close();
    ensureCom();
    event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!event_) { err = L"CreateEvent failed"; return false; }

    IMMDeviceEnumerator* en = nullptr;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&en));
    if (FAILED(hr) || !en) { err = L"MMDeviceEnumerator failed"; close(); return false; }
    if (!deviceId.empty()) hr = en->GetDevice(deviceId.c_str(), &device_);
    else hr = en->GetDefaultAudioEndpoint(eRender, eConsole, &device_);
    en->Release();
    if (FAILED(hr) || !device_) { err = L"render device not found"; close(); return false; }

    hr = device_->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client_));
    if (FAILED(hr) || !client_) { err = L"IAudioClient activate failed"; close(); return false; }

    WAVEFORMATEX req{};
    req.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    req.nChannels = 2;
    req.nSamplesPerSec = kSampleRate;
    req.wBitsPerSample = 32;
    req.nBlockAlign = static_cast<WORD>(req.nChannels * req.wBitsPerSample / 8);
    req.nAvgBytesPerSec = req.nSamplesPerSec * req.nBlockAlign;
    DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 0, 0, &req, nullptr);
    if (SUCCEEDED(hr)) {
        converted_ = true;
        rate_ = kSampleRate;
        channels_ = 2;
        bits_ = 32;
        isFloat_ = true;
    } else {
        WAVEFORMATEX* mix = nullptr;
        hr = client_->GetMixFormat(&mix);
        if (FAILED(hr) || !mix) { err = L"GetMixFormat failed"; close(); return false; }
        WAVEFORMATEX copy = *mix;
        rate_ = static_cast<int>(mix->nSamplesPerSec);
        channels_ = mix->nChannels;
        bits_ = mix->wBitsPerSample;
        isFloat_ = mix->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
        if (mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE && mix->cbSize >= 22) {
            const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(mix);
            isFloat_ = IsEqualGUID(ext->SubFormat, kSubFloatGuid) != 0;
        }
        CoTaskMemFree(mix);
        converted_ = false;
        hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 0, 0, &copy, nullptr);
        if (FAILED(hr)) { err = L"IAudioClient Initialize failed"; close(); return false; }
    }
    hr = client_->SetEventHandle(event_);
    if (FAILED(hr)) { err = L"SetEventHandle failed"; close(); return false; }
    hr = client_->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(&render_));
    if (FAILED(hr) || !render_) { err = L"GetService render failed"; close(); return false; }
    writePos_.store(0);
    readPos_.store(0);
    underruns_.store(0);
    return true;
}

uint32_t RenderStream::ringAvailable() const {
    uint32_t w = writePos_.load(std::memory_order_acquire);
    uint32_t r = readPos_.load(std::memory_order_relaxed);
    return w - r;
}

float RenderStream::ringPop() {
    uint32_t r = readPos_.load(std::memory_order_relaxed);
    uint32_t w = writePos_.load(std::memory_order_acquire);
    if (r == w) {
        underruns_.fetch_add(1, std::memory_order_relaxed);
        return 0.0f;
    }
    float v = ring_[r & (kRingSize - 1)];
    readPos_.store(r + 1, std::memory_order_release);
    return v;
}

void RenderStream::pushMono48(const float* samples, int n) {
    for (int i = 0; i < n; ++i) {
        uint32_t w = writePos_.load(std::memory_order_relaxed);
        uint32_t r = readPos_.load(std::memory_order_acquire);
        if (w - r >= kRingSize) return; // drop when full
        ring_[w & (kRingSize - 1)] = samples[i];
        writePos_.store(w + 1, std::memory_order_release);
    }
}

bool RenderStream::start(std::wstring& err) {
    if (!client_ || !render_) { err = L"render stream not open"; return false; }
    UINT32 bufferFrames = 0;
    if (FAILED(client_->GetBufferSize(&bufferFrames))) { err = L"GetBufferSize failed"; return false; }
    // Prefill with silence so the stream starts cleanly.
    BYTE* data = nullptr;
    if (SUCCEEDED(render_->GetBuffer(bufferFrames, &data)) && data) {
        memset(data, 0, static_cast<size_t>(bufferFrames) * channels_ * (bits_ / 8));
        render_->ReleaseBuffer(bufferFrames, AUDCLNT_BUFFERFLAGS_SILENT);
    }
    HRESULT hr = client_->Start();
    if (FAILED(hr)) { err = L"render Start failed"; return false; }
    started_ = true;
    return true;
}

void RenderStream::stop() {
    if (client_ && started_) {
        client_->Stop();
        started_ = false;
    }
}

void RenderStream::close() {
    if (client_) {
        if (started_) client_->Stop();
        client_->Release();
        client_ = nullptr;
    }
    if (render_) { render_->Release(); render_ = nullptr; }
    if (device_) { device_->Release(); device_ = nullptr; }
    if (event_) { CloseHandle(event_); event_ = nullptr; }
    started_ = false;
}

void RenderStream::renderOnce(DWORD timeoutMs) {
    if (!client_ || !render_ || !started_) return;
    DWORD w = WaitForSingleObject(event_, timeoutMs);
    if (w != WAIT_OBJECT_0) return;
    UINT32 bufferFrames = 0;
    if (FAILED(client_->GetBufferSize(&bufferFrames))) return;
    UINT32 padding = 0;
    if (FAILED(client_->GetCurrentPadding(&padding))) return;
    UINT32 avail = bufferFrames - padding;
    if (avail == 0) return;
    BYTE* data = nullptr;
    if (FAILED(render_->GetBuffer(avail, &data)) || !data) return;

    if (converted_ || (rate_ == kSampleRate && isFloat_ && bits_ == 32)) {
        float* out = reinterpret_cast<float*>(data);
        for (UINT32 f = 0; f < avail; ++f) {
            float v = ringPop();
            for (int c = 0; c < channels_; ++c) out[f * channels_ + c] = v;
        }
    } else if (!isFloat_ && bits_ == 16) {
        int16_t* out = reinterpret_cast<int16_t*>(data);
        for (UINT32 f = 0; f < avail; ++f) {
            float v = clampf(ringPop(), -1.0f, 1.0f);
            int16_t s = static_cast<int16_t>(v * 32767.0f);
            for (int c = 0; c < channels_; ++c) out[f * channels_ + c] = s;
        }
    } else {
        // Unsupported fallback: write silence.
        memset(data, 0, static_cast<size_t>(avail) * channels_ * (bits_ / 8));
    }
    render_->ReleaseBuffer(avail, 0);
}

} // namespace mc
