#!/usr/bin/env python3
"""Generate provisional 5P/7P/9P SHE tables for the Jubilee modulation experiment."""

import math
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
OUTPUT = ROOT / "Images/Gen7FW/MainProcessor/Src/Inverter/Control/JubileeShe.cpp"
TABLE_MAX_M = 1.10
TABLE_STEP = 0.02
TABLE_COUNT = round(TABLE_MAX_M / TABLE_STEP) + 1
M_SCALE = math.pi / (2.0 * math.sqrt(3.0))


def coefficients(angles, harmonics):
    result = []
    for harmonic in harmonics:
        value = 1.0 + 2.0 * sum(
            (-1.0) ** (index + 1) * math.cos(harmonic * angle)
            for index, angle in enumerate(angles)
        )
        result.append(value)
    return np.array(result)


def residual(angles, modulation, polarity, harmonics):
    values = coefficients(angles, harmonics)
    values[0] -= polarity * modulation * M_SCALE
    return values


def jacobian(angles, harmonics):
    matrix = np.zeros((len(angles), len(angles)))
    for row, harmonic in enumerate(harmonics):
        for column, angle in enumerate(angles):
            matrix[row, column] = (
                -2.0 * harmonic * (-1.0) ** (column + 1)
                * math.sin(harmonic * angle)
            )
    return matrix


def valid(angles):
    return (
        np.all(np.isfinite(angles))
        and np.all(angles > 0.0)
        and np.all(angles < math.pi / 2.0)
        and np.all(np.diff(angles) > 1e-6)
    )


def solve(seed, modulation, polarity, harmonics):
    angles = np.array(seed, dtype=float)
    best = angles.copy()
    best_error = math.inf
    for _ in range(40):
        error = residual(angles, modulation, polarity, harmonics)
        norm = float(np.linalg.norm(error))
        if norm < best_error and valid(angles):
            best = angles.copy()
            best_error = norm
        if norm < 1e-11 and valid(angles):
            return angles
        delta = np.linalg.solve(jacobian(angles, harmonics), -error)
        accepted = False
        for scale in [1.0, 0.5, 0.25, 0.125, 0.0625, 0.03125]:
            candidate = angles + scale * delta
            if not valid(candidate):
                continue
            candidate_error = float(np.linalg.norm(
                residual(candidate, modulation, polarity, harmonics)
            ))
            if candidate_error < norm:
                angles = candidate
                accepted = True
                break
        if not accepted:
            break
    if best_error < 1e-8:
        return best
    raise RuntimeError(
        f"SHE solve failed: m={modulation:.4f}, error={best_error:.3e}, "
        f"angles={np.degrees(best)}"
    )


def make_table(angle_count, polarity, seed_degrees, center_m=0.8,
               min_index=0, max_index=TABLE_COUNT - 1):
    harmonics = [1, 5, 7, 11][:angle_count]
    seed = np.radians(seed_degrees)
    center = solve(seed, center_m, polarity, harmonics)
    table = [None] * TABLE_COUNT
    center_index = round(center_m / TABLE_STEP)
    table[center_index] = center
    for index in range(center_index + 1, max_index + 1):
        table[index] = solve(table[index - 1], index * TABLE_STEP, polarity, harmonics)
    for index in range(center_index - 1, min_index - 1, -1):
        table[index] = solve(table[index + 1], index * TABLE_STEP, polarity, harmonics)
    for index in range(min_index):
        table[index] = table[min_index]
    for index in range(max_index + 1, TABLE_COUNT):
        table[index] = table[max_index]

    max_residual = 0.0
    max_step = 0.0
    for index in range(min_index, max_index + 1):
        angles = table[index]
        error = float(np.linalg.norm(residual(
            angles, index * TABLE_STEP, polarity, harmonics
        )))
        max_residual = max(max_residual, error)
        if index > min_index:
            max_step = max(max_step, float(np.max(np.abs(angles - table[index - 1]))))
    if max_residual > 1e-7:
        raise RuntimeError(f"SHE residual {max_residual:.3e}")
    if max_step > math.radians(15.0):
        raise RuntimeError(f"SHE branch discontinuity {math.degrees(max_step):.3f} deg")
    print(
        f"{2 * angle_count + 1}P: polarity={polarity:+.0f}, "
        f"max residual={max_residual:.3e}, max step={math.degrees(max_step):.3f} deg"
    )
    return np.array(table)


def format_table(name, table):
    lines = [f"static const float {name}[TABLE_COUNT][4] = {{"]
    for angles in table:
        values = list(angles) + [0.0] * (4 - len(angles))
        lines.append("    {" + ", ".join(f"{value:.10e}f" for value in values) + "},")
    lines.append("};")
    return "\n".join(lines)


def main():
    tables = {
        "SHE_5P": make_table(
            2, 1.0, [23.604, 38.823], center_m=0.96, min_index=45, max_index=51
        ),
        "SHE_7P": make_table(
            3, -1.0, [16.246, 37.639, 46.007], min_index=1, max_index=51
        ),
        "SHE_9P": make_table(
            4, 1.0, [11.940, 22.715, 41.825, 48.405], min_index=1, max_index=50
        ),
    }
    body = """// Generated by Tools/generate_jubilee_she.py. Do not edit by hand.
#include "Inverter/Control/JubileeShe.h"

#include <algorithm>
#include <cmath>

namespace Inverter::JubileeShe {
namespace {
"""
    body += "\n\n".join(format_table(name, table) for name, table in tables.items())
    body += """

Angles interpolate(const float (*table)[4], uint8_t count, float modulation) {
    if (!std::isfinite(modulation)) modulation = 0.0f;
    modulation = std::clamp(modulation, 0.0f, TABLE_MAX_M);
    const float position = modulation / TABLE_STEP_M;
    int index = static_cast<int>(position);
    if (index >= TABLE_COUNT - 1) index = TABLE_COUNT - 2;
    const float fraction = position - static_cast<float>(index);
    Angles result{};
    result.count = count;
    for (uint8_t i = 0; i < count; ++i) {
        result.radians[i] = table[index][i] + fraction *
            (table[index + 1][i] - table[index][i]);
    }
    return result;
}
Angles wideThree(float modulation) {
    if (!std::isfinite(modulation)) modulation = 0.0f;
    const float clamped = std::clamp(modulation, 0.0f, SIX_STEP_M);
    const float target = clamped * M_SCALE;
    const float cosine = std::clamp((1.0f - target) * 0.5f, -1.0f, 1.0f);
    Angles result{};
    result.count = 1;
    result.radians[0] = std::acos(cosine);
    return result;
}
} // namespace

Angles anglesForPulses(uint8_t pulses, float modulation) {
    switch (pulses) {
        case 5:
            return interpolate(SHE_5P, 2, std::clamp(modulation, 0.90f, 1.02f));
        case 7:
            return interpolate(SHE_7P, 3, std::clamp(modulation, 0.0f, 1.02f));
        case 9:
            return interpolate(SHE_9P, 4, std::clamp(modulation, 0.0f, 1.00f));
        case 3: return wideThree(modulation);
        case 1:
        default: {
            Angles result{};
            return result;
        }
    }
}

float phaseOffsetRadians(uint8_t pulses) {
    constexpr float HALF_PI = 1.57079632679489661923f;
    return pulses == 7 ? -HALF_PI : HALF_PI;
}

} // namespace Inverter::JubileeShe
"""
    OUTPUT.write_text(body)
    print(f"Wrote {OUTPUT}")


if __name__ == "__main__":
    main()
