#pragma once
#include "dsp/dsp_common.h"
#include <cmath>

namespace mc {

// Downward expander / noise gate with hysteresis and smoothed gain.
class NoiseGate {
public:
    void init(double fs = kSampleRate);
    void reset();
    void setParams(float thresholdDb, float floorDb);
    float process(float x);
    bool isOpen() const { return open_; }

private:
    float thresholdDb_ = -45.0f;
    float floorDb_ = -24.0f;
    float hysteresisDb_ = 3.0f;
    float floorLin_ = 0.063f;
    float env_ = 0.0f;
    float gain_ = 0.0f;
    bool open_ = false;
    float attEnv_ = 0.0f, relEnv_ = 0.0f;
    float attGain_ = 0.0f, relGain_ = 0.0f;
};

} // namespace mc
