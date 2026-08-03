#include "SettingsStore.h"

#include "Localization.h"

#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <array>
#include <filesystem>

namespace chromalite {

namespace {

constexpr int kContrastDataVersion = 3;
constexpr int kSettingsDataVersion = 4;

std::wstring PresetSection(int index) {
    return L"Preset" + std::to_wstring(index);
}

HotkeyBinding Hotkey(std::uint32_t modifiers, std::uint32_t virtualKey) {
    return {modifiers, virtualKey};
}

Preset MakePreset(
    const wchar_t* name,
    int brightness,
    int contrast,
    int gamma,
    int warmth,
    int backlight,
    HotkeyBinding hotkey,
    bool isDefault = false,
    bool applyBacklight = true,
    BuiltInPreset builtIn = BuiltInPreset::None) {
    Preset preset;
    preset.name = name;
    preset.tuning = {brightness, contrast, gamma, warmth, backlight};
    preset.hotkey = hotkey;
    preset.isDefault = isDefault;
    preset.applyBacklight = applyBacklight;
    preset.builtIn = builtIn;
    return preset;
}

UiLanguage DetectSystemLanguage() {
    const LANGID language = GetUserDefaultUILanguage();
    return PRIMARYLANGID(language) == LANG_CHINESE ? UiLanguage::Chinese : UiLanguage::English;
}

std::vector<Preset> DefaultPresets(UiLanguage language) {
    return {
        MakePreset(L"default", 50, 1000, 100, 0, 50, Hotkey(HotkeyControl | HotkeyAlt, L'0'), true, false),
        MakePreset(Translate(language, TextId::ClearDay), 50, 1000, 100, 0, 55,
            Hotkey(HotkeyControl | HotkeyAlt, L'1'), false, true, BuiltInPreset::ClearDay),
        MakePreset(Translate(language, TextId::SoftNight), 42, 986, 92, 58, 25,
            Hotkey(HotkeyControl | HotkeyAlt, L'2'), false, true, BuiltInPreset::SoftNight),
        MakePreset(Translate(language, TextId::CinemaBoost), 52, 1084, 108, 8, 65,
            Hotkey(HotkeyControl | HotkeyAlt, L'3'), false, true, BuiltInPreset::CinemaBoost),
    };
}

Preset DefaultPreset() {
    return MakePreset(L"default", 50, 1000, 100, 0, 50, Hotkey(HotkeyControl | HotkeyAlt, L'0'), true, false);
}

} // namespace

SettingsStore::SettingsStore() {
    PWSTR roamingPath = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &roamingPath))) {
        std::filesystem::path folder = std::filesystem::path(roamingPath) / L"ChromaLite";
        CoTaskMemFree(roamingPath);
        std::error_code error;
        std::filesystem::create_directories(folder, error);
        path_ = (folder / L"settings.ini").wstring();
    } else {
        path_ = L"ChromaLite.settings.ini";
    }
}

int SettingsStore::ReadInt(const wchar_t* section, const wchar_t* key, int fallback) const {
    return static_cast<int>(GetPrivateProfileIntW(section, key, fallback, path_.c_str()));
}

std::wstring SettingsStore::ReadString(
    const wchar_t* section,
    const wchar_t* key,
    const wchar_t* fallback) const {
    std::array<wchar_t, 512> buffer{};
    GetPrivateProfileStringW(section, key, fallback, buffer.data(), static_cast<DWORD>(buffer.size()), path_.c_str());
    return buffer.data();
}

void SettingsStore::WriteInt(const wchar_t* section, const wchar_t* key, int value) const {
    WriteString(section, key, std::to_wstring(value));
}

void SettingsStore::WriteString(const wchar_t* section, const wchar_t* key, const std::wstring& value) const {
    WritePrivateProfileStringW(section, key, value.c_str(), path_.c_str());
}

AppSettings SettingsStore::Load() const {
    AppSettings settings;
    const int dataVersion = ReadInt(L"App", L"DataVersion", 2);
    const auto readContrast = [&](const wchar_t* section) {
        if (dataVersion >= kContrastDataVersion) {
            return std::clamp(ReadInt(section, L"Contrast", 1000), 650, 1700);
        }
        const int legacy = std::clamp(ReadInt(section, L"Contrast", 50), 0, 150);
        return std::clamp(650 + legacy * 7, 650, 1700);
    };
    const int storedLanguage = ReadInt(L"App", L"Language", -1);
    settings.language = storedLanguage == static_cast<int>(UiLanguage::Chinese)
        ? UiLanguage::Chinese
        : storedLanguage == static_cast<int>(UiLanguage::English)
            ? UiLanguage::English
            : DetectSystemLanguage();
    settings.current.brightness = std::clamp(ReadInt(L"Current", L"Brightness", 50), 0, 100);
    settings.current.contrast = readContrast(L"Current");
    settings.current.gamma = std::clamp(ReadInt(L"Current", L"Gamma", 100), 60, 300);
    settings.current.warmth = std::clamp(ReadInt(L"Current", L"Warmth", 0), 0, 100);
    settings.current.backlight = std::clamp(ReadInt(L"Current", L"Backlight", 50), 0, 100);
    settings.presetPackName = ReadString(L"Presets", L"PackName", L"ChromaLite");
    settings.presetPackDescription = ReadString(L"Presets", L"PackDescription", L"ChromaLite preset pack");
    settings.targetAllMonitors = ReadInt(L"App", L"TargetAll", 1) != 0;
    settings.selectedMonitor = std::max(0, ReadInt(L"App", L"SelectedMonitor", 0));
    settings.firstTrayHintShown = ReadInt(L"App", L"TrayHintShown", 0) != 0;
    settings.startWithWindows = IsStartWithWindowsEnabled();

    const int presetCount = std::clamp(
        ReadInt(L"Presets", L"Count", 0),
        0,
        static_cast<int>(kMaximumPresets));
    for (int index = 0; index < presetCount; ++index) {
        const std::wstring section = PresetSection(index);
        Preset preset;
        preset.name = ReadString(section.c_str(), L"Name", Translate(settings.language, TextId::UnnamedPreset));
        preset.tuning.brightness = std::clamp(ReadInt(section.c_str(), L"Brightness", 50), 0, 100);
        preset.tuning.contrast = readContrast(section.c_str());
        preset.tuning.gamma = std::clamp(ReadInt(section.c_str(), L"Gamma", 100), 60, 300);
        preset.tuning.warmth = std::clamp(ReadInt(section.c_str(), L"Warmth", 0), 0, 100);
        preset.tuning.backlight = std::clamp(ReadInt(section.c_str(), L"Backlight", 50), 0, 100);
        const int legacySlot = std::clamp(ReadInt(section.c_str(), L"HotkeySlot", index + 1), 0, 9);
        const int storedModifiers = ReadInt(section.c_str(), L"HotkeyModifiers", -1);
        preset.hotkey.modifiers = static_cast<std::uint32_t>(storedModifiers >= 0
            ? storedModifiers
            : HotkeyControl | HotkeyAlt);
        preset.hotkey.virtualKey = static_cast<std::uint32_t>(ReadInt(
            section.c_str(),
            L"HotkeyKey",
            legacySlot > 0 ? L'0' + legacySlot : 0));
        preset.isDefault = ReadInt(section.c_str(), L"IsDefault", 0) != 0;
        const int storedApplyBacklight = ReadInt(section.c_str(), L"ApplyBacklight", -1);
        preset.applyBacklight = storedApplyBacklight >= 0
            ? storedApplyBacklight != 0
            : !preset.isDefault;
        if (dataVersion < kSettingsDataVersion && preset.isDefault) {
            preset.applyBacklight = false;
        }
        preset.builtIn = static_cast<BuiltInPreset>(std::clamp(ReadInt(section.c_str(), L"BuiltIn", 0), 0, 3));
        settings.presets.push_back(std::move(preset));
    }
    if (settings.presets.empty()) {
        settings.presets = DefaultPresets(settings.language);
    } else {
        bool foundDefault = false;
        for (auto& preset : settings.presets) {
            if (preset.isDefault && !foundDefault) {
                foundDefault = true;
            } else if (preset.isDefault) {
                preset.isDefault = false;
            }
        }
        if (!foundDefault) {
            if (settings.presets.size() < kMaximumPresets) {
                settings.presets.insert(settings.presets.begin(), DefaultPreset());
            } else {
                settings.presets.front().isDefault = true;
            }
        }
    }
    return settings;
}

void SettingsStore::Save(const AppSettings& settings) const {
    WriteInt(L"Current", L"Brightness", settings.current.brightness);
    WriteInt(L"Current", L"Contrast", settings.current.contrast);
    WriteInt(L"Current", L"Gamma", settings.current.gamma);
    WriteInt(L"Current", L"Warmth", settings.current.warmth);
    WriteInt(L"Current", L"Backlight", settings.current.backlight);
    WriteInt(L"App", L"TargetAll", settings.targetAllMonitors ? 1 : 0);
    WriteInt(L"App", L"SelectedMonitor", settings.selectedMonitor);
    WriteInt(L"App", L"TrayHintShown", settings.firstTrayHintShown ? 1 : 0);
    WriteInt(L"App", L"Language", static_cast<int>(settings.language));
    WriteInt(L"App", L"DataVersion", kSettingsDataVersion);

    const int count = static_cast<int>(std::min(settings.presets.size(), kMaximumPresets));
    WriteInt(L"Presets", L"Count", count);
    WriteString(L"Presets", L"PackName", settings.presetPackName.empty() ? L"ChromaLite" : settings.presetPackName);
    WriteString(
        L"Presets",
        L"PackDescription",
        settings.presetPackDescription.empty() ? L"ChromaLite preset pack" : settings.presetPackDescription);
    for (int index = 0; index < count; ++index) {
        const auto& preset = settings.presets[index];
        const std::wstring section = PresetSection(index);
        WriteString(section.c_str(), L"Name", preset.name);
        WriteInt(section.c_str(), L"Brightness", preset.tuning.brightness);
        WriteInt(section.c_str(), L"Contrast", preset.tuning.contrast);
        WriteInt(section.c_str(), L"Gamma", preset.tuning.gamma);
        WriteInt(section.c_str(), L"Warmth", preset.tuning.warmth);
        WriteInt(section.c_str(), L"Backlight", preset.tuning.backlight);
        WriteInt(section.c_str(), L"HotkeyModifiers", static_cast<int>(preset.hotkey.modifiers));
        WriteInt(section.c_str(), L"HotkeyKey", static_cast<int>(preset.hotkey.virtualKey));
        WriteInt(section.c_str(), L"IsDefault", preset.isDefault ? 1 : 0);
        WriteInt(section.c_str(), L"ApplyBacklight", preset.applyBacklight ? 1 : 0);
        WriteInt(section.c_str(), L"BuiltIn", static_cast<int>(preset.builtIn));
    }
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, path_.c_str());
}

bool SettingsStore::IsStartWithWindowsEnabled() const {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) {
        return false;
    }
    const LSTATUS result = RegQueryValueExW(key, L"ChromaLite", nullptr, nullptr, nullptr, nullptr);
    RegCloseKey(key);
    return result == ERROR_SUCCESS;
}

bool SettingsStore::SetStartWithWindows(bool enabled) const {
    HKEY key = nullptr;
    if (RegCreateKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
            0,
            nullptr,
            0,
            KEY_SET_VALUE,
            nullptr,
            &key,
            nullptr) != ERROR_SUCCESS) {
        return false;
    }

    LSTATUS result = ERROR_SUCCESS;
    if (enabled) {
        std::array<wchar_t, MAX_PATH> executable{};
        GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
        const std::wstring command = L"\"" + std::wstring(executable.data()) + L"\" --tray";
        result = RegSetValueExW(
            key,
            L"ChromaLite",
            0,
            REG_SZ,
            reinterpret_cast<const BYTE*>(command.c_str()),
            static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    } else {
        result = RegDeleteValueW(key, L"ChromaLite");
        if (result == ERROR_FILE_NOT_FOUND) {
            result = ERROR_SUCCESS;
        }
    }
    RegCloseKey(key);
    return result == ERROR_SUCCESS;
}

} // namespace chromalite
