<p align="center">
  <img src="assets/chromalite-logo.svg" alt="ChromaLite" width="420">
</p>

<p align="center">
  A lightweight, polished and convenient Windows display tuner.
</p>

ChromaLite carries forward GammaPanel's best ideas—live tuning, saved profiles and instant hotkey switching—while adding modern multi-monitor support, a system tray experience, high-DPI rendering, DDC/CI backlight control and recovery after sleep.

> Current version: `0.3.0`. 中文文档：[README.md](README.md).

## Features

- Live software brightness, contrast, Gamma and warmth adjustments
- DDC/CI hardware backlight control with automatic capability detection
- Apply to all displays or one selected display
- Every pack contains exactly one `default` plus up to nine custom presets
- Independently configurable shortcuts: function keys except F12, or modified letters, numbers and navigation keys
- Import JSON packs, export the current picture, or export the complete preset pack
- Chinese and English interface with runtime switching and Windows-language detection
- System tray, start-with-Windows option and single-instance behavior
- Automatic rediscovery and restoration after display changes or system resume
- Native Direct2D dark interface with Per-Monitor V2 high-DPI support
- Local INI persistence with no network requests or telemetry

## Controls

| Action | Behavior |
| --- | --- |
| Drag brightness / contrast / Gamma / warmth | Updates the software Gamma Ramp immediately |
| Drag hardware backlight | Writes DDC/CI after a short debounce |
| Select a preset | Applies it to the current display scope |
| Click a preset's key badge | Record, replace or clear its global shortcut |
| Import JSON | Validate a pack and replace the current preset library |
| Export current / Export pack | Save an importable UTF-8 JSON preset file |
| Close the main window | Keeps ChromaLite running in the system tray |

Settings are stored in `%APPDATA%\ChromaLite\settings.ini`. ChromaLite does not require administrator privileges and never uploads display information.

## Build

Windows 10/11 and Visual Studio 2022 C++ Build Tools are required.

```powershell
.\scripts\build.ps1 -Configuration Release -Test
```

The `dist\` output contains `ChromaLite.exe`, the import-ready `presets\tarkov.json` sample and its JSON Schema. Release builds use the static C++ runtime and have no additional runtime dependency.

See [Preset packs](docs/preset-packs.md) for the bilingual format guide and `tarkov` sample. The implementation notes are currently available in [Chinese](docs/architecture.md).

## License

ChromaLite is available under the [MIT License](LICENSE).
