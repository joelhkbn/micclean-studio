#include "dsp/spectral_denoise.h"
#include "dsp/fft.h"
#include "dsp/dsp_common.h"
#include <cstdio>
#include <cstring>

namespace mc {

static const char kProfileMagic[8] = {'M', 'C', 'N', 'P', 'R', 'O', 'F', '1'};

bool NoiseProfile::save(const std::string& path) const {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(kProfileMagic, 1, 8, f) == 8;
    int header[5] = {fftSize, bins, sampleRate, valid ? 1 : 0, static_cast<int>(noisePower.size())};
    ok = ok && fwrite(header, sizeof(int), 5, f) == 5;
    ok = ok && fwrite(&noiseFloorDb, sizeof(float), 1, f) == 1;
    if (!noisePower.empty()) ok = ok && fwrite(noisePower.data(), sizeof(float), noisePower.size(), f) == noisePower.size();
    fclose(f);
    return ok;
}

bool NoiseProfile::load(const std::string& path) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    char magic[8];
    if (fread(magic, 1, 8, f) != 8 || memcmp(magic, kProfileMagic, 8) != 0) { fclose(f); return false; }
    int header[5];
    if (fread(header, sizeof(int), 5, f) != 5) { fclose(f); return false; }
    fftSize = header[0];
    bins = header[1];
    sampleRate = header[2];
    valid = header[3] != 0;
    int count = header[4];
    if (count != bins || bins != SpectralDenoiser::kBins || fftSize != SpectralDenoiser::kFftSize) { fclose(f); return false; }
    if (fread(&noiseFloorDb, sizeof(float), 1, f) != 1) { fclose(f); return false; }
    noisePower.resize(count);
    if (fread(noisePower.data(), sizeof(float), count, f) != static_cast<size_t>(count)) { fclose(f); return false; }
    fclose(f);
    return true;
}

SpectralDenoiser::SpectralDenoiser() {
    window_.resize(kFftSize);
    for (int i = 0; i < kFftSize; ++i) {
        double w = std::sqrt(0.5 * (1.0 - std::cos(2.0 * kPi * i / kFftSize)));
        window_[i] = static_cast<float>(w);
    }
    fftBuf_.resize(kFftSize);
    reset();
}

void SpectralDenoiser::reset() {
    gainPrev_.assign(kBins, 1.0f);
    powerPrev_.assign(kBins, 0.0f);
    memset(inHist_, 0, sizeof(inHist_));
    memset(ola_, 0, sizeof(ola_));
    memset(pending_, 0, sizeof(pending_));
    pendingCount_ = 0;
    memset(outQueue_, 0, sizeof(outQueue_));
    outQueueCount_ = 0;
    outQueuePos_ = 0;
}

void SpectralDenoiser::setStrength(float strength01) {
    strength_ = clampf(strength01, 0.0f, 1.0f);
}

void SpectralDenoiser::setProfile(const NoiseProfile& profile) {
    if (!profile.valid || profile.bins != kBins || static_cast<int>(profile.noisePower.size()) != kBins) return;
    noisePower_ = profile.noisePower;
    hasProfile_ = true;
    reset();
}

void SpectralDenoiser::clearProfile() {
    hasProfile_ = false;
    noisePower_.clear();
    reset();
}

void SpectralDenoiser::processHop(const float* hopSamples, float* outHop) {
    float frame[kFftSize];
    memcpy(frame, inHist_, sizeof(inHist_));
    memcpy(frame + (kFftSize - kHop), hopSamples, sizeof(float) * kHop);
    memcpy(inHist_, frame + kHop, sizeof(inHist_));

    for (int i = 0; i < kFftSize; ++i) {
        fftBuf_[i] = std::complex<float>(frame[i] * window_[i], 0.0f);
    }
    fft(fftBuf_, false);

    if (hasProfile_ && strength_ > 0.001f) {
        const float oversub = 1.0f + 2.0f * strength_;
        const float floorDb = -(4.0f + 20.0f * strength_);
        const float gMin = dbToLin(floorDb);
        float gains[kBins];
        for (int k = 0; k < kBins; ++k) {
            float re = fftBuf_[k].real();
            float im = fftBuf_[k].imag();
            float power = re * re + im * im;
            float noise = noisePower_[k] * oversub + 1e-12f;
            float gamma = power / noise;
            float xi = 0.98f * (gainPrev_[k] * gainPrev_[k] * powerPrev_[k] / noise)
                     + 0.02f * std::max(gamma - 1.0f, 0.0f);
            float g = xi / (1.0f + xi);
            if (g < gMin) g = gMin;
            if (g > 1.0f) g = 1.0f;
            gains[k] = g;
            powerPrev_[k] = power;
        }
        // Light frequency smoothing to reduce musical noise.
        float smooth[kBins];
        smooth[0] = gains[0];
        smooth[kBins - 1] = gains[kBins - 1];
        for (int k = 1; k < kBins - 1; ++k) {
            smooth[k] = 0.25f * gains[k - 1] + 0.5f * gains[k] + 0.25f * gains[k + 1];
        }
        for (int k = 0; k < kBins; ++k) {
            float g = 0.7f * smooth[k] + 0.3f * gainPrev_[k];
            gainPrev_[k] = g;
            fftBuf_[k] *= g;
        }
        for (int k = 1; k < kBins - 1; ++k) {
            fftBuf_[kFftSize - k] = std::conj(fftBuf_[k]);
        }
        fftBuf_[0] = std::complex<float>(fftBuf_[0].real(), 0.0f);
        fftBuf_[kBins - 1] = std::complex<float>(fftBuf_[kBins - 1].real(), 0.0f);
    }

    fft(fftBuf_, true);
    for (int i = 0; i < kFftSize; ++i) {
        ola_[i] += fftBuf_[i].real() * window_[i];
    }
    for (int i = 0; i < kHop; ++i) {
        outHop[i] = ola_[i] * 0.5f;
    }
    memmove(ola_, ola_ + kHop, sizeof(float) * (kFftSize - kHop));
    memset(ola_ + (kFftSize - kHop), 0, sizeof(float) * kHop);
}

int SpectralDenoiser::process(const float* in, float* out, int n) {
    if (!hasProfile_ || strength_ <= 0.001f) {
        for (int i = 0; i < n; ++i) out[i] = in[i];
        return n;
    }
    int inPos = 0;
    int outPos = 0;
    while (true) {
        if (outQueuePos_ < outQueueCount_) {
            out[outPos++] = outQueue_[outQueuePos_++];
            continue;
        }
        if (inPos >= n) break;
        int need = kHop - pendingCount_;
        int take = std::min(need, n - inPos);
        for (int j = 0; j < take; ++j) pending_[pendingCount_ + j] = in[inPos + j];
        pendingCount_ += take;
        inPos += take;
        if (pendingCount_ == kHop) {
            processHop(pending_, outQueue_);
            pendingCount_ = 0;
            outQueueCount_ = kHop;
            outQueuePos_ = 0;
        }
    }
    return outPos;
}

void SpectralDenoiser::beginCalibration() {
    calibrating_ = true;
    calInHist_.assign(kFftSize - kHop, 0.0f);
    calOla_.assign(kFftSize, 0.0f);
    calPending_.assign(kHop, 0.0f);
    calPendingCount_ = 0;
    for (int k = 0; k < kBins; ++k) calPower_[k] = 0.0;
    calFrames_ = 0;
    calSampleEnergy_ = 0.0;
    calSampleCount_ = 0;
}

void SpectralDenoiser::feedCalibration(const float* in, int n) {
    if (!calibrating_) return;
    for (int i = 0; i < n; ++i) {
        calSampleEnergy_ += static_cast<double>(in[i]) * in[i];
        ++calSampleCount_;
    }
    int i = 0;
    while (i < n) {
        int need = kHop - calPendingCount_;
        int take = std::min(need, n - i);
        for (int j = 0; j < take; ++j) calPending_[calPendingCount_ + j] = in[i + j];
        calPendingCount_ += take;
        i += take;
        if (calPendingCount_ == kHop) {
            float frame[kFftSize];
            memcpy(frame, calInHist_.data(), sizeof(float) * (kFftSize - kHop));
            memcpy(frame + (kFftSize - kHop), calPending_.data(), sizeof(float) * kHop);
            memcpy(calInHist_.data(), frame + kHop, sizeof(float) * (kFftSize - kHop));
            for (int j = 0; j < kFftSize; ++j) fftBuf_[j] = std::complex<float>(frame[j] * window_[j], 0.0f);
            fft(fftBuf_, false);
            for (int k = 0; k < kBins; ++k) {
                float re = fftBuf_[k].real();
                float im = fftBuf_[k].imag();
                calPower_[k] += static_cast<double>(re * re + im * im);
            }
            ++calFrames_;
            calPendingCount_ = 0;
        }
    }
}

bool SpectralDenoiser::endCalibration(NoiseProfile& outProfile) {
    calibrating_ = false;
    if (calFrames_ < 8) return false;
    outProfile.valid = true;
    outProfile.fftSize = kFftSize;
    outProfile.bins = kBins;
    outProfile.sampleRate = kSampleRate;
    outProfile.noisePower.resize(kBins);
    for (int k = 0; k < kBins; ++k) {
        outProfile.noisePower[k] = static_cast<float>(calPower_[k] / calFrames_);
    }
    double meanSquare = calSampleCount_ > 0 ? calSampleEnergy_ / static_cast<double>(calSampleCount_) : 0.0;
    outProfile.noiseFloorDb = static_cast<float>(10.0 * std::log10(meanSquare + 1e-12));
    return true;
}

} // namespace mc
