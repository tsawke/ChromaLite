# ChromaLite 架构说明

## 设计目标

ChromaLite 面向 Windows 10/11 x64，优先级依次是：可恢复、响应快、体积小、依赖少、界面清晰。应用采用纯 Win32 + Direct2D / DirectWrite，不引入 UI 框架和第三方包，Release 产物为单个原生 EXE。

## 模块

| 模块 | 职责 |
| --- | --- |
| `main.cpp` | 窗口生命周期、Direct2D UI、托盘、全局热键、交互和恢复调度 |
| `MonitorService` | 逻辑/物理显示器枚举、Gamma Ramp、DDC/CI 背光读写 |
| `SettingsStore` | 用户设置、预设和开机启动注册表项 |
| `ColorRamp` | 无平台状态的色彩曲线计算，可单元测试 |
| `Localization` | 中文 / English 静态资源表与运行时查找 |
| `SimpleJson` | 严格 UTF-8 JSON DOM、解析与序列化，无第三方依赖 |
| `PresetPack` | 预设包字段映射、default/范围/快捷键校验及文件往返 |

## 色彩管线

输入通道先执行以 0.5 为中心的对比度缩放和安全范围内的亮度偏移，再执行幂函数 Gamma 校正，最后按暖度降低绿色和蓝色通道增益。输出保持单调并钳制到 16 位 LUT 范围。

界面和 JSON 文件使用接近 GammaPanel 的显示方式；内部仍使用整数以保证滑杆和持久化稳定，其中对比度按千分位存储。中性参数为：

- 亮度 `0%`（内部 `50`）
- 对比度 `1.00`（内部 `1000`）
- Gamma `1.00`
- 护眼暖度 `0`

这组参数生成从 0 到 65535 的线性恒等 Gamma Ramp。JSON 导入范围为亮度 `-50…50`、对比度 `0.65…1.70`、Gamma `0.60…3.00`。

## 硬件背光

启动时先通过 `EnumDisplayMonitors` 快速发现逻辑显示器并进入消息循环；可能阻塞的 DDC/CI 能力探测在后台线程完成，再把完整结果交回 UI。后台探测通过 `GetPhysicalMonitorsFromHMONITOR` 获取物理句柄，只有 `GetMonitorBrightness` 成功后才向界面暴露硬件背光滑杆。

拖动硬件背光使用 160 ms 防抖，避免持续发送 MCCS 命令。所有物理句柄在重新枚举和应用退出时通过 `DestroyPhysicalMonitors` 释放。

## 恢复策略

- 内置 `default` 初始绑定 `Ctrl + Alt + 0`，用户可和其他预设一样重新录制或清除。
- 每个预设持有独立 `HotkeyBinding`；编辑时只重注册目标快捷键，冲突时恢复旧绑定。批量导入后逐项记录注册结果，并以红色按键标签标出冲突项。
- 收到 `WM_DISPLAYCHANGE`、`WM_DEVICECHANGE` 或系统恢复电源广播后，延迟重新枚举显示器并恢复当前软件参数。
- 关闭窗口只隐藏到托盘；显式“退出”才终止消息循环。
- DDC/CI 写入失败不会阻止软件色彩调整。

## 数据边界

- 用户设置：`%APPDATA%\ChromaLite\settings.ini`
- 开机启动：`HKCU\Software\Microsoft\Windows\CurrentVersion\Run\ChromaLite`
- 无管理员权限、无服务、无驱动、无遥测、无网络访问

## 本地化

首次运行根据 Windows UI 语言选择中文或 English，其他系统语言默认使用 English。用户可从侧边栏即时切换，选择写入 INI；主窗口、状态提示、预设弹窗、托盘菜单和托盘通知共享同一资源表。内置预设通过稳定的 `BuiltInPreset` 标记翻译，导入或用户创建的同名预设始终视为用户数据，不会因语言切换被改写。
