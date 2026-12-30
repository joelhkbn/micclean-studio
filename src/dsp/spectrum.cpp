#include "dsp/spectrum.h"
#include "dsp/fft.h"
#include "dsp/dsp_common.h"
#include <cmath>

namespace mc {

void SpectrumAnalyzer::init(int fftSize) {
    n_ = fftSize;
    window_.resize(n_);
    buf_.resize(n_);
    double sum = 0.0;
    for (int i = 0; i < n_; ++i) {
        double w = 0.5 * (1.0 - std::cos(2.0 * kPi * i / (n_ - 1)));
        window_[i] = static_cast<float>(w);
        sum += w;
    }
    windowSum_ = std::max(sum, 1.0);
}

float SpectrumAnalyzer::bandFrequency(int index, int bands, float minHz, float maxHz) {
    if (bands <= 1) return minHz;
    double t = static_cast<double>(index) / static_cast<double>(bands - 1);
    return static_cast<float>(minHz * std::pow(maxHz / minHz, t));
}

void SpectrumAnalyzer::compute(const float* frame, int n, float* outBandsDb, int bands,
                               float minHz, float maxHz, float minDb) {
    if (n_ <= 0 || static_cast<int>(buf_.size()) != n_) return;
    if (bands > kMaxBands) bands = kMaxBands;
    const int count = n < n_ ? n : n_;
    for (int i = 0; i < n_; ++i) {
        float s = i < count ? frame[i] : 0.0f;
        buf_[i] = std::complex<float>(s * window_[i], 0.0f);
    }
    fft(buf_, false);

    const double binHz = static_cast<double>(kSampleRate) / static_cast<double>(n_);
    const int maxBin = n_ / 2;

    for (int b = 0; b < bands; ++b) {
        double f0 = minHz * std::pow(maxHz / minHz, static_cast<double>(b) / bands);
        double f1 = minHz * std::pow(maxHz / minHz, static_cast<double>(b + 1) / bands);
        int k0 = static_cast<int>(std::floor(f0 / binHz));
        int k1 = static_cast<int>(std::ceil(f1 / binHz));
        if (k0 < 1) k0 = 1;
        if (k1 <= k0) k1 = k0 + 1;
        if (k1 > maxBin) k1 = maxBin + 1;
        if (k0 > maxBin) { outBandsDb[b] = minDb; continue; }
        double power = 0.0;
        int cnt = 0;
        for (int k = k0; k < k1 && k <= maxBin; ++k) {
            double re = buf_[k].real();
            double im = buf_[k].imag();
            double mag = std::sqrt(re * re + im * im);
            double amp = 2.0 * mag / windowSum_;
            power += amp * amp;
            ++cnt;
        }
        double rmsAmp = cnt > 0 ? std::sqrt(power / cnt) : 0.0;
        double db = 20.0 * std::log10(rmsAmp + 1e-12);
        if (db < minDb) db = minDb;
        if (db > 6.0) db = 6.0;
        outBandsDb[b] = static_cast<float>(db);
    }
}

} // namespace mc
