#pragma once

#include <cstddef>
#include <string>
#include <cstdint>
#include <vector>

namespace chromalite {

inline constexpr std::size_t kMaximumPresets = 10; // One default plus up to nine custom presets.

enum class UiLanguage {
    Chinese = 0,
    English = 1,
};

enum class BuiltInPreset {
    None = 0,
    ClearDay = 1,
    SoftNight = 2,
    CinemaBoost = 3,
};

struct DisplayTuning {
    int brightness = 50;  // 0..100, displayed as -50%..+50%
    int contrast = 1000;  // 650..1700, displayed as contrast / 1000
    int gamma = 100;      // 60..300, displayed as gamma / 100
    int warmth = 0;       // 0..100
    int backlight = 50;   // 0..100, DDC/CI hardware brightness

    bool operator==(const DisplayTuning&) const = default;
};

enum HotkeyModifier : std::uint32_t {
    HotkeyAlt = 0x0001,
    HotkeyControl = 0x0002,
    HotkeyShift = 0x0004,
    HotkeyWin = 0x0008,
};

struct HotkeyBinding {
    std::uint32_t modifiers = 0;
    std::uint32_t virtualKey = 0;

    [[nodiscard]] bool IsAssigned() const { return virtualKey != 0; }
    bool operator==(const HotkeyBinding&) const = default;
};

struct Preset {
    std::wstring name;
    DisplayTuning tuning;
    HotkeyBinding hotkey;
    bool isDefault = false;
    bool applyBacklight = true;
    BuiltInPreset builtIn = BuiltInPreset::None;
};

struct AppSettings {
    DisplayTuning current;
    std::vector<Preset> presets;
    std::wstring presetPackName = L"ChromaLite";
    std::wstring presetPackDescription = L"ChromaLite preset pack";
    UiLanguage language = UiLanguage::English;
    bool targetAllMonitors = true;
    int selectedMonitor = 0;
    bool startWithWindows = false;
    bool firstTrayHintShown = false;
};

} // namespace chromalite
