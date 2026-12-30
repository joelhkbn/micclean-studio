#pragma once
#include <vector>
#include "dsp/filter_chain.h"
#include "dsp/params.h"
#include "dsp/spectral_denoise.h"

namespace mc {

struct OfflineResult {
    std::vector<float> audio;
    int latency = 0;
    double rtf = 0.0;       // processing seconds per audio second
    double inRmsDb = 0.0;
    double outRmsDb = 0.0;
    bool rnnoiseReady = false;
};

OfflineResult processOffline(const std::vector<float>& input48k, const DspParams& params, const NoiseProfile* profile);

} // namespace mc
