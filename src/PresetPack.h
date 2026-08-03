#pragma once

#include "AppTypes.h"

#include <filesystem>
#include <string>
#include <vector>

namespace chromalite {

struct PresetPack {
    std::wstring name;
    std::wstring description;
    std::vector<Preset> presets;
};

[[nodiscard]] bool LoadPresetPack(
    const std::filesystem::path& path,
    PresetPack& pack,
    std::wstring& error);

[[nodiscard]] bool SavePresetPack(
    const std::filesystem::path& path,
    const PresetPack& pack,
    std::wstring& error);

[[nodiscard]] PresetPack MakeCurrentPresetPack(
    const std::wstring& name,
    const Preset& defaultPreset,
    const Preset& currentPreset);

} // namespace chromalite
