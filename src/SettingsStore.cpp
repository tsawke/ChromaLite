#include "SettingsStore.h"

#include "Localization.h"

#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <array>
#include <filesystem>

namespace chromalite {

namespace {

std::wstring PresetSection(int index) {
    return L"Preset" + std::to_wstring(index);
}

Preset MakePreset(const wchar_t* name, int brightness, int contrast, int gamma, int warmth, int backlight, int slot) {
    Preset preset;
    preset.name = name;
    preset.tuning = {brightness, contrast, gamma, warmth, backlight};
    preset.hotkeySlot = slot;
    return preset;
}

UiLanguage DetectSystemLanguage() {
    const LANGID language = GetUserDefaultUILanguage();
    return PRIMARYLANGID(language) == LANG_CHINESE ? UiLanguage::Chinese : UiLanguage::English;
}

std::vector<Preset> DefaultPresets(UiLanguage language) {
    return {
        MakePreset(Translate(language, TextId::ClearDay), 50, 50, 100, 0, 55, 1),
        MakePreset(Translate(language, TextId::SoftNight), 42, 48, 92, 58, 25, 2),
        MakePreset(Translate(language, TextId::CinemaBoost), 52, 62, 108, 8, 65, 3),
    };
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
    const int storedLanguage = ReadInt(L"App", L"Language", -1);
    settings.language = storedLanguage == static_cast<int>(UiLanguage::Chinese)
        ? UiLanguage::Chinese
        : storedLanguage == static_cast<int>(UiLanguage::English)
            ? UiLanguage::English
            : DetectSystemLanguage();
    settings.current.brightness = std::clamp(ReadInt(L"Current", L"Brightness", 50), 0, 100);
    settings.current.contrast = std::clamp(ReadInt(L"Current", L"Contrast", 50), 0, 100);
    settings.current.gamma = std::clamp(ReadInt(L"Current", L"Gamma", 100), 60, 240);
    settings.current.warmth = std::clamp(ReadInt(L"Current", L"Warmth", 0), 0, 100);
    settings.current.backlight = std::clamp(ReadInt(L"Current", L"Backlight", 50), 0, 100);
    settings.targetAllMonitors = ReadInt(L"App", L"TargetAll", 1) != 0;
    settings.selectedMonitor = std::max(0, ReadInt(L"App", L"SelectedMonitor", 0));
    settings.firstTrayHintShown = ReadInt(L"App", L"TrayHintShown", 0) != 0;
    settings.startWithWindows = IsStartWithWindowsEnabled();

    const int presetCount = std::clamp(ReadInt(L"Presets", L"Count", 0), 0, 9);
    for (int index = 0; index < presetCount; ++index) {
        const std::wstring section = PresetSection(index);
        Preset preset;
        preset.name = ReadString(section.c_str(), L"Name", Translate(settings.language, TextId::UnnamedPreset));
        preset.tuning.brightness = std::clamp(ReadInt(section.c_str(), L"Brightness", 50), 0, 100);
        preset.tuning.contrast = std::clamp(ReadInt(section.c_str(), L"Contrast", 50), 0, 100);
        preset.tuning.gamma = std::clamp(ReadInt(section.c_str(), L"Gamma", 100), 60, 240);
        preset.tuning.warmth = std::clamp(ReadInt(section.c_str(), L"Warmth", 0), 0, 100);
        preset.tuning.backlight = std::clamp(ReadInt(section.c_str(), L"Backlight", 50), 0, 100);
        preset.hotkeySlot = std::clamp(ReadInt(section.c_str(), L"HotkeySlot", index + 1), 1, 9);
        settings.presets.push_back(std::move(preset));
    }
    if (settings.presets.empty()) {
        settings.presets = DefaultPresets(settings.language);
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

    const int count = static_cast<int>(std::min<std::size_t>(settings.presets.size(), 9));
    WriteInt(L"Presets", L"Count", count);
    for (int index = 0; index < count; ++index) {
        const auto& preset = settings.presets[index];
        const std::wstring section = PresetSection(index);
        WriteString(section.c_str(), L"Name", preset.name);
        WriteInt(section.c_str(), L"Brightness", preset.tuning.brightness);
        WriteInt(section.c_str(), L"Contrast", preset.tuning.contrast);
        WriteInt(section.c_str(), L"Gamma", preset.tuning.gamma);
        WriteInt(section.c_str(), L"Warmth", preset.tuning.warmth);
        WriteInt(section.c_str(), L"Backlight", preset.tuning.backlight);
        WriteInt(section.c_str(), L"HotkeySlot", preset.hotkeySlot);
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
