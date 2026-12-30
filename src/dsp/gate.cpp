#include "dsp/gate.h"

namespace mc {

void NoiseGate::init(double fs) {
    attEnv_ = static_cast<float>(1.0 - std::exp(-1.0 / (fs * 0.0005)));   // 0.5 ms
    relEnv_ = static_cast<float>(1.0 - std::exp(-1.0 / (fs * 0.050)));    // 50 ms
    attGain_ = static_cast<float>(1.0 - std::exp(-1.0 / (fs * 0.005)));   // 5 ms
    relGain_ = static_cast<float>(1.0 - std::exp(-1.0 / (fs * 0.120)));   // 120 ms
    reset();
}

void NoiseGate::reset() {
    env_ = 0.0f;
    gain_ = 0.0f;
    open_ = false;
}

void NoiseGate::setParams(float thresholdDb, float floorDb) {
    thresholdDb_ = thresholdDb;
    floorDb_ = clampf(floorDb, -60.0f, 0.0f);
    floorLin_ = dbToLin(floorDb_);
}

float NoiseGate::process(float x) {
    float a = std::fabs(x);
    env_ += (a - env_) * (a > env_ ? attEnv_ : relEnv_);
    float envDb = linToDb(env_);
    if (open_) {
        if (envDb < thresholdDb_ - hysteresisDb_) open_ = false;
    } else {
        if (envDb > thresholdDb_) open_ = true;
    }
    float target = open_ ? 1.0f : floorLin_;
    if (target < gain_) {
        gain_ += (target - gain_) * relGain_;
    } else {
        gain_ += (target - gain_) * attGain_;
    }
    return x * gain_;
}

} // namespace mc
