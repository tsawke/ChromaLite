#include "../src/ColorRamp.h"
#include "../src/Localization.h"

#include <cstdlib>
#include <cmath>
#include <iostream>

using chromalite::BuildGammaRamp;
using chromalite::DisplayTuning;

namespace {

void Require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "Test failed: " << message << '\n';
        std::exit(1);
    }
}

} // namespace

int main() {
    const DisplayTuning neutral{};
    const auto identity = BuildGammaRamp(neutral);
    Require(identity.red.front() == 0, "neutral ramp must start at zero");
    Require(identity.red.back() == 65535, "neutral ramp must end at full scale");
    Require(identity.red == identity.green, "neutral red and green ramps must match");
    Require(identity.green == identity.blue, "neutral green and blue ramps must match");

    for (std::size_t i = 1; i < identity.red.size(); ++i) {
        Require(identity.red[i] >= identity.red[i - 1], "neutral ramp must be monotonic");
    }

    DisplayTuning warm = neutral;
    warm.warmth = 100;
    const auto warmRamp = BuildGammaRamp(warm);
    Require(warmRamp.red[200] > warmRamp.green[200], "warmth must reduce green relative to red");
    Require(warmRamp.green[200] > warmRamp.blue[200], "warmth must reduce blue relative to green");

    DisplayTuning brighter = neutral;
    brighter.brightness = 70;
    const auto brightRamp = BuildGammaRamp(brighter);
    Require(brightRamp.red[100] > identity.red[100], "brightness must raise midtones");

    DisplayTuning higherGamma = neutral;
    higherGamma.gamma = 180;
    const auto gammaRamp = BuildGammaRamp(higherGamma);
    Require(gammaRamp.red[100] > identity.red[100], "higher gamma must raise midtones");

    for (std::size_t index = 0; index < static_cast<std::size_t>(chromalite::TextId::Count); ++index) {
        const auto id = static_cast<chromalite::TextId>(index);
        const wchar_t* chinese = chromalite::Translate(chromalite::UiLanguage::Chinese, id);
        const wchar_t* english = chromalite::Translate(chromalite::UiLanguage::English, id);
        Require(chinese != nullptr && chinese[0] != L'\0', "Chinese translation must be present");
        Require(english != nullptr && english[0] != L'\0', "English translation must be present");
    }

    std::cout << "Color ramp and localization tests passed.\n";
    return 0;
}
