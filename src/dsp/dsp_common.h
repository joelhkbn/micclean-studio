#pragma once
#include <cmath>
#include <algorithm>
#include <cstdint>

namespace mc {

constexpr double kPi = 3.14159265358979323846;
constexpr int kSampleRate = 48000;
constexpr int kFrameSize = 480;

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline double clampd(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float dbToLin(float db) { return std::pow(10.0f, db / 20.0f); }
inline float linToDb(float lin) { return 20.0f * std::log10(std::max(lin, 1e-9f)); }
inline double dbToLinD(double db) { return std::pow(10.0, db / 20.0); }
inline double linToDbD(double lin) { return 20.0 * std::log10(std::max(lin, 1e-12)); }

} // namespace mc
