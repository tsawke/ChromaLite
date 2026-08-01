#include "MonitorService.h"

#include "ColorRamp.h"

#include <highlevelmonitorconfigurationapi.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace chromalite {

namespace {

bool IsSelected(std::size_t index, bool all, int selected) {
    return all || static_cast<int>(index) == selected;
}

int ToPercent(DWORD value, DWORD minimum, DWORD maximum) {
    if (maximum <= minimum) {
        return 50;
    }
    return static_cast<int>(std::lround((value - minimum) * 100.0 / (maximum - minimum)));
}

DWORD FromPercent(int percent, DWORD minimum, DWORD maximum) {
    const double ratio = std::clamp(percent, 0, 100) / 100.0;
    return minimum + static_cast<DWORD>(std::lround((maximum - minimum) * ratio));
}

} // namespace

MonitorService::~MonitorService() {
    ReleasePhysicalMonitors();
}

MonitorService::MonitorService(MonitorService&& other) noexcept {
    monitors_.swap(other.monitors_);
}

MonitorService& MonitorService::operator=(MonitorService&& other) noexcept {
    if (this != &other) {
        ReleasePhysicalMonitors();
        monitors_.clear();
        monitors_.swap(other.monitors_);
    }
    return *this;
}

void MonitorService::ReleasePhysicalMonitors() {
    for (auto& monitor : monitors_) {
        if (!monitor.physicalMonitors.empty()) {
            DestroyPhysicalMonitors(
                static_cast<DWORD>(monitor.physicalMonitors.size()),
                monitor.physicalMonitors.data());
            monitor.physicalMonitors.clear();
        }
    }
}

void MonitorService::Refresh(bool probeHardware) {
    ReleasePhysicalMonitors();
    monitors_.clear();
    probeHardware_ = probeHardware;
    EnumDisplayMonitors(nullptr, nullptr, EnumCallback, reinterpret_cast<LPARAM>(this));

    std::stable_sort(monitors_.begin(), monitors_.end(), [](const MonitorDevice& left, const MonitorDevice& right) {
        if (left.primary != right.primary) {
            return left.primary;
        }
        if (left.bounds.left != right.bounds.left) {
            return left.bounds.left < right.bounds.left;
        }
        return left.bounds.top < right.bounds.top;
    });
}

BOOL CALLBACK MonitorService::EnumCallback(HMONITOR monitor, HDC, LPRECT, LPARAM context) {
    reinterpret_cast<MonitorService*>(context)->AddMonitor(monitor);
    return TRUE;
}

void MonitorService::AddMonitor(HMONITOR handle) {
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(handle, &info)) {
        return;
    }

    MonitorDevice device;
    device.logicalHandle = handle;
    device.deviceName = info.szDevice;
    device.bounds = info.rcMonitor;
    device.primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;

    DISPLAY_DEVICEW display{};
    display.cb = sizeof(display);
    if (EnumDisplayDevicesW(info.szDevice, 0, &display, 0) && display.DeviceString[0] != L'\0') {
        device.friendlyName = display.DeviceString;
    } else {
        device.friendlyName.clear();
    }

    if (!probeHardware_) {
        monitors_.push_back(std::move(device));
        return;
    }

    DWORD physicalCount = 0;
    if (GetNumberOfPhysicalMonitorsFromHMONITOR(handle, &physicalCount) && physicalCount > 0) {
        device.physicalMonitors.resize(physicalCount);
        if (!GetPhysicalMonitorsFromHMONITOR(handle, physicalCount, device.physicalMonitors.data())) {
            device.physicalMonitors.clear();
        }
    }

    // Some monitors fail capability discovery while direct MCCS reads still work.
    // Probe brightness directly, but only expose the slider after a successful read.
    for (const auto& physical : device.physicalMonitors) {
        DWORD minimum = 0;
        DWORD current = 0;
        DWORD maximum = 0;
        if (GetMonitorBrightness(physical.hPhysicalMonitor, &minimum, &current, &maximum)) {
            device.backlightSupported = true;
            device.backlightMinimum = minimum;
            device.backlightCurrent = current;
            device.backlightMaximum = maximum;
            break;
        }
    }

    if (!device.physicalMonitors.empty() && device.physicalMonitors[0].szPhysicalMonitorDescription[0] != L'\0') {
        device.friendlyName = device.physicalMonitors[0].szPhysicalMonitorDescription;
    }

    monitors_.push_back(std::move(device));
}

bool MonitorService::HasBacklightSupport(bool all, int selected) const {
    for (std::size_t index = 0; index < monitors_.size(); ++index) {
        if (IsSelected(index, all, selected) && monitors_[index].backlightSupported) {
            return true;
        }
    }
    return false;
}

int MonitorService::CurrentBacklightPercent(bool all, int selected) const {
    int total = 0;
    int count = 0;
    for (std::size_t index = 0; index < monitors_.size(); ++index) {
        const auto& monitor = monitors_[index];
        if (IsSelected(index, all, selected) && monitor.backlightSupported) {
            total += ToPercent(monitor.backlightCurrent, monitor.backlightMinimum, monitor.backlightMaximum);
            ++count;
        }
    }
    return count > 0 ? total / count : 50;
}

bool MonitorService::ApplyGamma(const DisplayTuning& tuning, bool all, int selected) const {
    const GammaRamp ramp = BuildGammaRamp(tuning);
    bool attempted = false;
    bool success = true;

    for (std::size_t index = 0; index < monitors_.size(); ++index) {
        if (!IsSelected(index, all, selected)) {
            continue;
        }

        attempted = true;
        HDC dc = CreateDCW(L"DISPLAY", monitors_[index].deviceName.c_str(), nullptr, nullptr);
        if (!dc) {
            success = false;
            continue;
        }

        if (!SetDeviceGammaRamp(dc, const_cast<GammaRamp*>(&ramp))) {
            success = false;
        }
        DeleteDC(dc);
    }
    return attempted && success;
}

bool MonitorService::ApplyBacklight(int percent, bool all, int selected) {
    bool attempted = false;
    bool success = true;

    for (std::size_t index = 0; index < monitors_.size(); ++index) {
        auto& monitor = monitors_[index];
        if (!IsSelected(index, all, selected) || !monitor.backlightSupported) {
            continue;
        }

        const DWORD target = FromPercent(percent, monitor.backlightMinimum, monitor.backlightMaximum);
        for (const auto& physical : monitor.physicalMonitors) {
            attempted = true;
            if (!SetMonitorBrightness(physical.hPhysicalMonitor, target)) {
                success = false;
            }
        }
        if (success) {
            monitor.backlightCurrent = target;
        }
    }
    return attempted && success;
}

bool MonitorService::ResetGamma() const {
    const DisplayTuning neutral{};
    return ApplyGamma(neutral, true, 0);
}

} // namespace chromalite
