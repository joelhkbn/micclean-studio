#include "dsp/rnnoise_wrap.h"
#include "dsp/dsp_common.h"
#include "rnnoise.h"

namespace mc {

RnnoiseFilter::RnnoiseFilter() = default;

RnnoiseFilter::~RnnoiseFilter() {
    if (st_) rnnoise_destroy(st_);
    st_ = nullptr;
}

bool RnnoiseFilter::init() {
    if (st_) return true;
    st_ = rnnoise_create(nullptr);
    return st_ != nullptr;
}

void RnnoiseFilter::reset() {
    if (st_) rnnoise_destroy(st_);
    st_ = rnnoise_create(nullptr);
}

float RnnoiseFilter::processFrame(const float* in, float* out) {
    if (!st_) {
        for (int i = 0; i < 480; ++i) out[i] = in[i];
        return 0.0f;
    }
    for (int i = 0; i < 480; ++i) {
        float s = in[i] * 32768.0f;
        if (s > 32767.0f) s = 32767.0f;
        if (s < -32768.0f) s = -32768.0f;
        inScaled_[i] = s;
    }
    float vad = rnnoise_process_frame(st_, outScaled_, inScaled_);
    for (int i = 0; i < 480; ++i) out[i] = outScaled_[i] / 32768.0f;
    return vad;
}

} // namespace mc
