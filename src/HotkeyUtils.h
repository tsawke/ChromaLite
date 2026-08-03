#pragma once

#include "AppTypes.h"

#include <algorithm>
#include <cwctype>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace chromalite {

inline std::wstring HotkeyKeyName(std::uint32_t key) {
    if ((key >= L'0' && key <= L'9') || (key >= L'A' && key <= L'Z')) {
        return std::wstring(1, static_cast<wchar_t>(key));
    }
    if (key >= 0x70 && key <= 0x87) {
        return L"F" + std::to_wstring(key - 0x6F);
    }
    switch (key) {
    case 0x20: return L"Space";
    case 0x21: return L"PageUp";
    case 0x22: return L"PageDown";
    case 0x23: return L"End";
    case 0x24: return L"Home";
    case 0x25: return L"Left";
    case 0x26: return L"Up";
    case 0x27: return L"Right";
    case 0x28: return L"Down";
    case 0x2D: return L"Insert";
    case 0x2E: return L"Delete";
    default: return key == 0 ? L"" : L"VK" + std::to_wstring(key);
    }
}

inline std::wstring FormatHotkey(const HotkeyBinding& hotkey) {
    if (!hotkey.IsAssigned()) {
        return L"—";
    }
    std::wstring result;
    auto append = [&](const wchar_t* name) {
        if (!result.empty()) {
            result += L"+";
        }
        result += name;
    };
    if ((hotkey.modifiers & HotkeyControl) != 0) append(L"Ctrl");
    if ((hotkey.modifiers & HotkeyAlt) != 0) append(L"Alt");
    if ((hotkey.modifiers & HotkeyShift) != 0) append(L"Shift");
    if ((hotkey.modifiers & HotkeyWin) != 0) append(L"Win");
    const std::wstring keyName = HotkeyKeyName(hotkey.virtualKey);
    if (!keyName.empty()) {
        if (!result.empty()) result += L"+";
        result += keyName;
    }
    return result;
}

inline bool IsSupportedHotkeyKey(std::uint32_t key) {
    if ((key >= L'0' && key <= L'9') || (key >= L'A' && key <= L'Z')) {
        return true;
    }
    if (key >= 0x70 && key <= 0x87) {
        return key != 0x7B; // F12 is reserved by Windows debuggers.
    }
    switch (key) {
    case 0x20: // Space
    case 0x21: // PageUp
    case 0x22: // PageDown
    case 0x23: // End
    case 0x24: // Home
    case 0x25: // Left
    case 0x26: // Up
    case 0x27: // Right
    case 0x28: // Down
    case 0x2D: // Insert
    case 0x2E: // Delete
        return true;
    default:
        return false;
    }
}

inline bool IsHotkeyValid(const HotkeyBinding& hotkey) {
    constexpr std::uint32_t supportedModifiers = HotkeyAlt | HotkeyControl | HotkeyShift | HotkeyWin;
    if (!hotkey.IsAssigned() || !IsSupportedHotkeyKey(hotkey.virtualKey) ||
        (hotkey.modifiers & ~supportedModifiers) != 0) {
        return false;
    }
    const bool functionKey = hotkey.virtualKey >= 0x70 && hotkey.virtualKey <= 0x87;
    return functionKey || hotkey.modifiers != 0;
}

inline std::optional<HotkeyBinding> ParseHotkey(std::wstring_view text) {
    std::wstring normalized(text);
    normalized.erase(std::remove_if(normalized.begin(), normalized.end(), [](wchar_t value) {
        return std::iswspace(value) != 0;
    }), normalized.end());
    if (normalized.empty() || normalized == L"—" || normalized == L"None" || normalized == L"none") {
        return HotkeyBinding{};
    }

    std::vector<std::wstring> parts;
    std::size_t start = 0;
    while (start <= normalized.size()) {
        const std::size_t end = normalized.find(L'+', start);
        parts.push_back(normalized.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start));
        if (end == std::wstring::npos) break;
        start = end + 1;
    }
    if (parts.empty()) return std::nullopt;

    HotkeyBinding binding;
    for (std::size_t index = 0; index + 1 < parts.size(); ++index) {
        std::wstring modifier = parts[index];
        std::transform(modifier.begin(), modifier.end(), modifier.begin(), ::towlower);
        if (modifier == L"ctrl" || modifier == L"control") binding.modifiers |= HotkeyControl;
        else if (modifier == L"alt") binding.modifiers |= HotkeyAlt;
        else if (modifier == L"shift") binding.modifiers |= HotkeyShift;
        else if (modifier == L"win" || modifier == L"windows") binding.modifiers |= HotkeyWin;
        else return std::nullopt;
    }

    std::wstring keyName = parts.back();
    std::transform(keyName.begin(), keyName.end(), keyName.begin(), ::towupper);
    if (keyName.size() == 1 && ((keyName[0] >= L'A' && keyName[0] <= L'Z') || (keyName[0] >= L'0' && keyName[0] <= L'9'))) {
        binding.virtualKey = static_cast<std::uint32_t>(keyName[0]);
    } else if (keyName.size() >= 2 && keyName[0] == L'F') {
        try {
            const std::wstring numberText = keyName.substr(1);
            std::size_t consumed = 0;
            const int functionNumber = std::stoi(numberText, &consumed);
            if (consumed != numberText.size()) return std::nullopt;
            if (functionNumber < 1 || functionNumber > 24) return std::nullopt;
            binding.virtualKey = 0x6F + static_cast<std::uint32_t>(functionNumber);
        } catch (...) {
            return std::nullopt;
        }
    } else {
        struct NamedKey { const wchar_t* name; std::uint32_t code; };
        constexpr NamedKey namedKeys[] = {
            {L"SPACE", 0x20}, {L"PAGEUP", 0x21}, {L"PAGEDOWN", 0x22},
            {L"END", 0x23}, {L"HOME", 0x24}, {L"LEFT", 0x25}, {L"UP", 0x26},
            {L"RIGHT", 0x27}, {L"DOWN", 0x28}, {L"INSERT", 0x2D}, {L"DELETE", 0x2E},
        };
        for (const auto& named : namedKeys) {
            if (keyName == named.name) {
                binding.virtualKey = named.code;
                break;
            }
        }
        if (binding.virtualKey == 0) return std::nullopt;
    }
    return IsHotkeyValid(binding) ? std::optional(binding) : std::nullopt;
}

} // namespace chromalite
