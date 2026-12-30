#include <windows.h>
#include <shellapi.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "app/console.h"
#include "app/engine.h"
#include "app/offline.h"
#include "app/presets.h"
#include "app/selftest.h"
#include "audio/wasapi_io.h"
#include "dsp/resampler.h"
#include "dsp/spectral_denoise.h"
#include "io/wav.h"
#include "ui/gui.h"

using namespace mc;

namespace {

std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return std::string();
    int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), len, nullptr, nullptr);
    return s;
}

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), len);
    return w;
}

std::wstring lowerWide(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
    return s;
}

void printHelp(Console& con) {
    con.line("MicClean Studio - pembersih mic laptop (noise cancellation + vocal studio chain)");
    con.line();
    con.line("Pemakaian:");
    con.line("  MicClean.exe                         Buka aplikasi GUI");
    con.line("  MicClean.exe --process in.wav out.wav [opsi]");
    con.line("                                       Proses file WAV offline (PCM 16/24/32, float 32/64, mono/stereo, rate apa pun)");
    con.line("  MicClean.exe --calibrate [file]      Rekam 2.5 detik hening dari mic default, simpan profil noise");
    con.line("  MicClean.exe --list-devices          Tampilkan perangkat mic & output yang tersedia");
    con.line("  MicClean.exe --capture-test <detik> [--out folder] [--preset id] [--calibration file] [--device <nama>]");
    con.line("                                       Uji live: rekam raw + processed dari mic (untuk verifikasi)");
    con.line("  MicClean.exe --tray                  Buka langsung tersembunyi di system tray");
    con.line("  MicClean.exe --autostart             Dipakai auto start Windows: buka di tray + langsung aktif");
    con.line("  MicClean.exe --selftest              Jalankan uji numerik DSP (exit code 0 = lulus)");
    con.line("  MicClean.exe --help                  Tampilkan bantuan ini");
    con.line();
    con.line("Opsi --process:");
    con.line("  --preset studio|podcast|noise|recording   Preset (default: studio)");
    con.line("  --calibration <file>                 Profil noise hasil --calibrate untuk spectral suppressor");
    con.line("  --noise <0..100>                     Kekuatan RNNoise (%)");
    con.line("  --spectral <0..100>                  Kekuatan spectral suppressor (%)");
    con.line("  --warmth <dB>                        Low shelf 180 Hz (default +4)");
    con.line("  --mud <dB>                           Peaking 350 Hz (default -2)");
    con.line("  --harsh <dB>                         Peaking 3.2 kHz (default -5)");
    con.line("  --air <dB>                           High shelf 8 kHz (default -2)");
    con.line("  --deess <dB>                         Threshold de-esser (default -26)");
    con.line("  --deess-ratio <n>                    Ratio de-esser (default 3.5)");
    con.line("  --gate <dB>                          Threshold noise gate (default -45)");
    con.line("  --comp <dB>                          Threshold compressor (default -18)");
    con.line("  --makeup <dB>                        Makeup gain compressor (default +5)");
    con.line("  --no-comp                            Matikan compressor");
    con.line("  --no-deess                           Matikan de-esser");
    con.line("  --no-gate                            Matikan noise gate");
    con.line("  --no-rnnoise                         Matikan RNNoise");
    con.line("  --no-eq                              Matikan EQ");
    con.line("  --no-warmth                          Matikan saturasi warmth");
    con.line("  --bits 24|16|float                   Format output WAV (default 24)");
    con.line("  --quiet                              Ringkas: hanya cetak hasil akhir");
}

int cmdProcess(Console& con, const std::vector<std::wstring>& args) {
    if (args.size() < 2) {
        con.line("Error: --process butuh <in.wav> <out.wav>");
        return 2;
    }
    std::wstring inPath = args[0];
    std::wstring outPath = args[1];
    std::string presetId = "studio";
    std::wstring calPath;
    bool quiet = false;
    int outBits = 24;
    DspParams params;
    bool havePreset = false;
    NoiseProfile profile;
    bool haveProfile = false;

    auto needVal = [&](size_t& i, const char* name) -> const std::wstring* {
        if (i + 1 >= args.size()) {
            con.printf("Error: %s butuh nilai\n", name);
            return nullptr;
        }
        return &args[++i];
    };

    for (size_t i = 2; i < args.size(); ++i) {
        std::string a = wideToUtf8(args[i]);
        if (a == "--preset") {
            const std::wstring* v = needVal(i, "--preset");
            if (!v) return 2;
            presetId = wideToUtf8(*v);
            if (!findPreset(presetId)) {
                con.printf("Error: preset tidak dikenal: %s\n", presetId.c_str());
                return 2;
            }
            havePreset = false;
        } else if (a == "--calibration") {
            const std::wstring* v = needVal(i, "--calibration");
            if (!v) return 2;
            calPath = *v;
        } else if (a == "--bits") {
            const std::wstring* v = needVal(i, "--bits");
            if (!v) return 2;
            std::string b = wideToUtf8(*v);
            if (b == "24") outBits = 24;
            else if (b == "16") outBits = 16;
            else if (b == "float" || b == "32f") outBits = 32;
            else { con.printf("Error: --bits harus 24, 16, atau float\n"); return 2; }
        } else if (a == "--quiet") {
            quiet = true;
        } else if (a == "--no-comp" || a == "--no-deess" || a == "--no-gate" || a == "--no-rnnoise" ||
                   a == "--no-eq" || a == "--no-warmth" || a == "--no-hp" || a == "--no-spectral") {
            if (!havePreset) { params = presetParams(presetId); havePreset = true; }
            if (a == "--no-comp") params.compEnable = false;
            if (a == "--no-deess") params.deesserEnable = false;
            if (a == "--no-gate") params.gateEnable = false;
            if (a == "--no-rnnoise") params.rnnoiseEnable = false;
            if (a == "--no-eq") params.eqEnable = false;
            if (a == "--no-warmth") params.warmthEnable = false;
            if (a == "--no-hp") params.hpEnable = false;
            if (a == "--no-spectral") params.spectralEnable = false;
        } else if (a == "--noise" || a == "--spectral" || a == "--warmth" || a == "--mud" || a == "--harsh" ||
                   a == "--air" || a == "--deess" || a == "--gate" || a == "--comp" || a == "--input-gain" ||
                   a == "--output-gain" || a == "--makeup" || a == "--deess-ratio") {
            const std::wstring* v = needVal(i, a.c_str());
            if (!v) return 2;
            if (!havePreset) { params = presetParams(presetId); havePreset = true; }
            float val = static_cast<float>(_wtof(v->c_str()));
            if (a == "--noise") params.rnnoiseStrength = clampf(val / 100.0f, 0.0f, 1.0f);
            else if (a == "--spectral") params.spectralStrength = clampf(val / 100.0f, 0.0f, 1.0f);
            else if (a == "--warmth") params.eqLowDb = val;
            else if (a == "--mud") params.eqMudDb = val;
            else if (a == "--harsh") params.eqHarshDb = val;
            else if (a == "--air") params.eqAirDb = val;
            else if (a == "--deess") params.deesserThresholdDb = val;
            else if (a == "--deess-ratio") params.deesserRatio = val;
            else if (a == "--gate") params.gateThresholdDb = val;
            else if (a == "--comp") params.compThresholdDb = val;
            else if (a == "--makeup") params.compMakeupDb = val;
            else if (a == "--input-gain") params.inputGainDb = val;
            else if (a == "--output-gain") params.outputGainDb = val;
        } else {
            con.printf("Error: opsi tidak dikenal: %s\n", a.c_str());
            return 2;
        }
    }
    if (!havePreset) params = presetParams(presetId);

    if (!calPath.empty()) {
        if (profile.load(wideToUtf8(calPath))) haveProfile = true;
        else con.printf("Peringatan: gagal memuat profil kalibrasi '%s' (lanjut tanpa spectral suppressor)\n", wideToUtf8(calPath).c_str());
    }

    WavData wav;
    std::string err;
    if (!readWavFile(inPath, wav, err)) {
        con.printf("Error: gagal membaca '%s': %s\n", wideToUtf8(inPath).c_str(), err.c_str());
        return 1;
    }
    auto mono = downmixToMono(wav.samples, wav.channels);
    auto mono48 = resampleTo48k(mono, wav.sampleRate);
    if (mono48.empty()) {
        con.line("Error: file audio kosong");
        return 1;
    }

    OfflineResult res = processOffline(mono48, params, haveProfile ? &profile : nullptr);
    if (!writeWavMono(outPath, res.audio.data(), res.audio.size(), kSampleRate, outBits, err)) {
        con.printf("Error: gagal menulis '%s': %s\n", wideToUtf8(outPath).c_str(), err.c_str());
        return 1;
    }

    float peakOut = 0.0f;
    for (float s : res.audio) peakOut = std::max(peakOut, std::fabs(s));

    if (!quiet) {
        con.printf("Input : %s (%d Hz, %d ch, %.2f s)\n", wideToUtf8(inPath).c_str(), wav.sampleRate, wav.channels,
                   static_cast<double>(mono.size()) / std::max(1, wav.sampleRate));
        con.printf("Preset: %s%s\n", presetId.c_str(), haveProfile ? " + kalibrasi" : "");
    }
    con.printf("Output: %s (48000 Hz, mono, %s)\n", wideToUtf8(outPath).c_str(),
               outBits == 24 ? "24-bit" : (outBits == 16 ? "16-bit" : "float32"));
    con.printf("RMS   : in %.2f dBFS -> out %.2f dBFS | peak out %.2f dBFS\n", res.inRmsDb, res.outRmsDb, linToDbD(peakOut));
    con.printf("Proses: latensi %d sampel, RTF %.4f (%s)\n", res.latency, res.rtf, res.rnnoiseReady ? "RNNoise aktif" : "RNNoise GAGAL");
    return 0;
}

int cmdListDevices(Console& con) {
    auto caps = enumerateDevices(true);
    con.line("Perangkat Mikrofon (capture):");
    for (size_t i = 0; i < caps.size(); ++i) {
        con.printf("  [%zu] %s%s\n", i, wideToUtf8(caps[i].name).c_str(), caps[i].isDefault ? "  <default>" : "");
        con.printf("       id: %s\n", wideToUtf8(caps[i].id).c_str());
    }
    auto rends = enumerateDevices(false);
    con.line("Perangkat Output (render):");
    for (size_t i = 0; i < rends.size(); ++i) {
        con.printf("  [%zu] %s%s\n", i, wideToUtf8(rends[i].name).c_str(), rends[i].isDefault ? "  <default>" : "");
        con.printf("       id: %s\n", wideToUtf8(rends[i].id).c_str());
    }
    return 0;
}

std::wstring resolveCaptureDevice(const std::wstring& query, bool& found) {
    found = true;
    if (query.empty()) return std::wstring();
    auto devs = enumerateDevices(true);
    std::wstring q = lowerWide(query);
    for (const auto& d : devs) {
        if (lowerWide(d.id) == q) return d.id;
    }
    for (const auto& d : devs) {
        if (lowerWide(d.name).find(q) != std::wstring::npos) return d.id;
    }
    found = false;
    return std::wstring();
}

int cmdCalibrate(Console& con, const std::vector<std::wstring>& args) {
    std::wstring outFile = L"micclean-calibration.dat";
    std::wstring deviceQuery;
    for (size_t i = 0; i < args.size(); ++i) {
        std::string a = wideToUtf8(args[i]);
        if (a == "--device" && i + 1 < args.size()) {
            deviceQuery = args[++i];
        } else if (a[0] != '-') {
            outFile = args[i];
        }
    }
    bool found = true;
    std::wstring devId = resolveCaptureDevice(deviceQuery, found);
    if (!found) {
        con.printf("Error: mic '%s' tidak ditemukan (lihat --list-devices)\n", wideToUtf8(deviceQuery).c_str());
        return 1;
    }
    EngineConfig cfg;
    cfg.captureDeviceId = devId;
    cfg.monitorEnabled = false;
    cfg.params = presetParams("studio");
    Engine engine;
    std::wstring err;
    if (!engine.start(cfg, err)) {
        con.printf("Error: gagal memulai mic: %s\n", wideToUtf8(err).c_str());
        return 1;
    }
    con.line("Kalibrasi ruangan: rekam 2.5 detik HENING (jangan bicara / ketik)...");
    engine.startCalibration(2.5f);
    NoiseProfile prof;
    float floorDb = 0.0f;
    bool ok = false;
    for (int i = 0; i < 200; ++i) {
        Sleep(50);
        EngineSnapshot snap = engine.snapshot();
        if (!snap.error.empty()) {
            con.printf("Error: %s\n", wideToUtf8(snap.error).c_str());
            engine.stop();
            return 1;
        }
        if (engine.takeCalibrationResult(prof, floorDb)) { ok = true; break; }
    }
    engine.stop();
    if (!ok) {
        con.line("Error: kalibrasi tidak selesai (timeout)");
        return 1;
    }
    std::string saveErr;
    if (!prof.save(wideToUtf8(outFile))) {
        con.printf("Peringatan: gagal menyimpan profil ke '%s'\n", wideToUtf8(outFile).c_str());
    }
    float gateRec = clampf(floorDb + 8.0f, -60.0f, -35.0f);
    con.printf("Noise floor : %.2f dBFS\n", floorDb);
    con.printf("Rekomendasi : threshold gate %.1f dB\n", gateRec);
    con.printf("Profil      : %s (%s)\n", wideToUtf8(outFile).c_str(), prof.valid ? "valid" : "tidak valid");
    return prof.valid ? 0 : 1;
}

int cmdCaptureTest(Console& con, const std::vector<std::wstring>& args) {
    if (args.empty()) {
        con.line("Error: --capture-test butuh <detik>");
        return 2;
    }
    float seconds = static_cast<float>(_wtof(args[0].c_str()));
    if (seconds <= 0.2f) seconds = 3.0f;
    std::wstring outDir = L"capture_test";
    std::string presetId = "studio";
    std::wstring calPath;
    std::wstring deviceQuery;
    bool useCalibration = false;
    bool monitor = false;
    for (size_t i = 1; i < args.size(); ++i) {
        std::string a = wideToUtf8(args[i]);
        if (a == "--out" && i + 1 < args.size()) outDir = args[++i];
        else if (a == "--preset" && i + 1 < args.size()) presetId = wideToUtf8(args[++i]);
        else if (a == "--calibration" && i + 1 < args.size()) { calPath = args[++i]; useCalibration = true; }
        else if (a == "--device" && i + 1 < args.size()) deviceQuery = args[++i];
        else if (a == "--monitor") monitor = true;
        else {
            con.printf("Error: opsi tidak dikenal: %s\n", a.c_str());
            return 2;
        }
    }
    bool found = true;
    std::wstring devId = resolveCaptureDevice(deviceQuery, found);
    if (!found) {
        con.printf("Error: mic '%s' tidak ditemukan\n", wideToUtf8(deviceQuery).c_str());
        return 1;
    }
    std::error_code ec;
    std::filesystem::create_directories(outDir, ec);
    std::wstring rawPath = outDir + L"\\raw.wav";
    std::wstring procPath = outDir + L"\\processed.wav";

    EngineConfig cfg;
    cfg.captureDeviceId = devId;
    cfg.monitorEnabled = monitor;
    cfg.monitorVolume = 0.6f;
    cfg.params = presetParams(presetId);
    NoiseProfile profile;
    bool haveProfile = false;
    if (useCalibration) {
        if (profile.load(wideToUtf8(calPath))) haveProfile = true;
        else con.printf("Peringatan: gagal memuat kalibrasi '%s'\n", wideToUtf8(calPath).c_str());
    }
    Engine engine;
    if (haveProfile) engine.setNoiseProfile(profile);
    std::wstring err;
    if (!engine.start(cfg, err)) {
        con.printf("Error: gagal memulai mic: %s\n", wideToUtf8(err).c_str());
        return 1;
    }
    if (!engine.startRecording(procPath, rawPath, err)) {
        con.printf("Error: %s\n", wideToUtf8(err).c_str());
        engine.stop();
        return 1;
    }
    con.printf("Merekam %.1f detik dari mic (raw + processed)...\n", seconds);
    int totalMs = static_cast<int>(seconds * 1000.0f);
    for (int t = 0; t < totalMs; t += 100) {
        Sleep(100);
        EngineSnapshot snap = engine.snapshot();
        if (!snap.error.empty()) {
            con.printf("Error: %s\n", wideToUtf8(snap.error).c_str());
            break;
        }
    }
    EngineSnapshot snap = engine.snapshot();
    engine.stopRecording();
    engine.stop();
    double dur = static_cast<double>(snap.framesProcessed * kFrameSize) / kSampleRate;
    con.printf("Selesai: %.2f s, %llu frame, latensi %d sampel, monitor underrun %llu\n", dur,
               static_cast<unsigned long long>(snap.framesProcessed), snap.latencySamples,
               static_cast<unsigned long long>(snap.renderUnderruns));
    con.printf("Raw      : %s\n", wideToUtf8(rawPath).c_str());
    con.printf("Processed: %s\n", wideToUtf8(procPath).c_str());
    return snap.error.empty() ? 0 : 1;
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    int argc = 0;
    LPWSTR* argvW = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> args;
    if (argvW) {
        for (int i = 0; i < argc; ++i) args.emplace_back(argvW[i]);
        LocalFree(argvW);
    }
    if (args.empty()) args.emplace_back(L"MicClean.exe");

    std::string cmd;
    if (args.size() >= 2) cmd = wideToUtf8(args[1]);

    if (cmd.empty() || cmd == "--gui") {
        return runGui(hInstance, nCmdShow);
    }
    if (cmd == "--tray") {
        return runGui(hInstance, nCmdShow, true, false);
    }
    if (cmd == "--autostart") {
        return runGui(hInstance, nCmdShow, true, true);
    }

    Console con;
    con.init();

    if (cmd == "--help" || cmd == "-h" || cmd == "/?") {
        printHelp(con);
        return 0;
    }
    if (cmd == "--selftest") {
        int fails = runSelfTest(con);
        return fails == 0 ? 0 : 1;
    }
    if (cmd == "--process") {
        std::vector<std::wstring> rest(args.begin() + 2, args.end());
        return cmdProcess(con, rest);
    }
    if (cmd == "--list-devices") {
        return cmdListDevices(con);
    }
    if (cmd == "--calibrate") {
        std::vector<std::wstring> rest(args.begin() + 2, args.end());
        return cmdCalibrate(con, rest);
    }
    if (cmd == "--capture-test") {
        std::vector<std::wstring> rest(args.begin() + 2, args.end());
        return cmdCaptureTest(con, rest);
    }

    con.printf("Perintah tidak dikenal: %s\n", cmd.c_str());
    con.line("Jalankan 'MicClean.exe --help' untuk daftar perintah.");
    return 2;
}
