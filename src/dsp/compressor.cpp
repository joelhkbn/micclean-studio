#include "dsp/compressor.h"

namespace mc {

void Compressor::init(double fs) {
    attCoef_ = static_cast<float>(1.0 - std::exp(-1.0 / (fs * 0.010)));  // 10 ms
    relCoef_ = static_cast<float>(1.0 - std::exp(-1.0 / (fs * 0.150)));  // 150 ms
    reset();
}

void Compressor::reset() {
    env_ = 0.0f;
    grDb_ = 0.0f;
}

void Compressor::setParams(float thresholdDb, float ratio, float makeupDb, float kneeDb) {
    thresholdDb_ = thresholdDb;
    ratio_ = clampf(ratio, 1.0f, 20.0f);
    makeupDb_ = makeupDb;
    kneeDb_ = clampf(kneeDb, 0.0f, 24.0f);
}

float Compressor::process(float x) {
    float a = std::fabs(x);
    env_ += (a - env_) * (a > env_ ? attCoef_ : relCoef_);
    float envDb = linToDb(env_);
    float over = envDb - thresholdDb_;
    float gr = 0.0f;
    float slope = 1.0f - 1.0f / ratio_;
    if (kneeDb_ <= 0.0f) {
        if (over > 0.0f) gr = over * slope;
    } else {
        float halfKnee = kneeDb_ * 0.5f;
        if (over >= halfKnee) {
            gr = over * slope;
        } else if (over > -halfKnee) {
            float t = over + halfKnee;
            gr = slope * t * t / (2.0f * kneeDb_);
        }
    }
    grDb_ = gr;
    float gain = dbToLin(makeupDb_ - gr);
    return x * gain;
}

void Limiter::init(double fs) {
    attCoef_ = static_cast<float>(1.0 - std::exp(-1.0 / (fs * 0.0003)));  // 0.3 ms
    relCoef_ = static_cast<float>(1.0 - std::exp(-1.0 / (fs * 0.060)));   // 60 ms
    reset();
}

void Limiter::reset() {
    env_ = 0.0f;
    gain_ = 1.0f;
    grDb_ = 0.0f;
}

void Limiter::setCeilingDb(float ceilingDb) {
    ceilingDb_ = ceilingDb;
    ceilingLin_ = dbToLin(ceilingDb);
}

float Limiter::process(float x) {
    float a = std::fabs(x);
    if (a > env_) {
        env_ += (a - env_) * attCoef_;
    } else {
        env_ += (a - env_) * relCoef_;
    }
    float targetGain = env_ > ceilingLin_ ? ceilingLin_ / env_ : 1.0f;
    if (targetGain < gain_) {
        gain_ += (targetGain - gain_) * attCoef_;
    } else {
        gain_ += (targetGain - gain_) * relCoef_;
    }
    float y = x * gain_;
    if (y > ceilingLin_) y = ceilingLin_;
    if (y < -ceilingLin_) y = -ceilingLin_;
    float gr = -linToDb(gain_);
    grDb_ = gr > 0.0f ? gr : 0.0f;
    return y;
}

} // namespace mc
