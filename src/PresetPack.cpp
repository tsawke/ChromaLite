#include "PresetPack.h"

#include "HotkeyUtils.h"
#include "SimpleJson.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>

namespace chromalite {

namespace {

constexpr std::streamoff kMaximumPresetPackBytes = 1024 * 1024;

std::wstring ToWide(std::string_view value) {
    if (value.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0);
    if (length <= 0) throw std::runtime_error("Invalid UTF-8 text");
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), length);
    return result;
}

std::string ToUtf8(std::wstring_view value) {
    if (value.empty()) return {};
    const int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    if (length <= 0) throw std::runtime_error("Invalid UTF-16 text");
    std::string result(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), result.data(), length, nullptr, nullptr);
    return result;
}

const json::Value& RequireMember(const json::Value& object, std::string_view key, json::ValueType type) {
    const json::Value* value = object.Find(key);
    if (!value) throw std::runtime_error("Missing field: " + std::string(key));
    if (value->GetType() != type) throw std::runtime_error("Invalid type for field: " + std::string(key));
    return *value;
}

double RequiredNumber(const json::Value& object, std::string_view key, double minimum, double maximum) {
    const double value = RequireMember(object, key, json::ValueType::Number).AsNumber();
    if (value < minimum || value > maximum) {
        std::ostringstream message;
        message << key << " must be between " << minimum << " and " << maximum;
        throw std::runtime_error(message.str());
    }
    return value;
}

double OptionalNumber(const json::Value& object, std::string_view key, double fallback, double minimum, double maximum) {
    const json::Value* value = object.Find(key);
    if (!value) return fallback;
    if (!value->IsNumber()) throw std::runtime_error("Invalid type for field: " + std::string(key));
    const double number = value->AsNumber();
    if (number < minimum || number > maximum) {
        std::ostringstream message;
        message << key << " must be between " << minimum << " and " << maximum;
        throw std::runtime_error(message.str());
    }
    return number;
}

bool ContainsControlCharacter(std::wstring_view value) {
    return std::any_of(value.begin(), value.end(), [](wchar_t character) {
        return character < 0x20 || character == 0x7F;
    });
}

std::string Slug(std::wstring_view value, std::size_t index) {
    std::string slug;
    for (const wchar_t character : value) {
        if ((character >= L'a' && character <= L'z') || (character >= L'0' && character <= L'9')) {
            slug.push_back(static_cast<char>(character));
        } else if (character >= L'A' && character <= L'Z') {
            slug.push_back(static_cast<char>(character - L'A' + L'a'));
        } else if ((character == L' ' || character == L'_' || character == L'-') && !slug.empty() && slug.back() != '-') {
            slug.push_back('-');
        }
    }
    while (!slug.empty() && slug.back() == '-') slug.pop_back();
    return slug.empty() ? "preset-" + std::to_string(index + 1) : slug;
}

void ValidatePack(const PresetPack& pack) {
    if (pack.name.empty()) throw std::runtime_error("Pack name cannot be empty");
    if (pack.name.size() > 80) throw std::runtime_error("Pack name cannot exceed 80 characters");
    if (ContainsControlCharacter(pack.name)) throw std::runtime_error("Pack name cannot contain control characters");
    if (pack.description.size() > 500) throw std::runtime_error("Pack description cannot exceed 500 characters");
    if (ContainsControlCharacter(pack.description)) throw std::runtime_error("Pack description cannot contain control characters");
    if (pack.presets.empty() || pack.presets.size() > kMaximumPresets) throw std::runtime_error("A pack must contain 1 to 10 presets");

    int defaultCount = 0;
    std::vector<HotkeyBinding> hotkeys;
    for (const auto& preset : pack.presets) {
        if (preset.name.empty()) throw std::runtime_error("Preset name cannot be empty");
        if (preset.name.size() > 80) throw std::runtime_error("Preset name cannot exceed 80 characters");
        if (ContainsControlCharacter(preset.name)) throw std::runtime_error("Preset name cannot contain control characters");
        if (preset.tuning.brightness < 0 || preset.tuning.brightness > 100 ||
            preset.tuning.contrast < 650 || preset.tuning.contrast > 1700 ||
            preset.tuning.gamma < 60 || preset.tuning.gamma > 300 ||
            preset.tuning.warmth < 0 || preset.tuning.warmth > 100 ||
            preset.tuning.backlight < 0 || preset.tuning.backlight > 100) {
            throw std::runtime_error("A preset contains an out-of-range adjustment");
        }
        if (preset.isDefault) ++defaultCount;
        if (preset.hotkey.IsAssigned()) {
            if (!IsHotkeyValid(preset.hotkey)) throw std::runtime_error("A preset contains an invalid shortcut");
            if (std::find(hotkeys.begin(), hotkeys.end(), preset.hotkey) != hotkeys.end()) {
                throw std::runtime_error("Preset shortcuts must be unique");
            }
            hotkeys.push_back(preset.hotkey);
        }
    }
    if (defaultCount != 1) throw std::runtime_error("A pack must contain exactly one default preset");
}

} // namespace

bool LoadPresetPack(const std::filesystem::path& path, PresetPack& pack, std::wstring& error) {
    try {
        std::ifstream stream(path, std::ios::binary);
        if (!stream) throw std::runtime_error("Cannot open the selected file");
        stream.seekg(0, std::ios::end);
        const std::streamoff fileSize = stream.tellg();
        if (fileSize < 0) throw std::runtime_error("Cannot read the selected file");
        if (fileSize > kMaximumPresetPackBytes) throw std::runtime_error("Preset pack cannot exceed 1 MiB");
        stream.seekg(0, std::ios::beg);
        const std::string content((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
        const json::ParseResult parsed = json::Parse(content);
        if (!parsed) {
            const auto& detail = *parsed.error;
            std::ostringstream message;
            message << "JSON line " << detail.line << ", column " << detail.column << ": " << detail.message;
            throw std::runtime_error(message.str());
        }
        const json::Value& root = *parsed.value;
        if (!root.IsObject()) throw std::runtime_error("The JSON root must be an object");
        const double schemaVersion = RequiredNumber(root, "schemaVersion", 1, 1);
        if (std::floor(schemaVersion) != schemaVersion) throw std::runtime_error("schemaVersion must be an integer");

        PresetPack loaded;
        loaded.name = ToWide(RequireMember(root, "name", json::ValueType::String).AsString());
        if (const json::Value* description = root.Find("description")) {
            if (!description->IsString()) throw std::runtime_error("description must be a string");
            loaded.description = ToWide(description->AsString());
        }

        const auto& presets = RequireMember(root, "presets", json::ValueType::Array).AsArray();
        if (presets.empty() || presets.size() > kMaximumPresets) {
            throw std::runtime_error("A pack must contain 1 to 10 presets");
        }
        for (std::size_t index = 0; index < presets.size(); ++index) {
            const json::Value& source = presets[index];
            if (!source.IsObject()) throw std::runtime_error("Each preset must be an object");
            Preset preset;
            preset.name = ToWide(RequireMember(source, "name", json::ValueType::String).AsString());
            preset.isDefault = RequireMember(source, "default", json::ValueType::Boolean).AsBoolean();

            const json::Value& adjustments = RequireMember(source, "adjustments", json::ValueType::Object);
            const double brightness = RequiredNumber(adjustments, "brightness", -50, 50);
            const double contrast = RequiredNumber(adjustments, "contrast", 0.65, 1.70);
            const double gamma = RequiredNumber(adjustments, "gamma", 0.60, 3.00);
            preset.tuning.brightness = std::clamp(static_cast<int>(std::lround(brightness + 50.0)), 0, 100);
            preset.tuning.contrast = std::clamp(static_cast<int>(std::lround(contrast * 1000.0)), 650, 1700);
            preset.tuning.gamma = std::clamp(static_cast<int>(std::lround(gamma * 100.0)), 60, 300);
            preset.tuning.warmth = static_cast<int>(std::lround(OptionalNumber(adjustments, "warmth", 0, 0, 100)));
            if (const json::Value* backlight = adjustments.Find("backlight")) {
                if (backlight->IsNull()) {
                    preset.applyBacklight = false;
                    preset.tuning.backlight = 50;
                } else if (backlight->IsNumber()) {
                    const double number = backlight->AsNumber();
                    if (number < 0 || number > 100) throw std::runtime_error("backlight must be between 0 and 100");
                    preset.tuning.backlight = static_cast<int>(std::lround(number));
                } else {
                    throw std::runtime_error("backlight must be a number or null");
                }
            } else {
                preset.applyBacklight = false;
                preset.tuning.backlight = 50;
            }

            if (const json::Value* shortcut = source.Find("shortcut")) {
                if (shortcut->IsString()) {
                    const std::wstring shortcutText = ToWide(shortcut->AsString());
                    if (shortcutText.size() > 40) throw std::runtime_error("shortcut cannot exceed 40 characters");
                    const auto parsedHotkey = ParseHotkey(shortcutText);
                    if (!parsedHotkey) throw std::runtime_error("Invalid shortcut in preset " + std::to_string(index + 1));
                    preset.hotkey = *parsedHotkey;
                } else if (!shortcut->IsNull()) {
                    throw std::runtime_error("shortcut must be a string or null");
                }
            }
            loaded.presets.push_back(std::move(preset));
        }
        ValidatePack(loaded);
        pack = std::move(loaded);
        error.clear();
        return true;
    } catch (const std::exception& exception) {
        try {
            error = ToWide(exception.what());
        } catch (...) {
            error = L"Invalid preset pack";
        }
        return false;
    }
}

bool SavePresetPack(const std::filesystem::path& path, const PresetPack& pack, std::wstring& error) {
    try {
        ValidatePack(pack);
        json::Value::Object root;
        root["schemaVersion"] = 1;
        root["name"] = ToUtf8(pack.name);
        root["description"] = ToUtf8(pack.description);
        root["exportedBy"] = "ChromaLite 0.3.0";

        json::Value::Array presets;
        std::set<std::string> usedIds;
        for (std::size_t index = 0; index < pack.presets.size(); ++index) {
            const Preset& preset = pack.presets[index];
            json::Value::Object adjustments;
            adjustments["brightness"] = preset.tuning.brightness - 50;
            adjustments["contrast"] = std::clamp(preset.tuning.contrast, 650, 1700) / 1000.0;
            adjustments["gamma"] = std::clamp(preset.tuning.gamma, 60, 300) / 100.0;
            adjustments["warmth"] = preset.tuning.warmth;
            adjustments["backlight"] = preset.applyBacklight
                ? json::Value(preset.tuning.backlight)
                : json::Value(nullptr);

            json::Value::Object object;
            const std::string baseId = Slug(preset.name, index);
            std::string id = baseId;
            int suffix = 2;
            while (!usedIds.insert(id).second) {
                const std::string suffixText = "-" + std::to_string(suffix++);
                const std::size_t prefixLength = suffixText.size() < 80 ? 80 - suffixText.size() : 0;
                id = baseId.substr(0, prefixLength) + suffixText;
            }
            object["id"] = std::move(id);
            object["name"] = ToUtf8(preset.name);
            object["default"] = preset.isDefault;
            object["adjustments"] = std::move(adjustments);
            object["shortcut"] = preset.hotkey.IsAssigned()
                ? json::Value(ToUtf8(FormatHotkey(preset.hotkey)))
                : json::Value(nullptr);
            presets.emplace_back(std::move(object));
        }
        root["presets"] = std::move(presets);

        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        if (!stream) throw std::runtime_error("Cannot create the selected file");
        const std::string content = json::Stringify(json::Value(std::move(root)), true, 2) + "\n";
        stream.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!stream) throw std::runtime_error("Could not finish writing the file");
        error.clear();
        return true;
    } catch (const std::exception& exception) {
        try {
            error = ToWide(exception.what());
        } catch (...) {
            error = L"Could not save the preset pack";
        }
        return false;
    }
}

PresetPack MakeCurrentPresetPack(const std::wstring& name, const Preset& defaultPreset, const Preset& currentPreset) {
    PresetPack pack;
    pack.name = name.empty() ? L"ChromaLite current" : name;
    pack.description = L"Exported current ChromaLite picture settings";
    pack.presets.push_back(defaultPreset);
    if (currentPreset.isDefault) {
        pack.presets.front() = currentPreset;
        pack.presets.front().isDefault = true;
    } else {
        pack.presets.push_back(currentPreset);
        pack.presets.back().isDefault = false;
    }
    return pack;
}

} // namespace chromalite
