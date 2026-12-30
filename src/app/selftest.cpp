#include "app/selftest.h"
#include "app/offline.h"
#include "app/presets.h"
#include "dsp/biquad.h"
#include "dsp/compressor.h"
#include "dsp/deesser.h"
#include "dsp/filter_chain.h"
#include "dsp/gate.h"
#include "dsp/resampler.h"
#include "dsp/rnnoise_wrap.h"
#include "dsp/saturator.h"
#include "dsp/spectral_denoise.h"
#include "io/wav.h"
#include <windows.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace mc {

namespace {

struct Tester {
    Console& con;
    int fails = 0;
    int passes = 0;

    void check(bool ok, const char* name, const std::string& detail) {
        if (ok) {
            ++passes;
            con.printf("[ OK ] %-22s %s\n", name, detail.c_str());
        } else {
            ++fails;
            con.printf("[FAIL] %-22s %s\n", name, detail.c_str());
        }
    }
};

std::vector<float> genSine(double freq, double amp, double seconds, int rate = kSampleRate) {
    size_t n = static_cast<size_t>(seconds * rate);
    std::vector<float> v(n);
    for (size_t i = 0; i < n; ++i) {
        v[i] = static_cast<float>(amp * std::sin(2.0 * kPi * freq * static_cast<double>(i) / rate));
    }
    return v;
}

std::vector<float> genNoise(float amp, double seconds, unsigned seed = 12345u) {
    size_t n = static_cast<size_t>(seconds * kSampleRate);
    std::vector<float> v(n);
    unsigned s = seed;
    for (size_t i = 0; i < n; ++i) {
        s = s * 1664525u + 1013904223u;
        float u = static_cast<float>((s >> 8) & 0xFFFF) / 32768.0f - 1.0f;
        v[i] = u * amp;
    }
    return v;
}

double rmsRange(const std::vector<float>& v, size_t from, size_t to) {
    if (to > v.size()) to = v.size();
    if (from >= to) return 0.0;
    double e = 0.0;
    for (size_t i = from; i < to; ++i) e += static_cast<double>(v[i]) * v[i];
    return std::sqrt(e / static_cast<double>(to - from));
}

double db(double lin) { return 20.0 * std::log10(std::max(lin, 1e-12)); }

double toneAmp(const std::vector<float>& v, size_t from, size_t to, double freq, int rate = kSampleRate) {
    if (to > v.size()) to = v.size();
    if (from >= to) return 0.0;
    double c = 0.0, s = 0.0, wsum = 0.0;
    size_t n = to - from;
    for (size_t i = 0; i < n; ++i) {
        double w = 0.5 * (1.0 - std::cos(2.0 * kPi * i / static_cast<double>(n - 1)));
        double x = v[from + i] * w;
        double ph = 2.0 * kPi * freq * static_cast<double>(i) / rate;
        c += x * std::cos(ph);
        s += x * std::sin(ph);
        wsum += w;
    }
    return 2.0 * std::sqrt(c * c + s * s) / std::max(wsum, 1e-9);
}

std::string fmt(const char* f, ...) {
    char buf[512];
    va_list args;
    va_start(args, f);
    vsnprintf(buf, sizeof(buf), f, args);
    va_end(args);
    return std::string(buf);
}

} // namespace

int runSelfTest(Console& con) {
    Tester t{con, 0, 0};
    con.line("MicClean self-test");

    // 1. High-pass 80 Hz
    {
        Biquad hp = Biquad::highPass(kSampleRate, 80.0, 0.7071);
        double m30 = hp.magnitudeDb(30.0, kSampleRate);
        double m1k = hp.magnitudeDb(1000.0, kSampleRate);
        t.check(m30 <= -12.0 && std::fabs(m1k) <= 0.3, "hpf_80hz",
                fmt("30Hz=%.2f dB (<= -12), 1kHz=%.2f dB (~0)", m30, m1k));
    }

    // 2. EQ targets
    {
        Biquad harsh = Biquad::peaking(kSampleRate, 3200.0, 1.2, -5.0);
        double mh = harsh.magnitudeDb(3200.0, kSampleRate);
        double mhLow = harsh.magnitudeDb(800.0, kSampleRate);
        t.check(std::fabs(mh + 5.0) <= 0.5 && std::fabs(mhLow) <= 1.0, "eq_harsh_cut",
                fmt("3.2kHz=%.2f dB (-5), 800Hz=%.2f dB", mh, mhLow));

        Biquad mud = Biquad::peaking(kSampleRate, 350.0, 1.0, -2.0);
        double mm = mud.magnitudeDb(350.0, kSampleRate);
        t.check(std::fabs(mm + 2.0) <= 0.5, "eq_mud_cut", fmt("350Hz=%.2f dB (-2)", mm));

        Biquad low = Biquad::lowShelf(kSampleRate, 180.0, 0.7071, 4.0);
        double ml60 = low.magnitudeDb(60.0, kSampleRate);
        double ml180 = low.magnitudeDb(180.0, kSampleRate);
        t.check(std::fabs(ml60 - 4.0) <= 0.5 && std::fabs(ml180 - 2.0) <= 0.6, "eq_low_shelf",
                fmt("60Hz=%.2f dB (+4), 180Hz=%.2f dB (+2)", ml60, ml180));

        Biquad air = Biquad::highShelf(kSampleRate, 8000.0, 0.7071, -2.0);
        double ma16 = air.magnitudeDb(16000.0, kSampleRate);
        double ma8 = air.magnitudeDb(8000.0, kSampleRate);
        t.check(std::fabs(ma16 + 2.0) <= 0.5 && std::fabs(ma8 + 1.0) <= 0.6, "eq_air_shelf",
                fmt("16kHz=%.2f dB (-2), 8kHz=%.2f dB (-1)", ma16, ma8));
    }

    // 3. Noise gate
    {
        NoiseGate gate;
        gate.init(kSampleRate);
        gate.setParams(-45.0f, -24.0f);
        auto quiet = genSine(1000.0, 0.001, 1.0);
        for (float& s : quiet) s = gate.process(s);
        double inRms = rmsRange(genSine(1000.0, 0.001, 1.0), 0, 48000);
        double outRms = rmsRange(quiet, 24000, 48000);
        double reduction = db(inRms) - db(outRms);
        gate.reset();
        auto loud = genSine(200.0, 0.25, 0.6);
        auto loudIn = loud;
        for (float& s : loud) s = gate.process(s);
        double loudDelta = db(rmsRange(loud, 24000, 28800)) - db(rmsRange(loudIn, 24000, 28800));
        t.check(reduction >= 15.0 && std::fabs(loudDelta) <= 1.0, "noise_gate",
                fmt("quiet reduction=%.1f dB (>= 15), loud delta=%.2f dB (~0)", reduction, loudDelta));
    }

    // 4. Compressor
    {
        Compressor comp;
        comp.init(kSampleRate);
        comp.setParams(-18.0f, 3.0f, 0.0f, 6.0f);
        auto x = genSine(1000.0, 0.5, 1.0);
        auto y = x;
        for (float& s : y) s = comp.process(s);
        double inRms = db(rmsRange(x, 24000, 48000));
        double outRms = db(rmsRange(y, 24000, 48000));
        double gr = inRms - outRms;
        t.check(std::fabs(gr - 8.0) <= 1.5, "compressor",
                fmt("GR=%.2f dB (target 8.0), lastGr=%.2f dB", gr, comp.lastGrDb()));
    }

    // 5. Limiter
    {
        Limiter lim;
        lim.init(kSampleRate);
        lim.setCeilingDb(-1.0f);
        auto x = genSine(1000.0, 2.5, 0.4);
        auto y = x;
        float peak = 0.0f;
        for (float& s : y) {
            s = lim.process(s);
            peak = std::max(peak, std::fabs(s));
        }
        double ceiling = dbToLin(-1.0f);
        double rmsOut = db(rmsRange(y, 4800, 19200));
        t.check(peak <= ceiling + 1e-3f && rmsOut > -8.0, "limiter",
                fmt("peak=%.4f (<= %.4f), rms=%.2f dBFS", peak, ceiling, rmsOut));
    }

    // 6. RNNoise
    {
        RnnoiseFilter rn;
        rn.init();
        auto noise = genNoise(0.05f, 2.5, 777u);
        size_t frames = noise.size() / kFrameSize;
        std::vector<float> out(noise.size(), 0.0f);
        float vadSum = 0.0f;
        for (size_t f = 0; f < frames; ++f) {
            float inF[kFrameSize], outF[kFrameSize];
            for (int i = 0; i < kFrameSize; ++i) inF[i] = noise[f * kFrameSize + i];
            vadSum += rn.processFrame(inF, outF);
            for (int i = 0; i < kFrameSize; ++i) out[f * kFrameSize + i] = outF[i];
        }
        size_t from = 10 * kFrameSize;
        double inRms = db(rmsRange(noise, from, frames * kFrameSize));
        double outRms = db(rmsRange(out, from, frames * kFrameSize));
        double reduction = inRms - outRms;
        t.check(reduction >= 8.0, "rnnoise_noise",
                fmt("noise reduction=%.1f dB (>= 8), mean vad=%.3f", reduction, vadSum / static_cast<float>(frames)));
    }

    // 7. Spectral denoiser
    {
        SpectralDenoiser sd;
        auto cal = genNoise(0.02f, 1.5, 999u);
        sd.beginCalibration();
        sd.feedCalibration(cal.data(), static_cast<int>(cal.size()));
        NoiseProfile prof;
        bool okCal = sd.endCalibration(prof);
        sd.setProfile(prof);
        sd.setStrength(0.6f);
        auto noise = genNoise(0.02f, 3.0, 4321u);
        std::vector<float> out(noise.size() + SpectralDenoiser::kHop, 0.0f);
        int produced = sd.process(noise.data(), out.data(), static_cast<int>(noise.size()));
        double inRms = db(rmsRange(noise, 24000, 144000));
        double outRms = db(rmsRange(out, 24000, std::min<size_t>(144000, static_cast<size_t>(produced))));
        double reduction = inRms - outRms;

        // Tone retention
        auto tone = genSine(1000.0, 0.2, 2.0);
        auto n2 = genNoise(0.01f, 2.0, 555u);
        for (size_t i = 0; i < tone.size(); ++i) tone[i] += n2[i];
        std::vector<float> toneOut(tone.size() + SpectralDenoiser::kHop, 0.0f);
        sd.process(tone.data(), toneOut.data(), static_cast<int>(tone.size()));
        double ampOut = toneAmp(toneOut, 48000, 96000, 1000.0);
        double ampDelta = db(ampOut) - db(0.2);
        t.check(okCal && reduction >= 12.0 && std::fabs(ampDelta) <= 1.5, "spectral_denoise",
                fmt("cal=%d noise reduction=%.1f dB (>= 12), 1kHz delta=%.2f dB", okCal ? 1 : 0, reduction, ampDelta));
    }

    // 8. De-esser
    {
        DeEsser de;
        de.init(kSampleRate);
        de.setParams(-26.0f, 4.0f);
        auto sib = genSine(6500.0, 0.25, 0.4);
        auto sibIn = sib;
        de.process(sib.data(), static_cast<int>(sib.size()));
        float grSib = de.lastGrDb();
        double red = db(rmsRange(sibIn, 9600, 19200)) - db(rmsRange(sib, 9600, 19200));
        de.reset();
        auto body = genSine(200.0, 0.25, 0.4);
        auto bodyIn = body;
        de.process(body.data(), static_cast<int>(body.size()));
        double bodyDelta = db(rmsRange(body, 9600, 19200)) - db(rmsRange(bodyIn, 9600, 19200));
        t.check(red >= 3.0 && std::fabs(bodyDelta) <= 0.6, "deesser",
                fmt("6.5kHz reduction=%.1f dB (>= 3), lastGr=%.2f dB, 200Hz delta=%.2f dB (~0)", red, grSib, bodyDelta));
    }

    // 9. Saturator
    {
        Saturator sat;
        sat.init(kSampleRate);
        sat.setDrive(0.6f);
        auto x = genSine(1000.0, 0.25, 0.6);
        auto y = x;
        for (float& s : y) s = sat.process(s);
        double h2 = toneAmp(y, 4800, 28800, 2000.0);
        double h3 = toneAmp(y, 4800, 28800, 3000.0);
        double fund = toneAmp(y, 4800, 28800, 1000.0);
        double fundDelta = db(fund) - db(0.25);
        double bestHarm = std::max(h2, h3);
        t.check(db(bestHarm) >= -55.0 && std::fabs(fundDelta) <= 2.0, "saturator",
                fmt("H2=%.1f dBFS H3=%.1f dBFS (>= -55), fundamental delta=%.2f dB", db(h2), db(h3), fundDelta));
    }

    // 10. Resampler
    {
        auto x = genSine(1000.0, 0.5, 1.0, 44100);
        auto y = resampleTo48k(x, 44100);
        double rmsDb = db(rmsRange(y, 4800, 43200));
        double expected = db(0.5 / std::sqrt(2.0));
        double amp = toneAmp(y, 4800, 43200, 1000.0);
        double ampDelta = db(amp) - db(0.5);
        bool lenOk = std::llabs(static_cast<long long>(y.size()) - 48000) <= 2;
        t.check(lenOk && std::fabs(rmsDb - expected) <= 0.5 && std::fabs(ampDelta) <= 0.5, "resampler_44k_to_48k",
                fmt("len=%zu, rms=%.2f dB (exp %.2f), 1kHz delta=%.2f dB", y.size(), rmsDb, expected, ampDelta));
    }

    // 11. WAV roundtrip
    {
        wchar_t tmpDir[MAX_PATH];
        GetTempPathW(MAX_PATH, tmpDir);
        std::wstring p24 = std::wstring(tmpDir) + L"micclean_selftest_24.wav";
        std::wstring p32 = std::wstring(tmpDir) + L"micclean_selftest_f32.wav";
        auto x = genSine(1000.0, 0.5, 0.5);
        std::string err;
        bool ok1 = writeWavMono(p24, x.data(), x.size(), kSampleRate, 24, err);
        WavData r1;
        bool ok2 = ok1 && readWavFile(p24, r1, err);
        double maxErr1 = 0.0;
        if (ok2) {
            for (size_t i = 0; i < x.size() && i < r1.samples.size(); ++i) {
                maxErr1 = std::max(maxErr1, static_cast<double>(std::fabs(x[i] - r1.samples[i])));
            }
        }
        bool ok3 = writeWavMono(p32, x.data(), x.size(), kSampleRate, 32, err);
        WavData r2;
        bool ok4 = ok3 && readWavFile(p32, r2, err);
        double maxErr2 = 0.0;
        if (ok4) {
            for (size_t i = 0; i < x.size() && i < r2.samples.size(); ++i) {
                maxErr2 = std::max(maxErr2, static_cast<double>(std::fabs(x[i] - r2.samples[i])));
            }
        }
        DeleteFileW(p24.c_str());
        DeleteFileW(p32.c_str());
        bool ok = ok1 && ok2 && ok3 && ok4 && r1.sampleRate == kSampleRate && r1.channels == 1 &&
                  r1.samples.size() == x.size() && maxErr1 <= 2e-4 && maxErr2 <= 1e-6;
        t.check(ok, "wav_roundtrip",
                fmt("24bit maxErr=%.2e (<=2e-4), float maxErr=%.2e (<=1e-6)", maxErr1, maxErr2));
    }

    // 12. Presets
    {
        const auto& ps = presets();
        DspParams st = presetParams("studio");
        bool ok = ps.size() >= 4 && findPreset("noise") != nullptr && findPreset("podcast") != nullptr &&
                  findPreset("recording") != nullptr && st.eqLowDb == 4.0f && st.eqMudDb == -2.0f &&
                  st.eqHarshDb == -5.0f && st.eqAirDb == -2.0f && st.rnnoiseStrength == 0.9f &&
                  st.deesserEnable && st.gateEnable && st.compEnable;
        t.check(ok, "presets", fmt("%zu presets, studio low=+%.1f harsh=%.1f air=%.1f", ps.size(), st.eqLowDb, st.eqHarshDb, st.eqAirDb));
    }

    // 13. Full chain on noise
    {
        FilterChain chain;
        bool rnOk = chain.init();
        chain.setParams(presetParams("studio"));
        auto noise = genNoise(0.05f, 3.0, 2468u);
        size_t frames = noise.size() / kFrameSize;
        std::vector<float> out(noise.size(), 0.0f);
        for (size_t f = 0; f < frames; ++f) {
            float inF[kFrameSize], outF[kFrameSize];
            for (int i = 0; i < kFrameSize; ++i) inF[i] = noise[f * kFrameSize + i];
            chain.processFrame(inF, outF);
            for (int i = 0; i < kFrameSize; ++i) out[f * kFrameSize + i] = outF[i];
        }
        size_t from = 30 * kFrameSize;
        double inRms = db(rmsRange(noise, from, frames * kFrameSize));
        double outRms = db(rmsRange(out, from, frames * kFrameSize));
        double reduction = inRms - outRms;
        t.check(rnOk && reduction >= 8.0, "chain_noise",
                fmt("reduction=%.1f dB (>= 8), in=%.1f out=%.1f dBFS", reduction, inRms, outRms));
    }

    // 14. Full chain on tone (level / ceiling / NaN check)
    {
        FilterChain chain;
        chain.init();
        DspParams p = presetParams("studio");
        p.rnnoiseEnable = false;
        chain.setParams(p);
        auto tone = genSine(1000.0, 0.25, 2.0);
        size_t frames = tone.size() / kFrameSize;
        std::vector<float> out(tone.size(), 0.0f);
        bool finite = true;
        for (size_t f = 0; f < frames; ++f) {
            float inF[kFrameSize], outF[kFrameSize];
            for (int i = 0; i < kFrameSize; ++i) inF[i] = tone[f * kFrameSize + i];
            chain.processFrame(inF, outF);
            for (int i = 0; i < kFrameSize; ++i) {
                out[f * kFrameSize + i] = outF[i];
                if (!std::isfinite(outF[i])) finite = false;
            }
        }
        float peak = 0.0f;
        for (float s : out) peak = std::max(peak, std::fabs(s));
        double outRms = db(rmsRange(out, 30 * kFrameSize, frames * kFrameSize));
        double ceiling = dbToLin(-1.0f);
        t.check(finite && peak <= ceiling + 1e-3f && outRms > -30.0, "chain_tone",
                fmt("peak=%.4f (<= %.4f), rms=%.2f dBFS", peak, ceiling, outRms));
    }

    // 15. Full chain speed
    {
        FilterChain chain;
        chain.init();
        chain.setParams(presetParams("studio"));
        auto noise = genNoise(0.05f, 10.0, 1357u);
        size_t frames = noise.size() / kFrameSize;
        std::vector<float> out(noise.size(), 0.0f);
        auto t0 = std::chrono::steady_clock::now();
        for (size_t f = 0; f < frames; ++f) {
            float inF[kFrameSize], outF[kFrameSize];
            for (int i = 0; i < kFrameSize; ++i) inF[i] = noise[f * kFrameSize + i];
            chain.processFrame(inF, outF);
            for (int i = 0; i < kFrameSize; ++i) out[f * kFrameSize + i] = outF[i];
        }
        auto t1 = std::chrono::steady_clock::now();
        double elapsed = std::chrono::duration<double>(t1 - t0).count();
        double rtf = elapsed / 10.0;
        t.check(rtf < 0.2, "chain_speed", fmt("10s audio in %.3f s -> RTF=%.4f (< 0.2)", elapsed, rtf));
    }

    con.printf("self-test: %d passed, %d failed\n", t.passes, t.fails);
    return t.fails;
}

} // namespace mc
