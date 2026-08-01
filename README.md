<p align="center">
  <img src="assets/chromalite-logo.svg" alt="ChromaLite" width="420">
</p>

<p align="center">
  轻量、优雅、真正顺手的 Windows 显示器画面调整工具。
</p>

ChromaLite 延续 GammaPanel“实时调整 + 方案保存 + 快捷键切换”的核心体验，并针对现代 Windows 补上多显示器、系统托盘、高 DPI、DDC/CI 硬件背光和休眠恢复。

> 当前版本：`0.2.0`，处于个人使用导向的早期版本。English documentation: [README.en.md](README.en.md).

## 已实现

- 软件亮度、对比度和 Gamma 实时调整
- 护眼暖度调节，减少蓝色通道输出
- DDC/CI 硬件背光控制；不支持时自动禁用，不误导用户
- 全部显示器或单个显示器应用范围
- 最多 9 个自定义预设，自动绑定 `Ctrl + Alt + 1…9`
- `Ctrl + Alt + 0` 安全恢复软件色彩默认值
- 系统托盘常驻、关闭窗口时隐藏、托盘快速恢复
- 开机启动开关
- 显示器重连、分辨率变化和睡眠唤醒后自动重新发现并恢复
- 原生 Direct2D 深色界面、Per-Monitor V2 高 DPI 支持
- 中文 / English 运行时切换；首次启动自动跟随 Windows 显示语言
- 单实例运行、INI 本地持久化、无网络请求

## 操作方式

| 操作 | 行为 |
| --- | --- |
| 拖动亮度 / 对比度 / Gamma / 护眼暖度 | 实时更新软件 Gamma Ramp |
| 拖动硬件背光 | 经过短暂防抖后写入显示器 DDC/CI |
| 点击预设 | 应用到当前选择的显示器范围 |
| `Ctrl + Alt + 1…9` | 全局切换对应编号预设 |
| `Ctrl + Alt + 0` | 将所有显示器的软件色彩恢复为中性 |
| 关闭主窗口 | 隐藏到系统托盘，快捷键继续工作 |

设置保存在 `%APPDATA%\ChromaLite\settings.ini`。程序不需要管理员权限，也不会上传任何显示器信息。

## 构建

需要 Windows 10/11 和 Visual Studio 2022 C++ Build Tools。

```powershell
.\scripts\build.ps1 -Configuration Release -Test
```

输出为 `dist\ChromaLite.exe`。Release 使用静态 C++ 运行库，应用没有额外运行时依赖。

也可以使用 CMake：

```powershell
cmake -S . -B build
cmake --build build --config Release
```

## 技术与限制

ChromaLite 将控制分为两层：

1. 软件色彩层通过 Windows `SetDeviceGammaRamp` 调整亮度、对比度、Gamma 和暖度。
2. 硬件层通过 MCCS / DDC/CI 调整显示器背光。

这是有意为之：外接显示器的真实背光更适合 DDC/CI，而笔记本内屏、扩展坞和部分老显示器往往不支持它。软件色彩层则提供兼容性更好的降级路径。

Windows 官方指出 Gamma Ramp 可能被 HDR、显卡驱动、显示模式变化或第三方校色软件覆盖；DDC/CI 设备也可能不完整实现 MCCS。ChromaLite 因此保留固定安全快捷键，并在设备不支持硬件背光时禁用该控件。相关接口说明：

- [SetDeviceGammaRamp](https://learn.microsoft.com/windows/win32/api/wingdi/nf-wingdi-setdevicegammaramp)
- [Monitor Configuration Functions](https://learn.microsoft.com/windows/win32/monitor/monitor-configuration-functions)
- [RegisterHotKey](https://learn.microsoft.com/windows/win32/api/winuser/nf-winuser-registerhotkey)

更多实现细节见 [架构说明](docs/architecture.md)。
