#pragma once
#include "dsp/dsp_common.h"
#include <cmath>

namespace mc {

// Feed-forward compressor with soft knee, peak detector and makeup gain.
class Compressor {
public:
    void init(double fs = kSampleRate);
    void reset();
    void setParams(float thresholdDb, float ratio, float makeupDb, float kneeDb = 6.0f);
    float process(float x);
    float lastGrDb() const { return grDb_; }

private:
    float thresholdDb_ = -18.0f;
    float ratio_ = 3.0f;
    float makeupDb_ = 3.0f;
    float kneeDb_ = 6.0f;
    float env_ = 0.0f;
    float attCoef_ = 0.0f;
    float relCoef_ = 0.0f;
    float grDb_ = 0.0f;
};

// Soft-knee limiter with hard ceiling guarantee.
class Limiter {
public:
    void init(double fs = kSampleRate);
    void reset();
    void setCeilingDb(float ceilingDb);
    float process(float x);
    float lastGrDb() const { return grDb_; }

private:
    float ceilingDb_ = -1.0f;
    float ceilingLin_ = 0.8913f;
    float env_ = 0.0f;
    float gain_ = 1.0f;
    float attCoef_ = 0.0f;
    float relCoef_ = 0.0f;
    float grDb_ = 0.0f;
};

} // namespace mc
