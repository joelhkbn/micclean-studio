#pragma once
#include <string>
#include <vector>
#include "dsp/params.h"

namespace mc {

struct Preset {
    std::string id;
    std::string name;
    std::string tagline;
    DspParams params;
};

const std::vector<Preset>& presets();
const Preset* findPreset(const std::string& idOrName);
DspParams presetParams(const std::string& id);

} // namespace mc
