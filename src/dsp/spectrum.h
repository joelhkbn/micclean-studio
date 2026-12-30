#pragma once
#include <complex>
#include <vector>

namespace mc {

class SpectrumAnalyzer {
public:
    static constexpr int kMaxBands = 64;

    void init(int fftSize = 1024);
    int fftSize() const { return n_; }

    // frame: mono samples (length >= n). outBandsDb: levels in dBFS (0 dB = full-scale sine), clamped to [minDb, 0].
    void compute(const float* frame, int n, float* outBandsDb, int bands,
                 float minHz = 20.0f, float maxHz = 20000.0f, float minDb = -96.0f);

    static float bandFrequency(int index, int bands, float minHz = 20.0f, float maxHz = 20000.0f);

private:
    int n_ = 1024;
    double windowSum_ = 1.0;
    std::vector<float> window_;
    std::vector<std::complex<float>> buf_;
};

} // namespace mc
