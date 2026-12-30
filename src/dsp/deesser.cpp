#include "dsp/deesser.h"
#include <cmath>

namespace mc {

void DeEsser::init(double fs) {
    splitHp1_ = Biquad::highPass(fs, 4500.0, 0.7071);
    splitHp2_ = Biquad::highPass(fs, 4500.0, 0.7071);
    splitLp1_ = Biquad::lowPass(fs, 4500.0, 0.7071);
    splitLp2_ = Biquad::lowPass(fs, 4500.0, 0.7071);
    detectBp_ = Biquad::bandPass(fs, 6500.0, 1.1);
    attEnv_ = static_cast<float>(1.0 - std::exp(-1.0 / (fs * 0.001)));   // 1 ms
    relEnv_ = static_cast<float>(1.0 - std::exp(-1.0 / (fs * 0.040)));   // 40 ms
    attGain_ = static_cast<float>(1.0 - std::exp(-1.0 / (fs * 0.001)));  // 1 ms
    relGain_ = static_cast<float>(1.0 - std::exp(-1.0 / (fs * 0.060)));  // 60 ms
    reset();
}

void DeEsser::reset() {
    splitHp1_.reset();
    splitHp2_.reset();
    splitLp1_.reset();
    splitLp2_.reset();
    detectBp_.reset();
    env_ = 0.0f;
    gain_ = 1.0f;
    lastGrDb_ = 0.0f;
}

void DeEsser::setParams(float thresholdDb, float ratio) {
    thresholdDb_ = thresholdDb;
    ratio_ = clampf(ratio, 1.0f, 12.0f);
}

void DeEsser::process(float* data, int n) {
    float maxGr = 0.0f;
    for (int i = 0; i < n; ++i) {
        float x = data[i];
        float hi = splitHp2_.process(splitHp1_.process(x));
        float lo = splitLp2_.process(splitLp1_.process(x));
        float det = detectBp_.process(hi);
        float a = std::fabs(det);
        env_ += (a - env_) * (a > env_ ? attEnv_ : relEnv_);
        float targetGain = 1.0f;
        float envDb = linToDb(env_);
        if (envDb > thresholdDb_) {
            float grDb = (envDb - thresholdDb_) * (1.0f - 1.0f / ratio_);
            targetGain = dbToLin(-grDb);
        }
        if (targetGain < gain_) {
            gain_ += (targetGain - gain_) * attGain_;
        } else {
            gain_ += (targetGain - gain_) * relGain_;
        }
        data[i] = lo + hi * gain_;
        float gr = -linToDb(gain_);
        if (gr > maxGr) maxGr = gr;
    }
    lastGrDb_ = maxGr;
}

} // namespace mc
