#include "../src/ColorRamp.h"

#include <cassert>
#include <cmath>
#include <iostream>

using chromalite::BuildGammaRamp;
using chromalite::DisplayTuning;

int main() {
    const DisplayTuning neutral{};
    const auto identity = BuildGammaRamp(neutral);
    assert(identity.red.front() == 0);
    assert(identity.red.back() == 65535);
    assert(identity.red == identity.green);
    assert(identity.green == identity.blue);

    for (std::size_t i = 1; i < identity.red.size(); ++i) {
        assert(identity.red[i] >= identity.red[i - 1]);
    }

    DisplayTuning warm = neutral;
    warm.warmth = 100;
    const auto warmRamp = BuildGammaRamp(warm);
    assert(warmRamp.red[200] > warmRamp.green[200]);
    assert(warmRamp.green[200] > warmRamp.blue[200]);

    DisplayTuning brighter = neutral;
    brighter.brightness = 70;
    const auto brightRamp = BuildGammaRamp(brighter);
    assert(brightRamp.red[100] > identity.red[100]);

    DisplayTuning higherGamma = neutral;
    higherGamma.gamma = 180;
    const auto gammaRamp = BuildGammaRamp(higherGamma);
    assert(gammaRamp.red[100] > identity.red[100]);

    std::cout << "Color ramp tests passed.\n";
    return 0;
}
