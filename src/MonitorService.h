#pragma once

#include "AppTypes.h"

#include <windows.h>
#include <physicalmonitorenumerationapi.h>

#include <string>
#include <vector>

namespace chromalite {

struct MonitorDevice {
    HMONITOR logicalHandle = nullptr;
    std::wstring deviceName;
    std::wstring friendlyName;
    RECT bounds{};
    bool primary = false;
    std::vector<PHYSICAL_MONITOR> physicalMonitors;
    bool backlightSupported = false;
    DWORD backlightMinimum = 0;
    DWORD backlightMaximum = 100;
    DWORD backlightCurrent = 50;
};

class MonitorService {
public:
    MonitorService() = default;
    ~MonitorService();

    MonitorService(const MonitorService&) = delete;
    MonitorService& operator=(const MonitorService&) = delete;
    MonitorService(MonitorService&& other) noexcept;
    MonitorService& operator=(MonitorService&& other) noexcept;

    void Refresh(bool probeHardware = true);
    [[nodiscard]] const std::vector<MonitorDevice>& Monitors() const { return monitors_; }
    [[nodiscard]] bool HasBacklightSupport(bool all, int selected) const;
    [[nodiscard]] int CurrentBacklightPercent(bool all, int selected) const;

    bool ApplyGamma(const DisplayTuning& tuning, bool all, int selected) const;
    bool ApplyBacklight(int percent, bool all, int selected);
    bool ResetGamma() const;

private:
    static BOOL CALLBACK EnumCallback(HMONITOR monitor, HDC, LPRECT, LPARAM context);
    void AddMonitor(HMONITOR handle);
    void ReleasePhysicalMonitors();

    std::vector<MonitorDevice> monitors_;
    bool probeHardware_ = true;
};

} // namespace chromalite
