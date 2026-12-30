#pragma once
#include <vector>

namespace mc {

// Offline sample-rate conversion to 48 kHz mono using a windowed-sinc kernel.
std::vector<float> resampleTo48k(const std::vector<float>& in, int inRate);

} // namespace mc
