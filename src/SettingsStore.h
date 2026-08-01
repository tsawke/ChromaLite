#pragma once

#include "AppTypes.h"

#include <string>

namespace chromalite {

class SettingsStore {
public:
    SettingsStore();

    [[nodiscard]] AppSettings Load() const;
    void Save(const AppSettings& settings) const;
    [[nodiscard]] const std::wstring& Path() const { return path_; }

    [[nodiscard]] bool IsStartWithWindowsEnabled() const;
    bool SetStartWithWindows(bool enabled) const;

private:
    [[nodiscard]] int ReadInt(const wchar_t* section, const wchar_t* key, int fallback) const;
    [[nodiscard]] std::wstring ReadString(
        const wchar_t* section,
        const wchar_t* key,
        const wchar_t* fallback) const;
    void WriteInt(const wchar_t* section, const wchar_t* key, int value) const;
    void WriteString(const wchar_t* section, const wchar_t* key, const std::wstring& value) const;

    std::wstring path_;
};

} // namespace chromalite
