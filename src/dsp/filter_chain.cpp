#include "dsp/filter_chain.h"
#include <cstring>

namespace mc {

FilterChain::FilterChain() = default;

FilterChain::~FilterChain() = default;

bool FilterChain::init() {
    rnnoiseReady_ = rnnoise_.init();
    deesser_.init(kSampleRate);
    saturator_.init(kSampleRate);
    gate_.init(kSampleRate);
    comp_.init(kSampleRate);
    limiter_.init(kSampleRate);
    spectral_.reset();
    updateParams();
    reset();
    return rnnoiseReady_;
}

void FilterChain::reset() {
    rnnoise_.reset();
    spectral_.reset();
    specFifoCount_ = 0;
    hpf_.reset();
    eqLow_.reset();
    eqMud_.reset();
    eqHarsh_.reset();
    eqAir_.reset();
    deesser_.reset();
    saturator_.reset();
    gate_.reset();
    comp_.reset();
    limiter_.reset();
    stats_ = ChainStats{};
}

void FilterChain::setParams(const DspParams& p) {
    params_ = p;
    updateParams();
}

void FilterChain::setNoiseProfile(const NoiseProfile& profile) {
    spectral_.setProfile(profile);
    spectral_.setStrength(params_.spectralStrength);
}

void FilterChain::clearNoiseProfile() {
    spectral_.clearProfile();
}

void FilterChain::updateParams() {
    inputGainLin_ = dbToLin(params_.inputGainDb);
    outputGainLin_ = dbToLin(params_.outputGainDb);
    rnnoiseMix_ = clampf(params_.rnnoiseStrength, 0.0f, 1.0f);
    spectralStrength_ = clampf(params_.spectralStrength, 0.0f, 1.0f);
    spectral_.setStrength(spectralStrength_);

    auto copyCoeffs = [](Biquad& dst, const Biquad& src) {
        dst.b0 = src.b0; dst.b1 = src.b1; dst.b2 = src.b2; dst.a1 = src.a1; dst.a2 = src.a2;
    };
    copyCoeffs(hpf_, Biquad::highPass(kSampleRate, 80.0, 0.7071));
    copyCoeffs(eqLow_, Biquad::lowShelf(kSampleRate, 180.0, 0.7071, params_.eqLowDb));
    copyCoeffs(eqMud_, Biquad::peaking(kSampleRate, 350.0, 1.0, params_.eqMudDb));
    copyCoeffs(eqHarsh_, Biquad::peaking(kSampleRate, 3200.0, 1.2, params_.eqHarshDb));
    copyCoeffs(eqAir_, Biquad::highShelf(kSampleRate, 8000.0, 0.7071, params_.eqAirDb));

    deesser_.setParams(params_.deesserThresholdDb, params_.deesserRatio);
    saturator_.setDrive(params_.warmthDrive);
    gate_.setParams(params_.gateThresholdDb, params_.gateFloorDb);
    comp_.setParams(params_.compThresholdDb, params_.compRatio, params_.compMakeupDb);
    limiter_.setCeilingDb(params_.limiterCeilingDb);
}

int FilterChain::latencySamples() const {
    if (params_.bypass) return 0;
    int lat = 0;
    if (params_.rnnoiseEnable && rnnoiseReady_ && rnnoiseMix_ > 0.0001f) lat += kFrameSize;
    if (params_.spectralEnable && spectral_.hasProfile() && spectralStrength_ > 0.001f) {
        // Hop-based STFT latency plus the zero-fill needed to keep 480-sample frames in step with 256-sample hops.
        lat += SpectralDenoiser::kLatency + (kFrameSize - (kFrameSize / SpectralDenoiser::kHop) * SpectralDenoiser::kHop);
    }
    return lat;
}

void FilterChain::processFrame(const float* in, float* out) {
    if (params_.bypass) {
        memcpy(out, in, sizeof(float) * kFrameSize);
        stats_.vad = 0.0f;
        stats_.grCompDb = 0.0f;
        stats_.grDeessDb = 0.0f;
        stats_.grLimitDb = 0.0f;
        stats_.gateGain = 1.0f;
        return;
    }

    float buf[kFrameSize];
    for (int i = 0; i < kFrameSize; ++i) buf[i] = in[i] * inputGainLin_;

    if (params_.hpEnable) {
        for (int i = 0; i < kFrameSize; ++i) buf[i] = hpf_.process(buf[i]);
    }

    if (params_.rnnoiseEnable && rnnoiseReady_ && rnnoiseMix_ > 0.0001f) {
        float rnOut[kFrameSize];
        float vad = rnnoise_.processFrame(buf, rnOut);
        float dry = 1.0f - rnnoiseMix_;
        for (int i = 0; i < kFrameSize; ++i) buf[i] = rnnoiseMix_ * rnOut[i] + dry * buf[i];
        stats_.vad = vad;
    } else {
        stats_.vad = 0.0f;
    }

    if (params_.spectralEnable && spectral_.hasProfile() && spectralStrength_ > 0.001f) {
        int produced = spectral_.process(buf, specOut_, kFrameSize);
        if (produced > 0 && specFifoCount_ + produced <= kSpecFifoSize) {
            for (int i = 0; i < produced; ++i) specFifo_[specFifoCount_ + i] = specOut_[i];
            specFifoCount_ += produced;
        }
        int take = specFifoCount_ < kFrameSize ? specFifoCount_ : kFrameSize;
        for (int i = 0; i < take; ++i) buf[i] = specFifo_[i];
        for (int i = take; i < kFrameSize; ++i) buf[i] = 0.0f;
        int remain = specFifoCount_ - take;
        if (remain > 0) memmove(specFifo_, specFifo_ + take, sizeof(float) * remain);
        specFifoCount_ = remain;
    }

    if (params_.eqEnable) {
        for (int i = 0; i < kFrameSize; ++i) {
            float s = buf[i];
            s = eqLow_.process(s);
            s = eqMud_.process(s);
            s = eqHarsh_.process(s);
            s = eqAir_.process(s);
            buf[i] = s;
        }
    }

    if (params_.deesserEnable) {
        deesser_.process(buf, kFrameSize);
        stats_.grDeessDb = deesser_.lastGrDb();
    } else {
        stats_.grDeessDb = 0.0f;
    }

    if (params_.warmthEnable) {
        for (int i = 0; i < kFrameSize; ++i) buf[i] = saturator_.process(buf[i]);
    }

    if (params_.gateEnable) {
        for (int i = 0; i < kFrameSize; ++i) buf[i] = gate_.process(buf[i]);
        stats_.gateGain = gate_.isOpen() ? 1.0f : dbToLin(params_.gateFloorDb);
    } else {
        stats_.gateGain = 1.0f;
    }

    if (params_.compEnable) {
        for (int i = 0; i < kFrameSize; ++i) buf[i] = comp_.process(buf[i]);
        stats_.grCompDb = comp_.lastGrDb();
    } else {
        stats_.grCompDb = 0.0f;
    }

    if (outputGainLin_ != 1.0f) {
        for (int i = 0; i < kFrameSize; ++i) buf[i] *= outputGainLin_;
    }

    float maxGr = 0.0f;
    for (int i = 0; i < kFrameSize; ++i) {
        buf[i] = limiter_.process(buf[i]);
        if (limiter_.lastGrDb() > maxGr) maxGr = limiter_.lastGrDb();
    }
    stats_.grLimitDb = maxGr;

    memcpy(out, buf, sizeof(float) * kFrameSize);
}

} // namespace mc
