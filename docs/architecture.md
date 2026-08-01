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

## 色彩管线

输入通道先执行以 0.5 为中心的对比度缩放和安全范围内的亮度偏移，再执行幂函数 Gamma 校正，最后按暖度降低绿色和蓝色通道增益。输出保持单调并钳制到 16 位 LUT 范围。

中性参数为：

- 亮度 `50`
- 对比度 `50`
- Gamma `1.00`
- 护眼暖度 `0`

这组参数生成从 0 到 65535 的线性恒等 Gamma Ramp。

## 硬件背光

每次刷新时通过 `EnumDisplayMonitors` 找到逻辑显示器，再用 `GetPhysicalMonitorsFromHMONITOR` 获取物理句柄。只有 `GetMonitorBrightness` 成功后才向界面暴露硬件背光滑杆。

拖动硬件背光使用 160 ms 防抖，避免持续发送 MCCS 命令。所有物理句柄在重新枚举和应用退出时通过 `DestroyPhysicalMonitors` 释放。

## 恢复策略

- 固定注册 `Ctrl + Alt + 0`，恢复全部活动显示器的软件 Gamma Ramp。
- 收到 `WM_DISPLAYCHANGE`、`WM_DEVICECHANGE` 或系统恢复电源广播后，延迟重新枚举显示器并恢复当前软件参数。
- 关闭窗口只隐藏到托盘；显式“退出”才终止消息循环。
- DDC/CI 写入失败不会阻止软件色彩调整。

## 数据边界

- 用户设置：`%APPDATA%\ChromaLite\settings.ini`
- 开机启动：`HKCU\Software\Microsoft\Windows\CurrentVersion\Run\ChromaLite`
- 无管理员权限、无服务、无驱动、无遥测、无网络访问
