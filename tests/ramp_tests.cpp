#include "../src/ColorRamp.h"
#include "../src/HotkeyUtils.h"
#include "../src/Localization.h"
#include "../src/PresetPack.h"
#include "../src/SimpleJson.h"

#include <cstdlib>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <utility>

using chromalite::BuildGammaRamp;
using chromalite::DisplayTuning;

namespace {

void Require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "Test failed: " << message << '\n';
        std::exit(1);
    }
}

std::string ReadFile(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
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

    const auto jsonResult = chromalite::json::Parse(R"({"text":"\u4f60\u597d","value":1.25})");
    Require(jsonResult.Ok(), "JSON parser must accept Unicode escapes");
    Require(jsonResult.value->At("text").AsString() == "\xE4\xBD\xA0\xE5\xA5\xBD", "JSON parser must decode Unicode escapes as UTF-8");

    const auto parsedShortcut = chromalite::ParseHotkey(L"Ctrl+Shift+Home");
    Require(parsedShortcut.has_value(), "supported shortcut must parse");
    Require(chromalite::ParseHotkey(chromalite::FormatHotkey(*parsedShortcut)) == parsedShortcut, "shortcut text must round-trip");
    Require(!chromalite::ParseHotkey(L"F12").has_value(), "F12 must be rejected");
    Require(!chromalite::ParseHotkey(L"F10garbage").has_value(), "function-key text must be consumed completely");
    Require(!chromalite::IsHotkeyValid({chromalite::HotkeyControl, 0x1B}), "unsupported virtual keys must be rejected");

    chromalite::PresetPack tarkov;
    std::wstring packError;
    Require(
        chromalite::LoadPresetPack(std::filesystem::path(L"presets") / L"tarkov.json", tarkov, packError),
        "tarkov preset pack must load");
    Require(tarkov.name == L"tarkov", "tarkov pack name must match");
    Require(tarkov.presets.size() == 4, "tarkov pack must contain default plus three profiles");
    Require(tarkov.presets[0].isDefault, "first tarkov profile must be default");
    Require(!tarkov.presets[0].applyBacklight, "tarkov profiles must leave hardware backlight unchanged");
    Require(tarkov.presets[1].name == L"indoor", "indoor profile must be present");
    Require(tarkov.presets[1].tuning.contrast == 1600, "indoor contrast must be exact");
    Require(tarkov.presets[1].tuning.gamma == 260, "indoor Gamma must match the reference image");
    Require(tarkov.presets[1].hotkey.virtualKey == 0x79, "indoor shortcut must be F10");
    Require(tarkov.presets[2].tuning.gamma == 210, "night Gamma must match the reference image");
    Require(tarkov.presets[2].tuning.contrast == 1300, "night contrast must be exact");
    Require(tarkov.presets[2].hotkey.virtualKey == 0x7A, "night shortcut must be F11");
    Require(tarkov.presets[3].tuning.brightness == 55, "outdoor brightness must be +5 percent");
    Require(tarkov.presets[3].tuning.contrast == 1180, "outdoor contrast must be exact");
    Require(tarkov.presets[3].hotkey.virtualKey == 0x78, "outdoor shortcut must be F9");

    const std::filesystem::path roundTripPath = std::filesystem::path(L"build") / L"tarkov-roundtrip.json";
    Require(chromalite::SavePresetPack(roundTripPath, tarkov, packError), "tarkov pack must export");
    const auto exportedTarkovJson = chromalite::json::Parse(ReadFile(roundTripPath));
    Require(exportedTarkovJson.Ok(), "exported tarkov pack must be valid JSON");
    Require(
        std::abs(exportedTarkovJson.value->At("presets").At(1).At("adjustments").At("contrast").AsNumber() - 1.6) < 0.000001,
        "indoor contrast must export as exactly 1.6");
    chromalite::PresetPack roundTrip;
    Require(chromalite::LoadPresetPack(roundTripPath, roundTrip, packError), "exported pack must import again");
    Require(roundTrip.presets.size() == tarkov.presets.size(), "round-trip preset count must match");
    Require(roundTrip.presets[1].hotkey == tarkov.presets[1].hotkey, "round-trip shortcut must match");
    Require(roundTrip.presets[1].tuning.gamma == tarkov.presets[1].tuning.gamma, "round-trip tuning must match");
    Require(!roundTrip.presets[1].applyBacklight, "null backlight behavior must round-trip");

    tarkov.presets[0].tuning.contrast = 666;
    Require(chromalite::SavePresetPack(roundTripPath, tarkov, packError), "edge contrast must export");
    Require(chromalite::LoadPresetPack(roundTripPath, roundTrip, packError), "edge contrast export must import");
    Require(roundTrip.presets[0].tuning.contrast == 666, "contrast must round-trip without precision loss");

    chromalite::Preset sameName = tarkov.presets[1];
    sameName.name = tarkov.presets[0].name;
    const auto currentPack = chromalite::MakeCurrentPresetPack(L"same-name", tarkov.presets[0], sameName);
    Require(currentPack.presets.size() == 2, "same-name current preset must not replace default");
    Require(currentPack.presets[0].isDefault && !currentPack.presets[1].isDefault, "current export must keep exactly one default");
    Require(chromalite::SavePresetPack(roundTripPath, currentPack, packError), "same-name current pack must export");

    chromalite::PresetPack invalidNames = currentPack;
    invalidNames.presets[1].name = L"broken\nname";
    Require(!chromalite::SavePresetPack(roundTripPath, invalidNames, packError), "control characters in names must be rejected");

    chromalite::PresetPack longDuplicateIds = currentPack;
    longDuplicateIds.presets[0].name.assign(80, L'a');
    longDuplicateIds.presets[1].name.assign(80, L'a');
    Require(chromalite::SavePresetPack(roundTripPath, longDuplicateIds, packError), "duplicate long names must export");
    const auto longIdJson = chromalite::json::Parse(ReadFile(roundTripPath));
    Require(longIdJson.Ok(), "long-name export must be valid JSON");
    const auto& longIdPresets = longIdJson.value->At("presets").AsArray();
    Require(longIdPresets[0].At("id").AsString().size() <= 80, "first generated id must fit schema");
    Require(longIdPresets[1].At("id").AsString().size() <= 80, "deduplicated id must fit schema");

    chromalite::PresetPack missingDefault = currentPack;
    for (auto& preset : missingDefault.presets) preset.isDefault = false;
    Require(!chromalite::SavePresetPack(roundTripPath, missingDefault, packError), "packs without default must be rejected");

    chromalite::PresetPack duplicateShortcut = tarkov;
    duplicateShortcut.presets[2].hotkey = duplicateShortcut.presets[1].hotkey;
    Require(!chromalite::SavePresetPack(roundTripPath, duplicateShortcut, packError), "duplicate shortcuts must be rejected");

    chromalite::PresetPack tooMany = currentPack;
    while (tooMany.presets.size() <= chromalite::kMaximumPresets) {
        chromalite::Preset extra = tooMany.presets.back();
        extra.name += L" copy";
        extra.hotkey = {};
        extra.isDefault = false;
        tooMany.presets.push_back(std::move(extra));
    }
    Require(!chromalite::SavePresetPack(roundTripPath, tooMany, packError), "packs above the preset limit must be rejected");

    std::cout << "Color ramp, localization, JSON and preset pack tests passed.\n";
    return 0;
}
