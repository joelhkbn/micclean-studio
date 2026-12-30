#pragma once
#include <windows.h>
#include <atomic>
#include <string>
#include <vector>

struct IMMDevice;
struct IAudioClient;
struct IAudioCaptureClient;
struct IAudioRenderClient;

namespace mc {

struct AudioDeviceInfo {
    std::wstring id;
    std::wstring name;
    bool isDefault = false;
};

// Enumerates active capture (capture=true) or render endpoints. Initializes COM as MTA if needed.
std::vector<AudioDeviceInfo> enumerateDevices(bool capture);
std::wstring defaultDeviceId(bool capture);

class CaptureStream {
public:
    CaptureStream();
    ~CaptureStream();
    CaptureStream(const CaptureStream&) = delete;
    CaptureStream& operator=(const CaptureStream&) = delete;

    bool open(const std::wstring& deviceId, std::wstring& err);
    bool start(std::wstring& err);
    void stop();
    void close();

    // Waits up to timeoutMs for audio; appends 48 kHz mono float samples to out.
    // Returns samples appended (>0), 0 on timeout, -1 on error.
    int read(std::vector<float>& out, DWORD timeoutMs, std::wstring& err);

    int deviceRate() const { return deviceRate_; }
    int deviceChannels() const { return deviceChannels_; }
    bool isConverted48kMono() const { return converted_; }

private:
    void convertPacket(const BYTE* data, UINT32 frames, DWORD flags, std::vector<float>& out);

    IMMDevice* device_ = nullptr;
    IAudioClient* client_ = nullptr;
    IAudioCaptureClient* capture_ = nullptr;
    HANDLE event_ = nullptr;
    bool started_ = false;
    bool converted_ = false;
    int deviceRate_ = 48000;
    int deviceChannels_ = 2;
    int deviceBits_ = 32;
    bool isFloat_ = true;
    std::vector<float> monoScratch_;
    double resamplePos_ = 0.0;
    float resamplePrev_ = 0.0f;
    bool havePrev_ = false;
};

class RenderStream {
public:
    static constexpr uint32_t kRingSize = 65536; // power of two, ~1.36 s mono @ 48k

    RenderStream();
    ~RenderStream();
    RenderStream(const RenderStream&) = delete;
    RenderStream& operator=(const RenderStream&) = delete;

    bool open(const std::wstring& deviceId, std::wstring& err);
    bool start(std::wstring& err);
    void stop();
    void close();

    void pushMono48(const float* samples, int n);
    // Render thread body step: waits for event up to timeoutMs and fills the device buffer.
    void renderOnce(DWORD timeoutMs);
    uint64_t underruns() const { return underruns_.load(); }

private:
    uint32_t ringAvailable() const;
    float ringPop();

    IMMDevice* device_ = nullptr;
    IAudioClient* client_ = nullptr;
    IAudioRenderClient* render_ = nullptr;
    HANDLE event_ = nullptr;
    bool started_ = false;
    bool converted_ = false;
    int rate_ = 48000;
    int channels_ = 2;
    int bits_ = 32;
    bool isFloat_ = true;
    std::vector<float> ring_;
    std::atomic<uint32_t> writePos_{0};
    std::atomic<uint32_t> readPos_{0};
    std::atomic<uint64_t> underruns_{0};
};

} // namespace mc
