#pragma once

#include <stdint.h>

namespace Inverter::JubileeShe {

inline constexpr int TABLE_COUNT = 56;
inline constexpr float TABLE_MAX_M = 1.10f;
inline constexpr float TABLE_STEP_M = 0.02f;
inline constexpr float M_SCALE = 0.90689968211710892527f;
inline constexpr float SIX_STEP_M = 1.1026577908435840981f;

struct Angles {
    uint8_t count;
    float radians[4];
};

Angles anglesForPulses(uint8_t pulses, float modulation);
float phaseOffsetRadians(uint8_t pulses);

} // namespace Inverter::JubileeShe
