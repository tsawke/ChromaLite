#pragma once

#include "AppTypes.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace chromalite {

struct GammaRamp {
    std::array<std::uint16_t, 256> red{};
    std::array<std::uint16_t, 256> green{};
    std::array<std::uint16_t, 256> blue{};
};

inline GammaRamp BuildGammaRamp(const DisplayTuning& tuning) {
    GammaRamp ramp;

    const double brightnessOffset = (std::clamp(tuning.brightness, 0, 100) - 50.0) / 280.0;
    const double contrastFactor = 0.65 + std::clamp(tuning.contrast, 0, 100) * 0.007;
    const double gammaValue = std::clamp(tuning.gamma, 60, 240) / 100.0;
    const double warm = std::clamp(tuning.warmth, 0, 100) / 100.0;
    const std::array<double, 3> gains = {1.0, 1.0 - 0.10 * warm, 1.0 - 0.34 * warm};

    auto sample = [&](int index, double gain) -> std::uint16_t {
        const double input = index / 255.0;
        const double contrasted = (input - 0.5) * contrastFactor + 0.5 + brightnessOffset;
        const double corrected = std::pow(std::clamp(contrasted, 0.0, 1.0), 1.0 / gammaValue);
        const double output = std::clamp(corrected * gain, 0.0, 1.0);
        return static_cast<std::uint16_t>(std::lround(output * 65535.0));
    };

    for (int i = 0; i < 256; ++i) {
        ramp.red[i] = sample(i, gains[0]);
        ramp.green[i] = sample(i, gains[1]);
        ramp.blue[i] = sample(i, gains[2]);
    }
    return ramp;
}

} // namespace chromalite
