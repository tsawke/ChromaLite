#pragma once

#include <string>
#include <vector>

namespace chromalite {

enum class UiLanguage {
    Chinese = 0,
    English = 1,
};

struct DisplayTuning {
    int brightness = 50;  // 0..100, neutral at 50
    int contrast = 50;    // 0..100, neutral at 50
    int gamma = 100;      // 60..240, displayed as gamma / 100
    int warmth = 0;       // 0..100
    int backlight = 50;   // 0..100, DDC/CI hardware brightness

    bool operator==(const DisplayTuning&) const = default;
};

struct Preset {
    std::wstring name;
    DisplayTuning tuning;
    int hotkeySlot = 1;   // Ctrl + Alt + 1..9
};

struct AppSettings {
    DisplayTuning current;
    std::vector<Preset> presets;
    UiLanguage language = UiLanguage::English;
    bool targetAllMonitors = true;
    int selectedMonitor = 0;
    bool startWithWindows = false;
    bool firstTrayHintShown = false;
};

} // namespace chromalite
