#include "app/offline.h"
#include <chrono>
#include <cmath>

namespace mc {

OfflineResult processOffline(const std::vector<float>& input48k, const DspParams& params, const NoiseProfile* profile) {
    OfflineResult res;
    FilterChain chain;
    res.rnnoiseReady = chain.init();
    chain.setParams(params);
    if (profile && profile->valid) chain.setNoiseProfile(*profile);
    chain.reset();
    const int L = chain.latencySamples();
    res.latency = L;

    const size_t n = input48k.size();
    std::vector<float> padded(L + n + L + kFrameSize * 2, 0.0f);
    for (size_t i = 0; i < n; ++i) padded[L + i] = input48k[i];

    std::vector<float> out(padded.size(), 0.0f);
    auto t0 = std::chrono::steady_clock::now();
    float inFrame[kFrameSize];
    float outFrame[kFrameSize];
    for (size_t pos = 0; pos + kFrameSize <= padded.size(); pos += kFrameSize) {
        for (int i = 0; i < kFrameSize; ++i) inFrame[i] = padded[pos + i];
        chain.processFrame(inFrame, outFrame);
        for (int i = 0; i < kFrameSize; ++i) out[pos + i] = outFrame[i];
    }
    auto t1 = std::chrono::steady_clock::now();

    res.audio.resize(n, 0.0f);
    for (size_t i = 0; i < n; ++i) {
        size_t idx = static_cast<size_t>(L) + i;
        res.audio[i] = idx < out.size() ? out[idx] : 0.0f;
    }

    double inE = 0.0, outE = 0.0;
    for (size_t i = 0; i < n; ++i) {
        inE += static_cast<double>(input48k[i]) * input48k[i];
        outE += static_cast<double>(res.audio[i]) * res.audio[i];
    }
    res.inRmsDb = 10.0 * std::log10(inE / std::max<size_t>(n, 1) + 1e-12);
    res.outRmsDb = 10.0 * std::log10(outE / std::max<size_t>(n, 1) + 1e-12);
    double elapsed = std::chrono::duration<double>(t1 - t0).count();
    double duration = static_cast<double>(n) / kSampleRate;
    res.rtf = duration > 0.0 ? elapsed / duration : 0.0;
    return res;
}

} // namespace mc
