#pragma once
#include <windows.h>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "audio/wasapi_io.h"
#include "dsp/filter_chain.h"
#include "dsp/params.h"
#include "dsp/spectral_denoise.h"
#include "io/wav.h"

namespace mc {

struct EngineConfig {
    std::wstring captureDeviceId;
    std::wstring renderDeviceId;
    bool monitorEnabled = false;
    float monitorVolume = 0.8f;
    DspParams params;
};

struct EngineSnapshot {
    bool running = false;
    bool renderAvailable = false;
    bool monitoring = false;
    bool recording = false;
    double recordSeconds = 0.0;
    std::wstring recordPath;

    float inRmsDb = -120.0f;
    float inPeakDb = -120.0f;
    float outRmsDb = -120.0f;
    float outPeakDb = -120.0f;
    float grCompDb = 0.0f;
    float grDeessDb = 0.0f;
    float grLimitDb = 0.0f;
    float vad = 0.0f;
    bool gateOpen = true;
    float noiseReductionDb = 0.0f;

    uint64_t framesProcessed = 0;
    uint64_t renderUnderruns = 0;
    int latencySamples = 0;
    int captureRate = 0;
    int captureChannels = 0;

    int spectrumBands = 48;
    float spectrumIn[64] = {0};
    float spectrumOut[64] = {0};

    bool calibrating = false;
    float calibrateProgress = 0.0f;

    std::wstring error;
};

class Engine {
public:
    Engine();
    ~Engine();

    bool start(const EngineConfig& cfg, std::wstring& err);
    void stop();
    bool running() const { return running_.load(); }

    void setParams(const DspParams& p);
    void setMonitorEnabled(bool on);
    void setMonitorVolume(float v);
    void setNoiseProfile(const NoiseProfile& profile);
    void clearNoiseProfile();

    bool startRecording(const std::wstring& processedPath, const std::wstring& rawPath, std::wstring& err);
    void stopRecording();
    std::wstring recordingPath() const;

    void startCalibration(float seconds = 2.5f);
    bool takeCalibrationResult(NoiseProfile& outProfile, float& outNoiseFloorDb);

    EngineSnapshot snapshot();

private:
    void captureThreadMain();
    void renderThreadMain();
    void setError(const std::wstring& err);

    std::thread captureThread_;
    std::thread renderThread_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> running_{false};
    HANDLE startEvent_ = nullptr;

    CaptureStream capture_;
    RenderStream render_;
    bool renderOpen_ = false;
    std::atomic<bool> renderAvailable_{false};

    std::wstring captureId_;
    std::wstring renderId_;

    FilterChain chain_; // capture thread only

    std::mutex paramMutex_;
    DspParams params_;
    std::atomic<bool> paramsDirty_{false};

    std::mutex profileMutex_;
    NoiseProfile profile_;
    bool hasProfile_ = false;
    std::atomic<bool> profileDirty_{false};

    std::atomic<bool> monitorEnabled_{false};
    std::atomic<float> monitorVolume_{0.8f};

    std::mutex recMutex_;
    WavWriter procWriter_;
    WavWriter rawWriter_;
    std::atomic<bool> recording_{false};
    std::atomic<uint64_t> recSamples_{0};
    std::wstring recPath_;

    std::mutex calMutex_;
    bool calPendingStart_ = false;
    float calSeconds_ = 2.5f;
    bool calDone_ = false;
    NoiseProfile calResult_;
    float calResultFloorDb_ = -60.0f;
    std::atomic<bool> calActive_{false};
    std::atomic<float> calProgress_{0.0f};

    std::mutex statMutex_;
    EngineSnapshot snap_;
};

} // namespace mc
