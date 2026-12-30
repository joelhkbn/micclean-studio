#include "dsp/saturator.h"

namespace mc {

void Saturator::init(double) {
    reset();
    setDrive(0.25f);
}

void Saturator::reset() {
}

void Saturator::setDrive(float drive01) {
    float d = clampf(drive01, 0.0f, 1.0f);
    k_ = 1.0f + 4.0f * d;
    mix_ = d <= 0.0f ? 0.0f : std::min(1.0f, 0.35f + 0.65f * d);
    offset_ = std::tanh(k_ * bias_);
}

float Saturator::process(float x) {
    if (mix_ <= 0.0001f) return x;
    float wet = (std::tanh(k_ * (x + bias_)) - offset_) / k_;
    return x * (1.0f - mix_) + wet * mix_;
}

} // namespace mc
