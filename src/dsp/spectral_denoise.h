#pragma once
#include <complex>
#include <string>
#include <vector>

namespace mc {

struct NoiseProfile {
    bool valid = false;
    int fftSize = 1024;
    int bins = 513;
    int sampleRate = 48000;
    float noiseFloorDb = -60.0f;
    std::vector<float> noisePower;

    bool save(const std::string& path) const;
    bool load(const std::string& path);
};

// Calibrated STFT spectral noise suppressor (1024-point FFT, 256 hop, decision-directed Wiener gain).
// Latency: 768 samples (N - hop).
class SpectralDenoiser {
public:
    static constexpr int kFftSize = 1024;
    static constexpr int kHop = 256;
    static constexpr int kBins = kFftSize / 2 + 1;
    static constexpr int kLatency = kFftSize - kHop;

    SpectralDenoiser();

    void reset();
    void setStrength(float strength01);
    void setProfile(const NoiseProfile& profile);
    void clearProfile();
    bool hasProfile() const { return hasProfile_; }

    // Consumes n input samples, writes produced output samples to out (out must hold at least n + kHop samples).
    // In steady state produced == n (stream latency kLatency = 768 samples). Returns produced count.
    // in and out must not alias.
    int process(const float* in, float* out, int n);

    // Calibration capture
    void beginCalibration();
    void feedCalibration(const float* in, int n);
    bool endCalibration(NoiseProfile& outProfile);

    int latency() const { return kLatency; }

private:
    void processHop(const float* hopSamples, float* outHop);

    float strength_ = 0.6f;
    bool hasProfile_ = false;
    std::vector<float> noisePower_;

    std::vector<float> window_;
    std::vector<std::complex<float>> fftBuf_;
    std::vector<float> gainPrev_;
    std::vector<float> powerPrev_;

    // Streaming state
    float inHist_[kFftSize - kHop];
    float ola_[kFftSize];
    float pending_[kHop];
    int pendingCount_ = 0;
    float outQueue_[kHop];
    int outQueueCount_ = 0;
    int outQueuePos_ = 0;

    // Calibration state
    bool calibrating_ = false;
    std::vector<float> calInHist_;
    std::vector<float> calOla_;
    std::vector<float> calPending_;
    int calPendingCount_ = 0;
    double calPower_[kBins];
    int calFrames_ = 0;
    double calSampleEnergy_ = 0.0;
    long long calSampleCount_ = 0;
};

} // namespace mc
