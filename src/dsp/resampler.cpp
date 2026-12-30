#include "dsp/resampler.h"
#include "dsp/dsp_common.h"

namespace mc {

static double sinc(double x) {
    if (std::fabs(x) < 1e-9) return 1.0;
    double px = kPi * x;
    return std::sin(px) / px;
}

static double blackman(double t) {
    // t in [-1, 1]
    double a = kPi * (t + 1.0);
    return 0.42 - 0.5 * std::cos(a) + 0.08 * std::cos(2.0 * a);
}

std::vector<float> resampleTo48k(const std::vector<float>& in, int inRate) {
    if (inRate == kSampleRate || in.empty()) return in;
    if (inRate <= 0) return in;
    const double ratio = static_cast<double>(kSampleRate) / static_cast<double>(inRate);
    const size_t outLen = static_cast<size_t>(std::llround(static_cast<double>(in.size()) * ratio));
    std::vector<float> out(outLen, 0.0f);
    const double cutoff = std::min(1.0, ratio) * 0.94;
    const int halfTaps = 16;
    const double inLen = static_cast<double>(in.size());

    for (size_t n = 0; n < outLen; ++n) {
        double srcPos = static_cast<double>(n) / ratio;
        long long center = static_cast<long long>(std::floor(srcPos));
        double acc = 0.0;
        double norm = 0.0;
        for (int k = -halfTaps; k <= halfTaps; ++k) {
            long long idx = center + k;
            double dist = static_cast<double>(idx) - srcPos;
            double w = blackman(static_cast<double>(dist) / (halfTaps + 1));
            double h = cutoff * sinc(cutoff * dist) * w;
            norm += h;
            if (idx >= 0 && static_cast<double>(idx) < inLen) {
                acc += static_cast<double>(in[static_cast<size_t>(idx)]) * h;
            }
        }
        if (std::fabs(norm) > 1e-9) acc /= norm;
        out[n] = static_cast<float>(acc);
    }
    return out;
}

} // namespace mc
