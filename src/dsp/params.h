#pragma once

namespace mc {

struct DspParams {
    bool hpEnable = true;

    bool rnnoiseEnable = true;
    float rnnoiseStrength = 0.90f;   // 0..1 (wet mix)

    bool spectralEnable = true;
    float spectralStrength = 0.60f;  // 0..1

    bool eqEnable = true;
    float eqLowDb = 4.0f;            // low shelf 180 Hz (warmth)
    float eqMudDb = -2.0f;           // peaking 350 Hz Q 1.0 (mud)
    float eqHarshDb = -5.0f;         // peaking 3200 Hz Q 1.2 (cempreng)
    float eqAirDb = -2.0f;           // high shelf 8000 Hz (air/sibilance)

    bool deesserEnable = true;
    float deesserThresholdDb = -26.0f;
    float deesserRatio = 3.5f;

    bool warmthEnable = true;
    float warmthDrive = 0.25f;       // 0..1

    bool gateEnable = true;
    float gateThresholdDb = -45.0f;
    float gateFloorDb = -24.0f;

    bool compEnable = true;
    float compThresholdDb = -18.0f;
    float compRatio = 3.0f;
    float compMakeupDb = 6.0f;

    float limiterCeilingDb = -1.0f;
    float inputGainDb = 0.0f;
    float outputGainDb = 0.0f;

    bool bypass = false;
};

} // namespace mc
