#pragma once
#include <complex>
#include "dsp_common.h"

namespace mc {

struct Biquad {
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    double z1 = 0.0, z2 = 0.0;

    void reset() { z1 = 0.0; z2 = 0.0; }
    void setIdentity() { b0 = 1.0; b1 = b2 = a1 = a2 = 0.0; }

    inline float process(float x) {
        double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return static_cast<float>(y);
    }

    static Biquad peaking(double fs, double f0, double q, double gainDb) {
        double A = std::pow(10.0, gainDb / 40.0);
        double w0 = 2.0 * kPi * f0 / fs;
        double alpha = std::sin(w0) / (2.0 * q);
        double cw = std::cos(w0);
        double a0 = 1.0 + alpha / A;
        Biquad bq;
        bq.b0 = (1.0 + alpha * A) / a0;
        bq.b1 = (-2.0 * cw) / a0;
        bq.b2 = (1.0 - alpha * A) / a0;
        bq.a1 = (-2.0 * cw) / a0;
        bq.a2 = (1.0 - alpha / A) / a0;
        return bq;
    }

    static Biquad lowShelf(double fs, double f0, double q, double gainDb) {
        double A = std::pow(10.0, gainDb / 40.0);
        double w0 = 2.0 * kPi * f0 / fs;
        double alpha = std::sin(w0) / (2.0 * q);
        double cw = std::cos(w0);
        double s = 2.0 * std::sqrt(A) * alpha;
        double a0 = (A + 1.0) + (A - 1.0) * cw + s;
        Biquad bq;
        bq.b0 = A * ((A + 1.0) - (A - 1.0) * cw + s) / a0;
        bq.b1 = 2.0 * A * ((A - 1.0) - (A + 1.0) * cw) / a0;
        bq.b2 = A * ((A + 1.0) - (A - 1.0) * cw - s) / a0;
        bq.a1 = -2.0 * ((A - 1.0) + (A + 1.0) * cw) / a0;
        bq.a2 = ((A + 1.0) + (A - 1.0) * cw - s) / a0;
        return bq;
    }

    static Biquad highShelf(double fs, double f0, double q, double gainDb) {
        double A = std::pow(10.0, gainDb / 40.0);
        double w0 = 2.0 * kPi * f0 / fs;
        double alpha = std::sin(w0) / (2.0 * q);
        double cw = std::cos(w0);
        double s = 2.0 * std::sqrt(A) * alpha;
        double a0 = (A + 1.0) - (A - 1.0) * cw + s;
        Biquad bq;
        bq.b0 = A * ((A + 1.0) + (A - 1.0) * cw + s) / a0;
        bq.b1 = -2.0 * A * ((A - 1.0) + (A + 1.0) * cw) / a0;
        bq.b2 = A * ((A + 1.0) + (A - 1.0) * cw - s) / a0;
        bq.a1 = 2.0 * ((A - 1.0) - (A + 1.0) * cw) / a0;
        bq.a2 = ((A + 1.0) - (A - 1.0) * cw - s) / a0;
        return bq;
    }

    static Biquad highPass(double fs, double f0, double q) {
        double w0 = 2.0 * kPi * f0 / fs;
        double alpha = std::sin(w0) / (2.0 * q);
        double cw = std::cos(w0);
        double a0 = 1.0 + alpha;
        Biquad bq;
        bq.b0 = (1.0 + cw) / 2.0 / a0;
        bq.b1 = -(1.0 + cw) / a0;
        bq.b2 = (1.0 + cw) / 2.0 / a0;
        bq.a1 = -2.0 * cw / a0;
        bq.a2 = (1.0 - alpha) / a0;
        return bq;
    }

    static Biquad bandPass(double fs, double f0, double q) {
        double w0 = 2.0 * kPi * f0 / fs;
        double alpha = std::sin(w0) / (2.0 * q);
        double cw = std::cos(w0);
        double a0 = 1.0 + alpha;
        Biquad bq;
        bq.b0 = alpha / a0;
        bq.b1 = 0.0;
        bq.b2 = -alpha / a0;
        bq.a1 = -2.0 * cw / a0;
        bq.a2 = (1.0 - alpha) / a0;
        return bq;
    }

    static Biquad lowPass(double fs, double f0, double q) {
        double w0 = 2.0 * kPi * f0 / fs;
        double alpha = std::sin(w0) / (2.0 * q);
        double cw = std::cos(w0);
        double a0 = 1.0 + alpha;
        Biquad bq;
        bq.b0 = (1.0 - cw) / 2.0 / a0;
        bq.b1 = (1.0 - cw) / a0;
        bq.b2 = (1.0 - cw) / 2.0 / a0;
        bq.a1 = -2.0 * cw / a0;
        bq.a2 = (1.0 - alpha) / a0;
        return bq;
    }

    double magnitudeDb(double f, double fs) const {
        double w = 2.0 * kPi * f / fs;
        std::complex<double> z = std::polar(1.0, -w);
        std::complex<double> num = b0 + b1 * z + b2 * z * z;
        std::complex<double> den = 1.0 + a1 * z + a2 * z * z;
        return 20.0 * std::log10(std::abs(num / den) + 1e-12);
    }
};

} // namespace mc
