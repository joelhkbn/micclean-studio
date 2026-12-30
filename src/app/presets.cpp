#include "app/presets.h"
#include <algorithm>
#include <cctype>

namespace mc {

static std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

const std::vector<Preset>& presets() {
    static const std::vector<Preset> list = [] {
        std::vector<Preset> v;

        Preset studio;
        studio.id = "studio";
        studio.name = "Studio Vokal";
        studio.tagline = "Hangat, berisi, bebas cempreng - default mic laptop";
        studio.params = DspParams{};
        v.push_back(studio);

        Preset podcast;
        podcast.id = "podcast";
        podcast.name = "Podcast";
        podcast.tagline = "Lebih natural, kompresi ringan untuk ngobrol panjang";
        podcast.params = DspParams{};
        podcast.params.rnnoiseStrength = 0.78f;
        podcast.params.spectralStrength = 0.45f;
        podcast.params.eqLowDb = 3.0f;
        podcast.params.eqMudDb = -1.5f;
        podcast.params.eqHarshDb = -3.5f;
        podcast.params.eqAirDb = -1.0f;
        podcast.params.deesserThresholdDb = -24.0f;
        podcast.params.deesserRatio = 3.0f;
        podcast.params.warmthDrive = 0.35f;
        podcast.params.gateThresholdDb = -48.0f;
        podcast.params.gateFloorDb = -20.0f;
        podcast.params.compThresholdDb = -20.0f;
        podcast.params.compRatio = 2.5f;
        podcast.params.compMakeupDb = 5.0f;
        v.push_back(podcast);

        Preset noisy;
        noisy.id = "noise";
        noisy.name = "Noise Berat";
        noisy.tagline = "Kipas/AC/keramaian kencang - pembersihan maksimal";
        noisy.params = DspParams{};
        noisy.params.rnnoiseStrength = 0.96f;
        noisy.params.spectralStrength = 0.85f;
        noisy.params.eqLowDb = 4.0f;
        noisy.params.eqMudDb = -2.0f;
        noisy.params.eqHarshDb = -5.0f;
        noisy.params.eqAirDb = -2.5f;
        noisy.params.deesserThresholdDb = -28.0f;
        noisy.params.deesserRatio = 4.0f;
        noisy.params.warmthDrive = 0.20f;
        noisy.params.gateThresholdDb = -40.0f;
        noisy.params.gateFloorDb = -30.0f;
        noisy.params.compThresholdDb = -18.0f;
        noisy.params.compRatio = 3.0f;
        noisy.params.compMakeupDb = 5.0f;
        v.push_back(noisy);

        Preset rec;
        rec.id = "recording";
        rec.name = "Rekaman Bersih";
        rec.tagline = "Netral ala studio recording, gate lembut";
        rec.params = DspParams{};
        rec.params.rnnoiseStrength = 0.88f;
        rec.params.spectralStrength = 0.55f;
        rec.params.eqLowDb = 3.0f;
        rec.params.eqMudDb = -2.0f;
        rec.params.eqHarshDb = -4.5f;
        rec.params.eqAirDb = -1.5f;
        rec.params.deesserThresholdDb = -26.0f;
        rec.params.deesserRatio = 3.5f;
        rec.params.warmthDrive = 0.15f;
        rec.params.gateThresholdDb = -50.0f;
        rec.params.gateFloorDb = -18.0f;
        rec.params.compThresholdDb = -18.0f;
        rec.params.compRatio = 2.5f;
        rec.params.compMakeupDb = 4.0f;
        v.push_back(rec);

        return v;
    }();
    return list;
}

const Preset* findPreset(const std::string& idOrName) {
    std::string key = lower(idOrName);
    for (const auto& p : presets()) {
        if (lower(p.id) == key || lower(p.name) == key) return &p;
    }
    return nullptr;
}

DspParams presetParams(const std::string& id) {
    const Preset* p = findPreset(id);
    if (p) return p->params;
    return presets().front().params;
}

} // namespace mc
