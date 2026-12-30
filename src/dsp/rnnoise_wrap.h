#pragma once
#include <cstdint>

struct DenoiseState;

namespace mc {

class RnnoiseFilter {
public:
    RnnoiseFilter();
    ~RnnoiseFilter();
    RnnoiseFilter(const RnnoiseFilter&) = delete;
    RnnoiseFilter& operator=(const RnnoiseFilter&) = delete;

    bool init();
    void reset();
    bool ready() const { return st_ != nullptr; }

    // Exactly kFrameSize (480) samples in [-1, 1]. Returns speech probability [0, 1].
    float processFrame(const float* in, float* out);

private:
    DenoiseState* st_ = nullptr;
    float inScaled_[480];
    float outScaled_[480];
};

} // namespace mc
