#pragma once
#include <complex>
#include <vector>

namespace mc {

void fft(std::vector<std::complex<float>>& a, bool inverse);

} // namespace mc
