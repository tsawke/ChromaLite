<p align="center">
  <img src="assets/chromalite-logo.svg" alt="ChromaLite" width="420">
</p>

<p align="center">
  A lightweight, polished and convenient Windows display tuner.
</p>

ChromaLite carries forward GammaPanel's best ideas—live tuning, saved profiles and instant hotkey switching—while adding modern multi-monitor support, a system tray experience, high-DPI rendering, DDC/CI backlight control and recovery after sleep.

> Current version: `0.2.0`. 中文文档：[README.md](README.md).

## Features

- Live software brightness, contrast, Gamma and warmth adjustments
- DDC/CI hardware backlight control with automatic capability detection
- Apply to all displays or one selected display
- Up to nine custom presets bound to `Ctrl + Alt + 1…9`
- Fixed `Ctrl + Alt + 0` safety shortcut for resetting software color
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
| `Ctrl + Alt + 1…9` | Applies the corresponding preset globally |
| `Ctrl + Alt + 0` | Resets software color on all active displays |
| Close the main window | Keeps ChromaLite running in the system tray |

Settings are stored in `%APPDATA%\ChromaLite\settings.ini`. ChromaLite does not require administrator privileges and never uploads display information.

## Build

Windows 10/11 and Visual Studio 2022 C++ Build Tools are required.

```powershell
.\scripts\build.ps1 -Configuration Release -Test
```

The output is `dist\ChromaLite.exe`. Release builds use the static C++ runtime and have no additional runtime dependency.

See [Architecture](docs/architecture.md) for implementation details and the Chinese README for API limitations and official Windows references.
