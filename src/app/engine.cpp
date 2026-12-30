#include "app/engine.h"
#include "dsp/spectrum.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace mc {

Engine::Engine() = default;

Engine::~Engine() { stop(); }

void Engine::setError(const std::wstring& err) {
    std::lock_guard<std::mutex> lk(statMutex_);
    snap_.error = err;
}

bool Engine::start(const EngineConfig& cfg, std::wstring& err) {
    stop();
    stop_.store(false);
    {
        std::lock_guard<std::mutex> lk(statMutex_);
        snap_ = EngineSnapshot{};
    }
    {
        std::lock_guard<std::mutex> lk(paramMutex_);
        params_ = cfg.params;
        paramsDirty_.store(true);
    }
    monitorEnabled_.store(cfg.monitorEnabled);
    monitorVolume_.store(clampf(cfg.monitorVolume, 0.0f, 1.0f));
    captureId_ = cfg.captureDeviceId;
    renderId_ = cfg.renderDeviceId;

    if (!startEvent_) startEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ResetEvent(startEvent_);

    // Open render stream (monitor) if possible.
    renderAvailable_.store(false);
    renderOpen_ = false;
    if (!renderId_.empty() || true) {
        std::wstring rerr;
        if (render_.open(renderId_, rerr)) {
            // 30 ms jitter buffer so monitor playback does not underrun while capture/render clocks drift.
            std::vector<float> prefill(1440, 0.0f);
            render_.pushMono48(prefill.data(), static_cast<int>(prefill.size()));
            if (render_.start(rerr)) {
                renderOpen_ = true;
                renderAvailable_.store(true);
                renderThread_ = std::thread(&Engine::renderThreadMain, this);
            } else {
                render_.close();
            }
        }
    }
    captureThread_ = std::thread(&Engine::captureThreadMain, this);
    DWORD w = WaitForSingleObject(startEvent_, 4000);
    if (w != WAIT_OBJECT_0 || !running_.load()) {
        {
            std::lock_guard<std::mutex> lk(statMutex_);
            err = snap_.error.empty() ? L"gagal memulai capture" : snap_.error;
        }
        stop();
        return false;
    }
    return true;
}

void Engine::stop() {
    stop_.store(true);
    if (captureThread_.joinable()) captureThread_.join();
    if (renderThread_.joinable()) renderThread_.join();
    stopRecording();
    if (renderOpen_) {
        render_.stop();
        render_.close();
        renderOpen_ = false;
    }
    renderAvailable_.store(false);
    running_.store(false);
    calActive_.store(false);
    calProgress_.store(0.0f);
}

void Engine::setParams(const DspParams& p) {
    std::lock_guard<std::mutex> lk(paramMutex_);
    params_ = p;
    paramsDirty_.store(true);
}

void Engine::setMonitorEnabled(bool on) { monitorEnabled_.store(on); }

void Engine::setMonitorVolume(float v) { monitorVolume_.store(clampf(v, 0.0f, 1.0f)); }

void Engine::setNoiseProfile(const NoiseProfile& profile) {
    std::lock_guard<std::mutex> lk(profileMutex_);
    profile_ = profile;
    hasProfile_ = profile.valid;
    profileDirty_.store(true);
}

void Engine::clearNoiseProfile() {
    std::lock_guard<std::mutex> lk(profileMutex_);
    hasProfile_ = false;
    profileDirty_.store(true);
}

bool Engine::startRecording(const std::wstring& processedPath, const std::wstring& rawPath, std::wstring& err) {
    std::lock_guard<std::mutex> lk(recMutex_);
    recording_.store(false);
    if (procWriter_.isOpen()) procWriter_.close();
    if (rawWriter_.isOpen()) rawWriter_.close();
    std::string e;
    if (!procWriter_.open(processedPath, kSampleRate, 24, e)) {
        err = L"gagal membuka file rekaman: " + std::wstring(e.begin(), e.end());
        return false;
    }
    if (!rawPath.empty()) {
        if (!rawWriter_.open(rawPath, kSampleRate, 32, e)) {
            procWriter_.close();
            err = L"gagal membuka file raw: " + std::wstring(e.begin(), e.end());
            return false;
        }
    }
    recSamples_.store(0);
    recPath_ = processedPath;
    recording_.store(true);
    return true;
}

void Engine::stopRecording() {
    std::lock_guard<std::mutex> lk(recMutex_);
    recording_.store(false);
    if (procWriter_.isOpen()) procWriter_.close();
    if (rawWriter_.isOpen()) rawWriter_.close();
}

std::wstring Engine::recordingPath() const {
    std::lock_guard<std::mutex> lk(const_cast<Engine*>(this)->recMutex_);
    return recPath_;
}

void Engine::startCalibration(float seconds) {
    std::lock_guard<std::mutex> lk(calMutex_);
    calSeconds_ = clampf(seconds, 0.5f, 10.0f);
    calPendingStart_ = true;
    calDone_ = false;
    calActive_.store(true);
    calProgress_.store(0.0f);
}

bool Engine::takeCalibrationResult(NoiseProfile& outProfile, float& outNoiseFloorDb) {
    std::lock_guard<std::mutex> lk(calMutex_);
    if (!calDone_) return false;
    outProfile = calResult_;
    outNoiseFloorDb = calResultFloorDb_;
    calDone_ = false;
    return true;
}

EngineSnapshot Engine::snapshot() {
    std::lock_guard<std::mutex> lk(statMutex_);
    return snap_;
}

void Engine::renderThreadMain() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    while (!stop_.load()) {
        if (monitorEnabled_.load() && renderOpen_) render_.renderOnce(50);
        else Sleep(10);
    }
    CoUninitialize();
}

void Engine::captureThreadMain() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::wstring err;
    if (!capture_.open(captureId_, err)) {
        setError(L"mic: " + err);
        SetEvent(startEvent_);
        CoUninitialize();
        return;
    }
    if (!capture_.start(err)) {
        setError(L"mic: " + err);
        capture_.close();
        SetEvent(startEvent_);
        CoUninitialize();
        return;
    }
    chain_.init();
    {
        std::lock_guard<std::mutex> lk(paramMutex_);
        chain_.setParams(params_);
        paramsDirty_.store(false);
    }
    {
        std::lock_guard<std::mutex> lk(profileMutex_);
        if (hasProfile_) chain_.setNoiseProfile(profile_);
        profileDirty_.store(false);
    }
    chain_.reset();

    {
        std::lock_guard<std::mutex> lk(statMutex_);
        snap_.running = true;
        snap_.renderAvailable = renderAvailable_.load();
        snap_.captureRate = capture_.deviceRate();
        snap_.captureChannels = capture_.deviceChannels();
        snap_.latencySamples = chain_.latencySamples();
    }
    running_.store(true);
    SetEvent(startEvent_);

    SpectrumAnalyzer analyzerIn, analyzerOut;
    analyzerIn.init(1024);
    analyzerOut.init(1024);
    std::vector<float> specHistIn(1024, 0.0f), specHistOut(1024, 0.0f);
    int specWrite = 0;
    float specSmoothIn[SpectrumAnalyzer::kMaxBands] = {0};
    float specSmoothOut[SpectrumAnalyzer::kMaxBands] = {0};
    bool specSmoothInit = false;
    const int kSpecBands = 48;

    SpectralDenoiser calDenoiser;
    bool calRunning = false;
    long long calSamples = 0;
    long long calTarget = 0;
    bool calStartRequested = false;
    float calSecondsLocal = 2.5f;
    {
        std::lock_guard<std::mutex> lk(calMutex_);
        if (calPendingStart_) {
            calStartRequested = true;
            calPendingStart_ = false;
            calSecondsLocal = calSeconds_;
        }
    }

    std::vector<float> pending;
    pending.reserve(8192);
    float inFrame[kFrameSize];
    float outFrame[kFrameSize];
    int frameFill = 0;

    float inRmsSm = -120.0f, outRmsSm = -120.0f;
    float inPeakHold = -120.0f, outPeakHold = -120.0f;
    float noiseRedSm = 0.0f;
    float vadSm = 0.0f;
    float grCompSm = 0.0f, grDeessSm = 0.0f, grLimitSm = 0.0f;
    uint64_t framesProcessed = 0;
    int statCounter = 0;
    int specCounter = 0;

    auto processFrame = [&](const float* in, float* out) {
        chain_.processFrame(in, out);
        framesProcessed++;
        const ChainStats& st = chain_.stats();

        // Raw input / output levels.
        double inE = 0.0, outE = 0.0;
        float inPk = 0.0f, outPk = 0.0f;
        for (int i = 0; i < kFrameSize; ++i) {
            double a = in[i];
            double b = out[i];
            inE += a * a;
            outE += b * b;
            float ai = static_cast<float>(std::fabs(a));
            float bi = static_cast<float>(std::fabs(b));
            if (ai > inPk) inPk = ai;
            if (bi > outPk) outPk = bi;
        }
        float inRms = 10.0f * std::log10(static_cast<float>(inE / kFrameSize) + 1e-12f);
        float outRms = 10.0f * std::log10(static_cast<float>(outE / kFrameSize) + 1e-12f);
        float inPkDb = linToDb(inPk);
        float outPkDb = linToDb(outPk);
        inRmsSm = inRmsSm < -110.0f ? inRms : 0.35f * inRms + 0.65f * inRmsSm;
        outRmsSm = outRmsSm < -110.0f ? outRms : 0.35f * outRms + 0.65f * outRmsSm;
        inPeakHold = std::max(inPkDb, inPeakHold - 0.6f);
        outPeakHold = std::max(outPkDb, outPeakHold - 0.6f);
        float red = inRmsSm - outRmsSm;
        noiseRedSm = 0.08f * red + 0.92f * noiseRedSm;
        vadSm = 0.3f * st.vad + 0.7f * vadSm;
        grCompSm = 0.4f * st.grCompDb + 0.6f * grCompSm;
        grDeessSm = 0.4f * st.grDeessDb + 0.6f * grDeessSm;
        grLimitSm = 0.4f * st.grLimitDb + 0.6f * grLimitSm;

        // Monitor output.
        if (monitorEnabled_.load() && renderOpen_) {
            float vol = monitorVolume_.load();
            float mon[kFrameSize];
            for (int i = 0; i < kFrameSize; ++i) mon[i] = out[i] * vol;
            render_.pushMono48(mon, kFrameSize);
        }

        // Recording.
        {
            std::lock_guard<std::mutex> lk(recMutex_);
            if (recording_.load()) {
                if (procWriter_.isOpen()) procWriter_.write(out, kFrameSize);
                if (rawWriter_.isOpen()) rawWriter_.write(in, kFrameSize);
                recSamples_.fetch_add(kFrameSize);
            }
        }

        // Calibration capture (on raw input).
        if (!calRunning) {
            std::lock_guard<std::mutex> lk(calMutex_);
            if (calPendingStart_) {
                calPendingStart_ = false;
                calSecondsLocal = calSeconds_;
                calStartRequested = true;
                calDone_ = false;
            }
        }
        if (calStartRequested) {
            calStartRequested = false;
            calRunning = true;
            calSamples = 0;
            calTarget = static_cast<long long>(calSecondsLocal * kSampleRate);
            calDenoiser.beginCalibration();
            calActive_.store(true);
            calProgress_.store(0.0f);
        }
        if (calRunning) {
            calDenoiser.feedCalibration(in, kFrameSize);
            calSamples += kFrameSize;
            calProgress_.store(static_cast<float>(calSamples) / static_cast<float>(std::max<long long>(calTarget, 1)));
            if (calSamples >= calTarget) {
                NoiseProfile prof;
                bool ok = calDenoiser.endCalibration(prof);
                calRunning = false;
                calActive_.store(false);
                calProgress_.store(1.0f);
                if (ok) {
                    {
                        std::lock_guard<std::mutex> lk(calMutex_);
                        calResult_ = prof;
                        calResultFloorDb_ = prof.noiseFloorDb;
                        calDone_ = true;
                    }
                    {
                        std::lock_guard<std::mutex> lk(profileMutex_);
                        profile_ = prof;
                        hasProfile_ = true;
                        profileDirty_.store(true);
                    }
                }
            }
        }

        // Spectrum history (for GUI).
        for (int i = 0; i < kFrameSize; ++i) {
            specHistIn[(specWrite + i) & 1023] = in[i];
            specHistOut[(specWrite + i) & 1023] = out[i];
        }
        specWrite = (specWrite + kFrameSize) & 1023;

        statCounter++;
        specCounter++;
        if (specCounter >= 2) {
            specCounter = 0;
            float tmpIn[1024], tmpOut[1024];
            for (int i = 0; i < 1024; ++i) {
                int idx = (specWrite + i) & 1023;
                tmpIn[i] = specHistIn[idx];
                tmpOut[i] = specHistOut[idx];
            }
            float bandsIn[SpectrumAnalyzer::kMaxBands], bandsOut[SpectrumAnalyzer::kMaxBands];
            analyzerIn.compute(tmpIn, 1024, bandsIn, kSpecBands);
            analyzerOut.compute(tmpOut, 1024, bandsOut, kSpecBands);
            if (!specSmoothInit) {
                for (int b = 0; b < kSpecBands; ++b) {
                    specSmoothIn[b] = bandsIn[b];
                    specSmoothOut[b] = bandsOut[b];
                }
                specSmoothInit = true;
            } else {
                for (int b = 0; b < kSpecBands; ++b) {
                    specSmoothIn[b] = 0.6f * bandsIn[b] + 0.4f * specSmoothIn[b];
                    specSmoothOut[b] = 0.6f * bandsOut[b] + 0.4f * specSmoothOut[b];
                }
            }
        }

        if (statCounter >= 2) {
            statCounter = 0;
            std::lock_guard<std::mutex> lk(statMutex_);
            snap_.inRmsDb = inRmsSm;
            snap_.inPeakDb = inPeakHold;
            snap_.outRmsDb = outRmsSm;
            snap_.outPeakDb = outPeakHold;
            snap_.grCompDb = grCompSm;
            snap_.grDeessDb = grDeessSm;
            snap_.grLimitDb = grLimitSm;
            snap_.vad = vadSm;
            snap_.gateOpen = st.gateGain > 0.5f;
            snap_.noiseReductionDb = noiseRedSm;
            snap_.framesProcessed = framesProcessed;
            snap_.latencySamples = chain_.latencySamples();
            snap_.recording = recording_.load();
            snap_.recordSeconds = static_cast<double>(recSamples_.load()) / kSampleRate;
            snap_.monitoring = monitorEnabled_.load() && renderOpen_;
            snap_.renderUnderruns = render_.underruns();
            snap_.spectrumBands = kSpecBands;
            for (int b = 0; b < kSpecBands; ++b) {
                snap_.spectrumIn[b] = specSmoothIn[b];
                snap_.spectrumOut[b] = specSmoothOut[b];
            }
            snap_.calibrating = calActive_.load();
            snap_.calibrateProgress = calProgress_.load();
        }
    };

    while (!stop_.load()) {
        if (paramsDirty_.load()) {
            std::lock_guard<std::mutex> lk(paramMutex_);
            chain_.setParams(params_);
            paramsDirty_.store(false);
        }
        if (profileDirty_.load()) {
            std::lock_guard<std::mutex> lk(profileMutex_);
            if (hasProfile_) chain_.setNoiseProfile(profile_);
            else chain_.clearNoiseProfile();
            profileDirty_.store(false);
        }

        pending.clear();
        int got = capture_.read(pending, 50, err);
        if (got < 0) {
            if (!stop_.load()) {
                setError(L"capture: " + err);
            }
            break;
        }
        if (got == 0) continue;
        for (int i = 0; i < got; ++i) {
            inFrame[frameFill++] = pending[i];
            if (frameFill == kFrameSize) {
                processFrame(inFrame, outFrame);
                frameFill = 0;
            }
        }
    }

    capture_.stop();
    capture_.close();
    {
        std::lock_guard<std::mutex> lk(statMutex_);
        snap_.running = false;
        snap_.recording = false;
    }
    running_.store(false);
    CoUninitialize();
}

} // namespace mc
