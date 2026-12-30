#pragma once
#include "dsp/biquad.h"
#include "dsp/dsp_common.h"

namespace mc {

// Split-band de-esser: sibilance band (> ~4.5 kHz) is dynamically attenuated based on a 6.5 kHz sidechain.
class DeEsser {
public:
    void init(double fs = kSampleRate);
    void reset();
    void setParams(float thresholdDb, float ratio);
    void process(float* data, int n);
    float lastGrDb() const { return lastGrDb_; }

private:
    Biquad splitHp1_, splitHp2_;  // Linkwitz-Riley 4th-order high band (> ~4.5 kHz)
    Biquad splitLp1_, splitLp2_;  // Linkwitz-Riley 4th-order low band (< ~4.5 kHz)
    Biquad detectBp_;             // sidechain band around 6.5 kHz
    float thresholdDb_ = -26.0f;
    float ratio_ = 3.5f;
    float env_ = 0.0f;
    float gain_ = 1.0f;
    float attEnv_ = 0.0f, relEnv_ = 0.0f;
    float attGain_ = 0.0f, relGain_ = 0.0f;
    float lastGrDb_ = 0.0f;
};

} // namespace mc
