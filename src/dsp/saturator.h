#pragma once
#include "dsp/dsp_common.h"
#include <cmath>

namespace mc {

// Analog-style asymmetric soft saturation (warmth). Small-signal gain compensated to unity.
class Saturator {
public:
    void init(double fs = kSampleRate);
    void reset();
    void setDrive(float drive01);
    float process(float x);

private:
    float k_ = 1.0f;
    float mix_ = 0.0f;
    float bias_ = 0.15f;
    float offset_ = 0.0f;
};

} // namespace mc
