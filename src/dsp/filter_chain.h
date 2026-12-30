#pragma once
#include "dsp/biquad.h"
#include "dsp/compressor.h"
#include "dsp/deesser.h"
#include "dsp/gate.h"
#include "dsp/params.h"
#include "dsp/rnnoise_wrap.h"
#include "dsp/saturator.h"
#include "dsp/spectral_denoise.h"

namespace mc {

struct ChainStats {
    float vad = 0.0f;
    float grCompDb = 0.0f;
    float grDeessDb = 0.0f;
    float grLimitDb = 0.0f;
    float gateGain = 1.0f;
};

class FilterChain {
public:
    FilterChain();
    ~FilterChain();
    FilterChain(const FilterChain&) = delete;
    FilterChain& operator=(const FilterChain&) = delete;

    bool init();
    void reset();
    void setParams(const DspParams& p);
    const DspParams& params() const { return params_; }
    void setNoiseProfile(const NoiseProfile& profile);
    void clearNoiseProfile();
    bool hasNoiseProfile() const { return spectral_.hasProfile(); }
    int latencySamples() const;

    // Processes exactly kFrameSize samples.
    void processFrame(const float* in, float* out);
    const ChainStats& stats() const { return stats_; }

private:
    void updateParams();

    DspParams params_;
    RnnoiseFilter rnnoise_;
    bool rnnoiseReady_ = false;
    SpectralDenoiser spectral_;
    static constexpr int kSpecFifoSize = 1024;
    float specOut_[kFrameSize + SpectralDenoiser::kHop];
    float specFifo_[kSpecFifoSize];
    int specFifoCount_ = 0;
    Biquad hpf_;
    Biquad eqLow_;
    Biquad eqMud_;
    Biquad eqHarsh_;
    Biquad eqAir_;
    DeEsser deesser_;
    Saturator saturator_;
    NoiseGate gate_;
    Compressor comp_;
    Limiter limiter_;
    float inputGainLin_ = 1.0f;
    float outputGainLin_ = 1.0f;
    float rnnoiseMix_ = 0.9f;
    float spectralStrength_ = 0.6f;
    ChainStats stats_;
};

} // namespace mc
