#include "AppTypes.h"
#include "FileDialogs.h"
#include "HotkeyUtils.h"
#include "Localization.h"
#include "MonitorService.h"
#include "PresetPack.h"
#include "SettingsStore.h"

#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace chromalite {

namespace {

constexpr wchar_t kWindowClass[] = L"ChromaLite.MainWindow";
constexpr wchar_t kWindowTitle[] = L"ChromaLite";
constexpr UINT kTrayMessage = WM_APP + 42;
constexpr UINT kMonitorReadyMessage = WM_APP + 43;
constexpr UINT_PTR kHardwareTimer = 1;
constexpr UINT_PTR kToastTimer = 2;
constexpr UINT_PTR kRefreshTimer = 3;
constexpr UINT kCommandOpen = 40001;
constexpr UINT kCommandReset = 40002;
constexpr UINT kCommandExit = 40003;
constexpr int kEditControl = 50001;
constexpr UINT kPresetHotkeyBase = 200;

D2D1_COLOR_F Color(std::uint32_t rgb, float alpha = 1.0F) {
    return D2D1::ColorF(rgb, alpha);
}

bool Contains(const D2D1_RECT_F& rect, float x, float y) {
    return x >= rect.left && x <= rect.right && y >= rect.top && y <= rect.bottom;
}

bool IsPresetActive(const Preset& preset, const DisplayTuning& current) {
    return preset.tuning.brightness == current.brightness &&
        preset.tuning.contrast == current.contrast &&
        preset.tuning.gamma == current.gamma &&
        preset.tuning.warmth == current.warmth &&
        (!preset.applyBacklight || preset.tuning.backlight == current.backlight);
}

std::wstring Truncate(const std::wstring& text, std::size_t length) {
    if (text.size() <= length) {
        return text;
    }
    return text.substr(0, length > 1 ? length - 1 : 0) + L"…";
}

std::wstring GammaText(int gamma) {
    wchar_t buffer[32]{};
    std::swprintf(buffer, std::size(buffer), L"%.2f", gamma / 100.0);
    return buffer;
}

std::wstring BrightnessText(int brightness) {
    const int offset = brightness - 50;
    return (offset > 0 ? L"+" : L"") + std::to_wstring(offset) + L"%";
}

std::wstring ContrastText(int contrast) {
    wchar_t buffer[32]{};
    std::swprintf(buffer, std::size(buffer), L"%.2f", std::clamp(contrast, 650, 1700) / 1000.0);
    return buffer;
}

HotkeyBinding NextDefaultHotkey(const std::vector<Preset>& presets) {
    for (std::uint32_t key = L'1'; key <= L'9'; ++key) {
        const HotkeyBinding candidate{HotkeyControl | HotkeyAlt, key};
        const bool used = std::any_of(presets.begin(), presets.end(), [&](const Preset& preset) {
            return preset.hotkey == candidate;
        });
        if (!used) {
            return candidate;
        }
    }
    return {};
}

std::wstring SafeFileName(std::wstring name) {
    constexpr std::wstring_view invalid = L"<>:\"/\\|?*";
    for (wchar_t& character : name) {
        if (invalid.find(character) != std::wstring_view::npos || character < 32) {
            character = L'-';
        }
    }
    while (!name.empty() && (name.back() == L'.' || name.back() == L' ')) name.pop_back();
    return name.empty() ? L"chromalite" : name;
}

std::wstring DerivedPackName(std::wstring base, std::wstring_view suffix) {
    constexpr std::size_t maximumLength = 80;
    if (base.empty()) base = L"ChromaLite";
    if (suffix.size() >= maximumLength) return std::wstring(suffix.substr(0, maximumLength));
    const std::size_t baseLimit = maximumLength - suffix.size();
    if (base.size() > baseLimit) {
        base.resize(baseLimit);
        if (!base.empty() && base.back() >= 0xD800 && base.back() <= 0xDBFF) {
            base.pop_back();
        }
    }
    base.append(suffix);
    return base;
}

HICON CreateBrandIcon() {
    constexpr int size = 32;
    BITMAPV5HEADER header{};
    header.bV5Size = sizeof(header);
    header.bV5Width = size;
    header.bV5Height = -size;
    header.bV5Planes = 1;
    header.bV5BitCount = 32;
    header.bV5Compression = BI_BITFIELDS;
    header.bV5RedMask = 0x00FF0000;
    header.bV5GreenMask = 0x0000FF00;
    header.bV5BlueMask = 0x000000FF;
    header.bV5AlphaMask = 0xFF000000;

    HDC screenDc = GetDC(nullptr);
    void* bits = nullptr;
    HBITMAP colorBitmap = CreateDIBSection(
        screenDc,
        reinterpret_cast<BITMAPINFO*>(&header),
        DIB_RGB_COLORS,
        &bits,
        nullptr,
        0);
    ReleaseDC(nullptr, screenDc);
    if (!colorBitmap || !bits) {
        return LoadIconW(nullptr, IDI_APPLICATION);
    }

    auto* pixels = static_cast<std::uint32_t*>(bits);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float t = (x + y) / static_cast<float>(2 * size - 2);
            const int red = static_cast<int>(124 + (22 - 124) * t);
            const int green = static_cast<int>(58 + (184 - 58) * t);
            const int blue = static_cast<int>(237 + (214 - 237) * t);
            pixels[y * size + x] = 0xFF000000U |
                (static_cast<std::uint32_t>(red) << 16U) |
                (static_cast<std::uint32_t>(green) << 8U) |
                static_cast<std::uint32_t>(blue);
        }
    }

    HDC memoryDc = CreateCompatibleDC(nullptr);
    const HGDIOBJ oldBitmap = SelectObject(memoryDc, colorBitmap);
    SetBkMode(memoryDc, TRANSPARENT);
    SetTextColor(memoryDc, RGB(255, 255, 255));
    HFONT font = CreateFontW(
        -24, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    const HGDIOBJ oldFont = SelectObject(memoryDc, font);
    RECT textRect{0, -1, size, size};
    DrawTextW(memoryDc, L"C", 1, &textRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(memoryDc, oldFont);
    SelectObject(memoryDc, oldBitmap);
    DeleteObject(font);
    DeleteDC(memoryDc);

    HBITMAP maskBitmap = CreateBitmap(size, size, 1, 1, nullptr);
    ICONINFO iconInfo{};
    iconInfo.fIcon = TRUE;
    iconInfo.hbmColor = colorBitmap;
    iconInfo.hbmMask = maskBitmap;
    HICON icon = CreateIconIndirect(&iconInfo);
    DeleteObject(maskBitmap);
    DeleteObject(colorBitmap);
    return icon;
}

} // namespace

enum class HitKind {
    None,
    TargetAll,
    TargetMonitor,
    Slider,
    Preset,
    EditHotkey,
    DeletePreset,
    SavePreset,
    ImportPack,
    ExportCurrent,
    ExportPack,
    PresetScrollUp,
    PresetScrollDown,
    Reset,
    Startup,
    Language,
    ModalSave,
    ModalCancel,
    ModalClearHotkey,
};

struct HitTarget {
    HitKind kind = HitKind::None;
    int index = -1;
    D2D1_RECT_F rect{};
};

class ChromaLiteApp {
public:
    explicit ChromaLiteApp(HINSTANCE instance)
        : instance_(instance), settings_(settingsStore_.Load()) {}

    ~ChromaLiteApp() {
        RemoveTrayIcon();
        if (trayIcon_) {
            DestroyIcon(trayIcon_);
        }
        if (editBrush_) {
            DeleteObject(editBrush_);
        }
        if (editFont_) {
            DeleteObject(editFont_);
        }
    }

    int Run(int showCommand, bool startInTray) {
        if (!InitializeWindow(showCommand, startInTray)) {
            MessageBoxW(nullptr, T(TextId::InitializationFailed), kWindowTitle, MB_ICONERROR | MB_OK);
            return 1;
        }

        monitorService_.Refresh(false);
        ClampMonitorSelection();
        monitorService_.ApplyGamma(settings_.current, settings_.targetAllMonitors, settings_.selectedMonitor);
        RegisterPresetHotkeys();
        StartMonitorRefresh();
        InvalidateRect(window_, nullptr, FALSE);

        MSG message{};
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        return static_cast<int>(message.wParam);
    }

private:
    bool InitializeWindow(int showCommand, bool startInTray) {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

        trayIcon_ = CreateBrandIcon();
        WNDCLASSEXW windowClass{};
        windowClass.cbSize = sizeof(windowClass);
        windowClass.style = CS_HREDRAW | CS_VREDRAW;
        windowClass.lpfnWndProc = StaticWindowProc;
        windowClass.hInstance = instance_;
        windowClass.hIcon = trayIcon_;
        windowClass.hIconSm = trayIcon_;
        windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        windowClass.lpszClassName = kWindowClass;
        if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return false;
        }

        const UINT initialDpi = GetDpiForSystem();
        RECT bounds{
            0,
            0,
            MulDiv(1120, static_cast<int>(initialDpi), 96),
            MulDiv(760, static_cast<int>(initialDpi), 96)};
        AdjustWindowRectExForDpi(&bounds, WS_OVERLAPPEDWINDOW, FALSE, 0, initialDpi);
        window_ = CreateWindowExW(
            0,
            kWindowClass,
            kWindowTitle,
            WS_OVERLAPPEDWINDOW,
            CW_USEDEFAULT,
            CW_USEDEFAULT,
            bounds.right - bounds.left,
            bounds.bottom - bounds.top,
            nullptr,
            nullptr,
            instance_,
            this);
        if (!window_) {
            return false;
        }

        dpi_ = GetDpiForWindow(window_);
        RECT dpiAdjusted{
            0,
            0,
            MulDiv(1120, static_cast<int>(dpi_), 96),
            MulDiv(760, static_cast<int>(dpi_), 96)};
        AdjustWindowRectExForDpi(&dpiAdjusted, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi_);
        SetWindowPos(
            window_,
            nullptr,
            0,
            0,
            dpiAdjusted.right - dpiAdjusted.left,
            dpiAdjusted.bottom - dpiAdjusted.top,
            SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOZORDER);

        BOOL dark = TRUE;
        DwmSetWindowAttribute(window_, 20, &dark, sizeof(dark));
        const DWORD cornerPreference = 2;
        DwmSetWindowAttribute(window_, 33, &cornerPreference, sizeof(cornerPreference));

        if (!InitializeGraphics()) {
            return false;
        }
        AddTrayIcon();

        if (!startInTray) {
            ShowWindow(window_, showCommand);
            UpdateWindow(window_);
        }
        return true;
    }

    bool InitializeGraphics() {
        HRESULT result = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory_.ReleaseAndGetAddressOf());
        if (FAILED(result)) {
            return false;
        }
        result = DWriteCreateFactory(
            DWRITE_FACTORY_TYPE_SHARED,
            __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(writeFactory_.ReleaseAndGetAddressOf()));
        if (FAILED(result)) {
            return false;
        }

        auto makeFormat = [&](float size, DWRITE_FONT_WEIGHT weight, ComPtr<IDWriteTextFormat>& output) {
            return writeFactory_->CreateTextFormat(
                L"Segoe UI Variable",
                nullptr,
                weight,
                DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL,
                size,
                L"zh-CN",
                output.ReleaseAndGetAddressOf());
        };

        return SUCCEEDED(makeFormat(30.0F, DWRITE_FONT_WEIGHT_SEMI_BOLD, titleFormat_)) &&
            SUCCEEDED(makeFormat(20.0F, DWRITE_FONT_WEIGHT_SEMI_BOLD, headingFormat_)) &&
            SUCCEEDED(makeFormat(14.0F, DWRITE_FONT_WEIGHT_NORMAL, bodyFormat_)) &&
            SUCCEEDED(makeFormat(12.0F, DWRITE_FONT_WEIGHT_NORMAL, smallFormat_)) &&
            SUCCEEDED(makeFormat(25.0F, DWRITE_FONT_WEIGHT_SEMI_BOLD, metricFormat_));
    }

    HRESULT EnsureRenderTarget() {
        if (renderTarget_) {
            return S_OK;
        }

        RECT client{};
        GetClientRect(window_, &client);
        const D2D1_SIZE_U size = D2D1::SizeU(
            static_cast<UINT32>(client.right),
            static_cast<UINT32>(client.bottom));
        HRESULT result = factory_->CreateHwndRenderTarget(
            D2D1::RenderTargetProperties(),
            D2D1::HwndRenderTargetProperties(window_, size),
            renderTarget_.ReleaseAndGetAddressOf());
        if (FAILED(result)) {
            return result;
        }
        renderTarget_->SetDpi(static_cast<float>(dpi_), static_cast<float>(dpi_));
        result = renderTarget_->CreateSolidColorBrush(Color(0xFFFFFF), solidBrush_.ReleaseAndGetAddressOf());
        if (FAILED(result)) {
            return result;
        }

        const std::array<D2D1_GRADIENT_STOP, 3> stops = {
            D2D1::GradientStop(0.0F, Color(0x7C3AED)),
            D2D1::GradientStop(0.52F, Color(0x2563EB)),
            D2D1::GradientStop(1.0F, Color(0x06B6D4)),
        };
        ComPtr<ID2D1GradientStopCollection> stopCollection;
        result = renderTarget_->CreateGradientStopCollection(
            stops.data(),
            static_cast<UINT32>(stops.size()),
            stopCollection.GetAddressOf());
        if (FAILED(result)) {
            return result;
        }
        return renderTarget_->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties(D2D1::Point2F(260.0F, 90.0F), D2D1::Point2F(1050.0F, 240.0F)),
            stopCollection.Get(),
            accentBrush_.ReleaseAndGetAddressOf());
    }

    void DiscardDeviceResources() {
        accentBrush_.Reset();
        solidBrush_.Reset();
        renderTarget_.Reset();
    }

    float Scale() const {
        return dpi_ / 96.0F;
    }

    D2D1_SIZE_F ClientSizeDip() const {
        RECT rect{};
        GetClientRect(window_, &rect);
        return D2D1::SizeF(rect.right / Scale(), rect.bottom / Scale());
    }

    void SetBrush(const D2D1_COLOR_F& color) {
        solidBrush_->SetColor(color);
    }

    void FillRounded(const D2D1_RECT_F& rect, float radius, const D2D1_COLOR_F& color) {
        SetBrush(color);
        renderTarget_->FillRoundedRectangle(D2D1::RoundedRect(rect, radius, radius), solidBrush_.Get());
    }

    void StrokeRounded(const D2D1_RECT_F& rect, float radius, const D2D1_COLOR_F& color, float width = 1.0F) {
        SetBrush(color);
        renderTarget_->DrawRoundedRectangle(D2D1::RoundedRect(rect, radius, radius), solidBrush_.Get(), width);
    }

    void DrawTextLine(
        const std::wstring& text,
        const D2D1_RECT_F& rect,
        IDWriteTextFormat* format,
        const D2D1_COLOR_F& color,
        DWRITE_TEXT_ALIGNMENT alignment = DWRITE_TEXT_ALIGNMENT_LEADING) {
        const auto previous = format->GetTextAlignment();
        format->SetTextAlignment(alignment);
        SetBrush(color);
        renderTarget_->DrawTextW(
            text.c_str(),
            static_cast<UINT32>(text.size()),
            format,
            rect,
            solidBrush_.Get(),
            D2D1_DRAW_TEXT_OPTIONS_CLIP);
        format->SetTextAlignment(previous);
    }

    void AddHit(HitKind kind, int index, const D2D1_RECT_F& rect) {
        hits_.push_back({kind, index, rect});
    }

    const wchar_t* T(TextId id) const {
        return Translate(settings_.language, id);
    }

    void Render() {
        if (FAILED(EnsureRenderTarget())) {
            return;
        }

        const D2D1_SIZE_F size = ClientSizeDip();
        hits_.clear();
        renderTarget_->BeginDraw();
        renderTarget_->SetTransform(D2D1::Matrix3x2F::Identity());
        renderTarget_->Clear(Color(0x111722));

        DrawSidebar(size);
        DrawMainContent(size);
        if (namingPreset_) {
            DrawSaveModal(size);
        } else if (hotkeyCapturePreset_ >= 0) {
            DrawHotkeyModal(size);
        }

        const HRESULT result = renderTarget_->EndDraw();
        if (result == D2DERR_RECREATE_TARGET) {
            DiscardDeviceResources();
        }
    }

    void DrawSidebar(const D2D1_SIZE_F& size) {
        constexpr float sidebarWidth = 228.0F;
        SetBrush(Color(0x0B1019));
        renderTarget_->FillRectangle(D2D1::RectF(0, 0, sidebarWidth, size.height), solidBrush_.Get());
        SetBrush(Color(0x1E293B));
        renderTarget_->FillRectangle(D2D1::RectF(sidebarWidth - 1, 0, sidebarWidth, size.height), solidBrush_.Get());

        const D2D1_RECT_F logoRect = D2D1::RectF(26, 25, 68, 67);
        renderTarget_->FillRoundedRectangle(D2D1::RoundedRect(logoRect, 12, 12), accentBrush_.Get());
        DrawTextLine(L"C", D2D1::RectF(26, 29, 68, 62), headingFormat_.Get(), Color(0xFFFFFF), DWRITE_TEXT_ALIGNMENT_CENTER);
        DrawTextLine(L"Chroma", D2D1::RectF(80, 27, 160, 55), headingFormat_.Get(), Color(0xF8FAFC));
        DrawTextLine(L"Lite", D2D1::RectF(151, 27, 205, 55), headingFormat_.Get(), Color(0x38BDF8));
        DrawTextLine(L"DISPLAY, REFINED", D2D1::RectF(81, 52, 205, 70), smallFormat_.Get(), Color(0x64748B));

        DrawTextLine(T(TextId::ApplicationScope), D2D1::RectF(27, 100, 200, 122), smallFormat_.Get(), Color(0x64748B));

        float y = 128.0F;
        const D2D1_RECT_F allRect = D2D1::RectF(20, y, 208, y + 42);
        DrawTargetButton(allRect, T(TextId::AllDisplays), L"ALL", settings_.targetAllMonitors);
        AddHit(HitKind::TargetAll, -1, allRect);
        y += 48.0F;

        const auto& monitors = monitorService_.Monitors();
        const int visibleMonitors = std::min<int>(static_cast<int>(monitors.size()), 5);
        for (int index = 0; index < visibleMonitors; ++index) {
            const auto& monitor = monitors[index];
            const D2D1_RECT_F monitorRect = D2D1::RectF(20, y, 208, y + 42);
            std::wstring badge = monitor.primary ? L"P" : std::to_wstring(index + 1);
            const std::wstring monitorName = monitor.friendlyName.empty()
                ? T(monitor.primary ? TextId::PrimaryMonitor : TextId::Monitor)
                : monitor.friendlyName;
            DrawTargetButton(
                monitorRect,
                Truncate(monitorName, 20),
                badge,
                !settings_.targetAllMonitors && settings_.selectedMonitor == index);
            AddHit(HitKind::TargetMonitor, index, monitorRect);
            y += 46.0F;
        }
        if (monitors.empty()) {
            DrawTextLine(T(TextId::NoActiveDisplays), D2D1::RectF(28, y, 205, y + 30), bodyFormat_.Get(), Color(0x94A3B8));
        }

        const float footerY = size.height - 170.0F;
        DrawTextLine(T(TextId::Preferences), D2D1::RectF(27, footerY, 200, footerY + 22), smallFormat_.Get(), Color(0x64748B));

        const D2D1_RECT_F languageRect = D2D1::RectF(20, footerY + 27, 208, footerY + 69);
        FillRounded(languageRect, 10, Color(0x111827));
        DrawTextLine(T(TextId::Language), D2D1::RectF(34, footerY + 38, 145, footerY + 62), bodyFormat_.Get(), Color(0xCBD5E1));
        const D2D1_RECT_F languagePill = D2D1::RectF(150, footerY + 35, 195, footerY + 61);
        FillRounded(languagePill, 13, Color(0x1E3A5F));
        DrawTextLine(
            settings_.language == UiLanguage::Chinese ? T(TextId::Chinese) : T(TextId::English),
            D2D1::RectF(languagePill.left + 3, languagePill.top + 5, languagePill.right - 3, languagePill.bottom - 3),
            smallFormat_.Get(), Color(0x7DD3FC), DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(HitKind::Language, -1, languageRect);

        const D2D1_RECT_F startupRect = D2D1::RectF(20, footerY + 76, 208, footerY + 118);
        FillRounded(startupRect, 10, Color(0x111827));
        DrawTextLine(T(TextId::StartWithWindows), D2D1::RectF(34, footerY + 87, 164, footerY + 111), bodyFormat_.Get(), Color(0xCBD5E1));
        DrawToggle(D2D1::RectF(166, footerY + 87, 194, footerY + 105), settings_.startWithWindows);
        AddHit(HitKind::Startup, -1, startupRect);

        DrawTextLine(L"v0.3.0  ·  Native x64", D2D1::RectF(28, size.height - 31, 205, size.height - 10), smallFormat_.Get(), Color(0x475569));
    }

    void DrawTargetButton(const D2D1_RECT_F& rect, const std::wstring& label, const std::wstring& badge, bool selected) {
        if (selected) {
            FillRounded(rect, 11, Color(0x1E3A5F));
            StrokeRounded(rect, 11, Color(0x2563EB, 0.65F));
        }
        FillRounded(D2D1::RectF(rect.left + 9, rect.top + 9, rect.left + 33, rect.top + 33), 7,
            selected ? Color(0x2563EB) : Color(0x1E293B));
        DrawTextLine(badge, D2D1::RectF(rect.left + 9, rect.top + 12, rect.left + 33, rect.top + 30),
            smallFormat_.Get(), selected ? Color(0xFFFFFF) : Color(0x94A3B8), DWRITE_TEXT_ALIGNMENT_CENTER);
        DrawTextLine(label, D2D1::RectF(rect.left + 43, rect.top + 11, rect.right - 8, rect.bottom - 7),
            bodyFormat_.Get(), selected ? Color(0xE0F2FE) : Color(0x94A3B8));
    }

    void DrawToggle(const D2D1_RECT_F& rect, bool enabled) {
        FillRounded(rect, 9, enabled ? Color(0x2563EB) : Color(0x334155));
        const float centerX = enabled ? rect.right - 9 : rect.left + 9;
        SetBrush(Color(0xFFFFFF));
        renderTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(centerX, (rect.top + rect.bottom) / 2), 6, 6), solidBrush_.Get());
    }

    void DrawMainContent(const D2D1_SIZE_F& size) {
        const float left = 260.0F;
        const float right = size.width - 28.0F;
        const float contentWidth = right - left;

        DrawTextLine(T(TextId::HeroTitle), D2D1::RectF(left, 25, right - 400, 66), titleFormat_.Get(), Color(0xF8FAFC));
        DrawTextLine(T(TextId::HeroSubtitle), D2D1::RectF(left, 64, right - 400, 87), bodyFormat_.Get(), Color(0x94A3B8));

        if (!statusMessage_.empty()) {
            const D2D1_RECT_F toast = D2D1::RectF(right - 390, 29, right, 69);
            FillRounded(toast, 18, Color(statusIsError_ ? 0x451A24 : 0x0F2F2C));
            DrawTextLine(statusMessage_, D2D1::RectF(toast.left + 15, toast.top + 8, toast.right - 12, toast.bottom - 6),
                smallFormat_.Get(), Color(statusIsError_ ? 0xFDA4AF : 0x6EE7B7), DWRITE_TEXT_ALIGNMENT_CENTER);
        }

        const D2D1_RECT_F hero = D2D1::RectF(left, 96, right, 236);
        renderTarget_->FillRoundedRectangle(D2D1::RoundedRect(hero, 20, 20), accentBrush_.Get());
        SetBrush(Color(0x06101F, 0.22F));
        renderTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(hero.right - 85, hero.top + 32), 100, 100), solidBrush_.Get());
        SetBrush(Color(0xFFFFFF, 0.09F));
        renderTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(hero.right - 170, hero.bottom + 28), 130, 80), solidBrush_.Get());

        DrawTextLine(T(TextId::CurrentPicture), D2D1::RectF(left + 25, 113, left + 180, 137), smallFormat_.Get(), Color(0xDBEAFE));
        const std::wstring scope = settings_.targetAllMonitors
            ? T(TextId::AllDisplays)
            : CurrentMonitorName();
        DrawTextLine(scope, D2D1::RectF(left + 25, 140, left + 295, 174), headingFormat_.Get(), Color(0xFFFFFF));
        const std::wstring apiStatus = monitorService_.HasBacklightSupport(settings_.targetAllMonitors, settings_.selectedMonitor)
            ? T(TextId::SoftwareAndDdc)
            : T(TextId::SoftwareOnly);
        DrawTextLine(apiStatus, D2D1::RectF(left + 25, 181, left + 345, 204), smallFormat_.Get(), Color(0xDBEAFE));

        DrawHeroMetric(T(TextId::BrightnessShort), BrightnessText(settings_.current.brightness), hero.right - 385, 125);
        DrawHeroMetric(T(TextId::ContrastShort), ContrastText(settings_.current.contrast), hero.right - 255, 125);
        DrawHeroMetric(T(TextId::Gamma), GammaText(settings_.current.gamma), hero.right - 125, 125);

        constexpr float gap = 18.0F;
        constexpr float presetWidth = 286.0F;
        const float cardsTop = 256.0F;
        const float cardsBottom = size.height - 58.0F;
        const float controlsWidth = contentWidth - presetWidth - gap;
        const D2D1_RECT_F controls = D2D1::RectF(left, cardsTop, left + controlsWidth, cardsBottom);
        const D2D1_RECT_F presets = D2D1::RectF(controls.right + gap, cardsTop, right, cardsBottom);
        DrawControlsCard(controls);
        DrawPresetsCard(presets);

        DrawTextLine(T(TextId::SafetyHint),
            D2D1::RectF(left + 2, size.height - 38, right, size.height - 13), smallFormat_.Get(), Color(0x64748B));
    }

    void DrawHeroMetric(const std::wstring& label, const std::wstring& value, float x, float y) {
        DrawTextLine(label, D2D1::RectF(x, y, x + 105, y + 20), smallFormat_.Get(), Color(0xDBEAFE));
        DrawTextLine(value, D2D1::RectF(x, y + 24, x + 110, y + 58), metricFormat_.Get(), Color(0xFFFFFF));
    }

    void DrawControlsCard(const D2D1_RECT_F& rect) {
        FillRounded(rect, 18, Color(0x171E2B));
        StrokeRounded(rect, 18, Color(0x263244));
        DrawTextLine(T(TextId::PictureTuning), D2D1::RectF(rect.left + 24, rect.top + 19, rect.right - 160, rect.top + 48),
            headingFormat_.Get(), Color(0xF1F5F9));

        const D2D1_RECT_F resetRect = D2D1::RectF(rect.right - 114, rect.top + 17, rect.right - 20, rect.top + 47);
        FillRounded(resetRect, 15, Color(0x252F40));
        DrawTextLine(T(TextId::ResetDefaults), D2D1::RectF(resetRect.left + 8, resetRect.top + 6, resetRect.right - 8, resetRect.bottom - 4),
            smallFormat_.Get(), Color(0xCBD5E1), DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(HitKind::Reset, -1, resetRect);

        const std::array<std::wstring, 5> labels = {
            T(TextId::Brightness), T(TextId::Contrast), T(TextId::Gamma), T(TextId::EyeWarmth), T(TextId::HardwareBacklight)};
        const std::array<std::wstring, 5> hints = {
            T(TextId::SoftwareLuma), T(TextId::LayerStrength), T(TextId::Midtones), T(TextId::ReduceBlueLight), T(TextId::DdcCi)};
        const std::array<int, 5> values = {
            settings_.current.brightness,
            settings_.current.contrast,
            settings_.current.gamma,
            settings_.current.warmth,
            settings_.current.backlight,
        };

        const float usableHeight = rect.bottom - rect.top - 72.0F;
        const float rowStep = usableHeight / 5.0F;
        for (int index = 0; index < 5; ++index) {
            const float rowTop = rect.top + 55.0F + index * rowStep;
            const bool enabled = index != 4 || monitorService_.HasBacklightSupport(settings_.targetAllMonitors, settings_.selectedMonitor);
            const D2D1_COLOR_F primary = enabled ? Color(0xE2E8F0) : Color(0x64748B);
            DrawTextLine(labels[index], D2D1::RectF(rect.left + 24, rowTop, rect.left + 115, rowTop + 22), bodyFormat_.Get(), primary);
            DrawTextLine(hints[index], D2D1::RectF(rect.left + 105, rowTop + 2, rect.right - 90, rowTop + 22), smallFormat_.Get(), Color(0x64748B));

            std::wstring valueText;
            if (index == 0) {
                valueText = BrightnessText(values[index]);
            } else if (index == 1) {
                valueText = ContrastText(values[index]);
            } else if (index == 2) {
                valueText = GammaText(values[index]);
            } else {
                valueText = std::to_wstring(values[index]) + L"%";
            }
            DrawTextLine(valueText, D2D1::RectF(rect.right - 88, rowTop, rect.right - 24, rowTop + 22),
                bodyFormat_.Get(), primary, DWRITE_TEXT_ALIGNMENT_TRAILING);

            const float trackLeft = rect.left + 24;
            const float trackRight = rect.right - 24;
            const float trackY = rowTop + 31;
            const D2D1_RECT_F track = D2D1::RectF(trackLeft, trackY, trackRight, trackY + 5);
            FillRounded(track, 2.5F, Color(enabled ? 0x303B4D : 0x242C39));

            float fraction = 0;
            if (index == 1) {
                fraction = (values[index] - 650) / 1050.0F;
            } else if (index == 2) {
                fraction = (values[index] - 60) / 240.0F;
            } else {
                fraction = values[index] / 100.0F;
            }
            fraction = std::clamp(fraction, 0.0F, 1.0F);
            const float knobX = trackLeft + (trackRight - trackLeft) * fraction;
            if (enabled) {
                const D2D1_RECT_F fill = D2D1::RectF(trackLeft, trackY, knobX, trackY + 5);
                FillRounded(fill, 2.5F, index == 3 ? Color(0xF59E0B) : Color(0x3B82F6));
                SetBrush(Color(0x0F172A));
                renderTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(knobX, trackY + 2.5F), 8.5F, 8.5F), solidBrush_.Get());
                SetBrush(index == 3 ? Color(0xFBBF24) : Color(0x60A5FA));
                renderTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(knobX, trackY + 2.5F), 5.5F, 5.5F), solidBrush_.Get());
                AddHit(HitKind::Slider, index, D2D1::RectF(trackLeft - 4, trackY - 10, trackRight + 4, trackY + 16));
            }
            sliderTracks_[index] = {trackLeft, trackRight};
        }
    }

    void DrawPresetsCard(const D2D1_RECT_F& rect) {
        FillRounded(rect, 18, Color(0x171E2B));
        StrokeRounded(rect, 18, Color(0x263244));
        DrawTextLine(T(TextId::QuickPresets), D2D1::RectF(rect.left + 21, rect.top + 19, rect.right - 20, rect.top + 47),
            headingFormat_.Get(), Color(0xF1F5F9));
        DrawTextLine(T(TextId::HotkeyHint), D2D1::RectF(rect.left + 21, rect.top + 48, rect.right - 20, rect.top + 68),
            smallFormat_.Get(), Color(0x64748B));

        const float listTop = rect.top + 77;
        const float buttonHeight = 47;
        const float gap = 7;
        const float saveHeight = 42;
        const float saveTop = rect.bottom - 58;
        const float fileActionsTop = rect.bottom - 101;
        const int visibleCount = std::max(1, static_cast<int>((fileActionsTop - listTop) / (buttonHeight + gap)));
        presetListRect_ = D2D1::RectF(rect.left + 15, listTop, rect.right - 15, fileActionsTop);
        presetVisibleCount_ = visibleCount;
        const int maxScroll = std::max(0, static_cast<int>(settings_.presets.size()) - visibleCount);
        presetScroll_ = std::clamp(presetScroll_, 0, maxScroll);
        if (maxScroll > 0) {
            const D2D1_RECT_F upRect = D2D1::RectF(rect.right - 67, rect.top + 17, rect.right - 43, rect.top + 42);
            const D2D1_RECT_F downRect = D2D1::RectF(rect.right - 39, rect.top + 17, rect.right - 15, rect.top + 42);
            FillRounded(upRect, 7, presetScroll_ > 0 ? Color(0x334155) : Color(0x202938));
            FillRounded(downRect, 7, presetScroll_ < maxScroll ? Color(0x334155) : Color(0x202938));
            DrawTextLine(L"↑", upRect, smallFormat_.Get(), presetScroll_ > 0 ? Color(0xCBD5E1) : Color(0x475569), DWRITE_TEXT_ALIGNMENT_CENTER);
            DrawTextLine(L"↓", downRect, smallFormat_.Get(), presetScroll_ < maxScroll ? Color(0xCBD5E1) : Color(0x475569), DWRITE_TEXT_ALIGNMENT_CENTER);
            if (presetScroll_ > 0) AddHit(HitKind::PresetScrollUp, -1, upRect);
            if (presetScroll_ < maxScroll) AddHit(HitKind::PresetScrollDown, -1, downRect);
        }

        int row = 0;
        for (int index = presetScroll_; index < static_cast<int>(settings_.presets.size()) && row < visibleCount; ++index, ++row) {
            const auto& preset = settings_.presets[index];
            const float top = listTop + row * (buttonHeight + gap);
            const D2D1_RECT_F presetRect = D2D1::RectF(rect.left + 15, top, rect.right - 15, top + buttonHeight);
            const bool active = IsPresetActive(preset, settings_.current);
            FillRounded(presetRect, 11, active ? Color(0x1E3A5F) : Color(0x202938));
            if (active) {
                StrokeRounded(presetRect, 11, Color(0x3B82F6, 0.75F));
            }
            const D2D1_RECT_F hotkeyRect = D2D1::RectF(presetRect.left + 10, presetRect.top + 10, presetRect.left + 58, presetRect.top + 37);
            const bool hotkeyConflict = preset.hotkey.IsAssigned() && !hotkeyRegistered_[index];
            FillRounded(hotkeyRect, 8,
                hotkeyConflict ? Color(0x7F1D1D) : active ? Color(0x2563EB) : Color(0x334155));
            DrawTextLine(HotkeyKeyName(preset.hotkey.virtualKey),
                D2D1::RectF(hotkeyRect.left + 3, hotkeyRect.top + 3, hotkeyRect.right - 3, hotkeyRect.bottom - 3),
                smallFormat_.Get(), Color(0xFFFFFF), DWRITE_TEXT_ALIGNMENT_CENTER);
            DrawTextLine(Truncate(preset.name, 15),
                D2D1::RectF(presetRect.left + 68, presetRect.top + 8, presetRect.right - 35, presetRect.top + 29),
                bodyFormat_.Get(), active ? Color(0xE0F2FE) : Color(0xCBD5E1));
            const std::wstring details = FormatHotkey(preset.hotkey);
            DrawTextLine(details,
                D2D1::RectF(presetRect.left + 68, presetRect.top + 27, presetRect.right - 34, presetRect.bottom - 3),
                smallFormat_.Get(), Color(0x64748B));
            DrawTextLine(preset.isDefault ? L"◆" : L"×", D2D1::RectF(presetRect.right - 30, presetRect.top + 13, presetRect.right - 9, presetRect.top + 34),
                bodyFormat_.Get(), Color(0x64748B), DWRITE_TEXT_ALIGNMENT_CENTER);
            AddHit(HitKind::EditHotkey, index, hotkeyRect);
            AddHit(HitKind::Preset, index, D2D1::RectF(hotkeyRect.right + 4, presetRect.top, presetRect.right - 34, presetRect.bottom));
            if (!preset.isDefault) {
                AddHit(HitKind::DeletePreset, index, D2D1::RectF(presetRect.right - 34, presetRect.top, presetRect.right, presetRect.bottom));
            }
        }

        const float actionGap = 6;
        const float actionLeft = rect.left + 15;
        const float actionRight = rect.right - 15;
        const float actionWidth = (actionRight - actionLeft - actionGap * 2) / 3;
        const std::array<std::pair<TextId, HitKind>, 3> fileActions = {{
            {TextId::ImportPack, HitKind::ImportPack},
            {TextId::ExportCurrent, HitKind::ExportCurrent},
            {TextId::ExportPack, HitKind::ExportPack},
        }};
        for (int index = 0; index < 3; ++index) {
            const float left = actionLeft + index * (actionWidth + actionGap);
            const D2D1_RECT_F actionRect = D2D1::RectF(left, fileActionsTop, left + actionWidth, fileActionsTop + 32);
            FillRounded(actionRect, 9, Color(0x252F40));
            DrawTextLine(T(fileActions[index].first), D2D1::RectF(actionRect.left + 3, actionRect.top + 7, actionRect.right - 3, actionRect.bottom - 4),
                smallFormat_.Get(), Color(0xCBD5E1), DWRITE_TEXT_ALIGNMENT_CENTER);
            AddHit(fileActions[index].second, -1, actionRect);
        }

        const D2D1_RECT_F saveRect = D2D1::RectF(rect.left + 15, saveTop, rect.right - 15, saveTop + saveHeight);
        const bool canSave = settings_.presets.size() < kMaximumPresets;
        FillRounded(saveRect, 12, canSave ? Color(0x2563EB) : Color(0x334155));
        DrawTextLine(canSave ? T(TextId::SaveCurrentPreset) : T(TextId::PresetLimit),
            D2D1::RectF(saveRect.left + 10, saveRect.top + 10, saveRect.right - 10, saveRect.bottom - 6),
            bodyFormat_.Get(), canSave ? Color(0xFFFFFF) : Color(0x94A3B8), DWRITE_TEXT_ALIGNMENT_CENTER);
        if (canSave) {
            AddHit(HitKind::SavePreset, -1, saveRect);
        }
    }

    void DrawSaveModal(const D2D1_SIZE_F& size) {
        SetBrush(Color(0x020617, 0.78F));
        renderTarget_->FillRectangle(D2D1::RectF(0, 0, size.width, size.height), solidBrush_.Get());

        const float width = 420;
        const float height = 224;
        const float left = (size.width - width) / 2;
        const float top = (size.height - height) / 2;
        const D2D1_RECT_F modal = D2D1::RectF(left, top, left + width, top + height);
        FillRounded(modal, 20, Color(0x171E2B));
        StrokeRounded(modal, 20, Color(0x334155));
        DrawTextLine(T(TextId::SavePresetTitle), D2D1::RectF(left + 25, top + 21, modal.right - 25, top + 51),
            headingFormat_.Get(), Color(0xF8FAFC));
        const HotkeyBinding hotkey = NextDefaultHotkey(settings_.presets);
        DrawTextLine(std::wstring(T(TextId::AutoBindHotkey)) + FormatHotkey(hotkey),
            D2D1::RectF(left + 25, top + 54, modal.right - 25, top + 76),
            smallFormat_.Get(), Color(0x94A3B8));

        const D2D1_RECT_F editOutline = D2D1::RectF(left + 25, top + 86, modal.right - 25, top + 126);
        StrokeRounded(editOutline, 9, Color(0x3B82F6));
        PositionPresetEdit(editOutline);

        const D2D1_RECT_F cancelRect = D2D1::RectF(modal.right - 208, modal.bottom - 58, modal.right - 118, modal.bottom - 20);
        const D2D1_RECT_F saveRect = D2D1::RectF(modal.right - 108, modal.bottom - 58, modal.right - 25, modal.bottom - 20);
        FillRounded(cancelRect, 11, Color(0x293446));
        FillRounded(saveRect, 11, Color(0x2563EB));
        DrawTextLine(T(TextId::Cancel), D2D1::RectF(cancelRect.left, cancelRect.top + 8, cancelRect.right, cancelRect.bottom - 5),
            bodyFormat_.Get(), Color(0xCBD5E1), DWRITE_TEXT_ALIGNMENT_CENTER);
        DrawTextLine(T(TextId::Save), D2D1::RectF(saveRect.left, saveRect.top + 8, saveRect.right, saveRect.bottom - 5),
            bodyFormat_.Get(), Color(0xFFFFFF), DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(HitKind::ModalCancel, -1, cancelRect);
        AddHit(HitKind::ModalSave, -1, saveRect);
    }

    void DrawHotkeyModal(const D2D1_SIZE_F& size) {
        if (hotkeyCapturePreset_ < 0 || hotkeyCapturePreset_ >= static_cast<int>(settings_.presets.size())) {
            return;
        }
        SetBrush(Color(0x020617, 0.78F));
        renderTarget_->FillRectangle(D2D1::RectF(0, 0, size.width, size.height), solidBrush_.Get());

        const float width = 460;
        const float height = 232;
        const float left = (size.width - width) / 2;
        const float top = (size.height - height) / 2;
        const D2D1_RECT_F modal = D2D1::RectF(left, top, left + width, top + height);
        FillRounded(modal, 20, Color(0x171E2B));
        StrokeRounded(modal, 20, Color(0x334155));
        DrawTextLine(T(TextId::SetShortcutTitle), D2D1::RectF(left + 25, top + 21, modal.right - 25, top + 51),
            headingFormat_.Get(), Color(0xF8FAFC));
        DrawTextLine(Truncate(settings_.presets[hotkeyCapturePreset_].name, 30),
            D2D1::RectF(left + 25, top + 54, modal.right - 25, top + 76), smallFormat_.Get(), Color(0x60A5FA));
        DrawTextLine(T(TextId::ShortcutPrompt), D2D1::RectF(left + 25, top + 82, modal.right - 25, top + 104),
            smallFormat_.Get(), Color(0x94A3B8));

        const D2D1_RECT_F shortcutRect = D2D1::RectF(left + 25, top + 113, modal.right - 25, top + 153);
        FillRounded(shortcutRect, 10, Color(0x101827));
        StrokeRounded(shortcutRect, 10, Color(0x3B82F6));
        DrawTextLine(
            std::wstring(T(TextId::ShortcutCurrent)) + FormatHotkey(settings_.presets[hotkeyCapturePreset_].hotkey),
            D2D1::RectF(shortcutRect.left + 14, shortcutRect.top + 9, shortcutRect.right - 14, shortcutRect.bottom - 6),
            bodyFormat_.Get(), Color(0xE0F2FE), DWRITE_TEXT_ALIGNMENT_CENTER);

        const D2D1_RECT_F clearRect = D2D1::RectF(modal.right - 250, modal.bottom - 58, modal.right - 120, modal.bottom - 20);
        const D2D1_RECT_F cancelRect = D2D1::RectF(modal.right - 108, modal.bottom - 58, modal.right - 25, modal.bottom - 20);
        FillRounded(clearRect, 11, Color(0x293446));
        FillRounded(cancelRect, 11, Color(0x2563EB));
        DrawTextLine(T(TextId::ClearShortcut), D2D1::RectF(clearRect.left + 5, clearRect.top + 8, clearRect.right - 5, clearRect.bottom - 5),
            bodyFormat_.Get(), Color(0xCBD5E1), DWRITE_TEXT_ALIGNMENT_CENTER);
        DrawTextLine(T(TextId::Cancel), D2D1::RectF(cancelRect.left, cancelRect.top + 8, cancelRect.right, cancelRect.bottom - 5),
            bodyFormat_.Get(), Color(0xFFFFFF), DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(HitKind::ModalClearHotkey, -1, clearRect);
        AddHit(HitKind::ModalCancel, -1, cancelRect);
    }

    void PositionPresetEdit(const D2D1_RECT_F& rect) {
        if (!presetEdit_) {
            return;
        }
        const float scale = Scale();
        MoveWindow(
            presetEdit_,
            static_cast<int>((rect.left + 10) * scale),
            static_cast<int>((rect.top + 6) * scale),
            static_cast<int>((rect.right - rect.left - 20) * scale),
            static_cast<int>((rect.bottom - rect.top - 12) * scale),
            TRUE);
    }

    std::wstring CurrentMonitorName() const {
        const auto& monitors = monitorService_.Monitors();
        if (settings_.selectedMonitor >= 0 && settings_.selectedMonitor < static_cast<int>(monitors.size())) {
            const auto& monitor = monitors[settings_.selectedMonitor];
            const std::wstring name = monitor.friendlyName.empty()
                ? T(monitor.primary ? TextId::PrimaryMonitor : TextId::Monitor)
                : monitor.friendlyName;
            return Truncate(name, 34);
        }
        return T(TextId::CurrentDisplay);
    }

    std::optional<HitTarget> HitTest(float x, float y) const {
        for (auto iterator = hits_.rbegin(); iterator != hits_.rend(); ++iterator) {
            if (Contains(iterator->rect, x, y)) {
                return *iterator;
            }
        }
        return std::nullopt;
    }

    void HandleMouseDown(float x, float y) {
        const auto target = HitTest(x, y);
        if (!target) {
            return;
        }
        if (namingPreset_ && target->kind != HitKind::ModalSave && target->kind != HitKind::ModalCancel) {
            return;
        }
        if (hotkeyCapturePreset_ >= 0 && target->kind != HitKind::ModalClearHotkey && target->kind != HitKind::ModalCancel) {
            return;
        }

        switch (target->kind) {
        case HitKind::TargetAll:
            settings_.targetAllMonitors = true;
            settings_.current.backlight = monitorService_.CurrentBacklightPercent(true, 0);
            SaveSettings();
            InvalidateRect(window_, nullptr, FALSE);
            break;
        case HitKind::TargetMonitor:
            settings_.targetAllMonitors = false;
            settings_.selectedMonitor = target->index;
            settings_.current.backlight = monitorService_.CurrentBacklightPercent(false, target->index);
            SaveSettings();
            InvalidateRect(window_, nullptr, FALSE);
            break;
        case HitKind::Slider:
            draggingSlider_ = target->index;
            SetCapture(window_);
            UpdateSlider(target->index, x, false);
            break;
        case HitKind::Preset:
            ApplyPreset(target->index);
            break;
        case HitKind::EditHotkey:
            BeginHotkeyCapture(target->index);
            break;
        case HitKind::DeletePreset:
            DeletePreset(target->index);
            break;
        case HitKind::SavePreset:
            BeginSavePreset();
            break;
        case HitKind::ImportPack:
            ImportPresetPack();
            break;
        case HitKind::ExportCurrent:
            ExportCurrentPreset();
            break;
        case HitKind::ExportPack:
            ExportAllPresets();
            break;
        case HitKind::PresetScrollUp:
            presetScroll_ = std::max(0, presetScroll_ - 1);
            InvalidateRect(window_, nullptr, FALSE);
            break;
        case HitKind::PresetScrollDown:
            presetScroll_ = std::min(
                std::max(0, static_cast<int>(settings_.presets.size()) - presetVisibleCount_),
                presetScroll_ + 1);
            InvalidateRect(window_, nullptr, FALSE);
            break;
        case HitKind::Reset:
            ResetSoftwareTuning();
            break;
        case HitKind::Startup:
            ToggleStartup();
            break;
        case HitKind::Language:
            ToggleLanguage();
            break;
        case HitKind::ModalSave:
            CommitSavePreset();
            break;
        case HitKind::ModalCancel:
            if (namingPreset_) {
                EndSavePreset();
            } else {
                EndHotkeyCapture();
            }
            break;
        case HitKind::ModalClearHotkey:
            ClearCapturedHotkey();
            break;
        default:
            break;
        }
    }

    void UpdateSlider(int index, float x, bool finalUpdate) {
        if (index < 0 || index >= 5) {
            return;
        }
        const auto [left, right] = sliderTracks_[index];
        const float fraction = std::clamp((x - left) / std::max(1.0F, right - left), 0.0F, 1.0F);
        int value = static_cast<int>(std::lround(fraction * 100));
        if (index == 1) {
            value = 650 + static_cast<int>(std::lround(fraction * 1050));
        } else if (index == 2) {
            value = 60 + static_cast<int>(std::lround(fraction * 240));
        }

        switch (index) {
        case 0: settings_.current.brightness = value; break;
        case 1: settings_.current.contrast = value; break;
        case 2: settings_.current.gamma = value; break;
        case 3: settings_.current.warmth = value; break;
        case 4:
            settings_.current.backlight = value;
            KillTimer(window_, kHardwareTimer);
            SetTimer(window_, kHardwareTimer, finalUpdate ? 1 : 160, nullptr);
            break;
        default: break;
        }

        if (index < 4) {
            monitorService_.ApplyGamma(settings_.current, settings_.targetAllMonitors, settings_.selectedMonitor);
        }
        if (finalUpdate) {
            SaveSettings();
        }
        InvalidateRect(window_, nullptr, FALSE);
    }

    void ApplyPreset(int index) {
        if (index < 0 || index >= static_cast<int>(settings_.presets.size())) {
            return;
        }
        const Preset& preset = settings_.presets[index];
        const int previousBacklight = settings_.current.backlight;
        settings_.current = preset.tuning;
        if (!preset.applyBacklight) {
            settings_.current.backlight = previousBacklight;
        }
        const bool gammaOk = monitorService_.ApplyGamma(settings_.current, settings_.targetAllMonitors, settings_.selectedMonitor);
        if (preset.applyBacklight && monitorService_.HasBacklightSupport(settings_.targetAllMonitors, settings_.selectedMonitor)) {
            KillTimer(window_, kHardwareTimer);
            SetTimer(window_, kHardwareTimer, 1, nullptr);
        }
        SaveSettings();
        ShowStatus(
            gammaOk
                ? std::wstring(T(TextId::AppliedPrefix)) + settings_.presets[index].name + T(TextId::AppliedSuffix)
                : T(TextId::DriverRejected),
            !gammaOk);
        InvalidateRect(window_, nullptr, FALSE);
    }

    void DeletePreset(int index) {
        if (index < 0 || index >= static_cast<int>(settings_.presets.size())) {
            return;
        }
        if (settings_.presets[index].isDefault) {
            return;
        }
        const std::wstring prompt = std::wstring(T(TextId::DeletePrefix)) + settings_.presets[index].name + T(TextId::DeleteSuffix);
        if (MessageBoxW(window_, prompt.c_str(), kWindowTitle, MB_ICONQUESTION | MB_YESNO) != IDYES) {
            return;
        }
        settings_.presets.erase(settings_.presets.begin() + index);
        RegisterPresetHotkeys();
        SaveSettings();
        InvalidateRect(window_, nullptr, FALSE);
    }

    const Preset* FindDefaultPreset() const {
        const auto iterator = std::find_if(settings_.presets.begin(), settings_.presets.end(), [](const Preset& preset) {
            return preset.isDefault;
        });
        return iterator == settings_.presets.end() ? nullptr : &*iterator;
    }

    void ImportPresetPack() {
        const auto path = ShowOpenJsonDialog(
            window_,
            T(TextId::ImportPack),
            T(TextId::JsonPresetFiles),
            T(TextId::AllFiles));
        if (!path) return;

        PresetPack pack;
        std::wstring error;
        if (!LoadPresetPack(*path, pack, error)) {
            const std::wstring message = std::wstring(T(TextId::ImportFailed)) + T(TextId::TechnicalDetails) + error;
            MessageBoxW(window_, message.c_str(), kWindowTitle, MB_ICONERROR | MB_OK);
            return;
        }
        if (MessageBoxW(window_, T(TextId::ImportReplacePrompt), kWindowTitle, MB_ICONQUESTION | MB_YESNO) != IDYES) {
            return;
        }

        settings_.presets = std::move(pack.presets);
        settings_.presetPackName = pack.name;
        settings_.presetPackDescription = pack.description;
        presetScroll_ = 0;
        const bool hotkeysReady = RegisterPresetHotkeys(false);
        SaveSettings();
        if (hotkeysReady) {
            ShowStatus(std::wstring(T(TextId::ImportedPrefix)) + Truncate(pack.name, 24) + T(TextId::ImportedSuffix));
        } else {
            ShowStatus(T(TextId::HotkeyConflict), true);
        }
        InvalidateRect(window_, nullptr, FALSE);
    }

    void ExportCurrentPreset() {
        const Preset* defaultPreset = FindDefaultPreset();
        if (!defaultPreset) {
            MessageBoxW(window_, T(TextId::DefaultMissing), kWindowTitle, MB_ICONERROR | MB_OK);
            return;
        }

        Preset current;
        const auto active = std::find_if(settings_.presets.begin(), settings_.presets.end(), [&](const Preset& preset) {
            return IsPresetActive(preset, settings_.current);
        });
        if (active != settings_.presets.end()) {
            current = *active;
        } else {
            current.name = T(TextId::CurrentPicture);
            current.tuning = settings_.current;
            current.hotkey = {};
        }
        const std::wstring packName = DerivedPackName(settings_.presetPackName, L"-current");
        PresetPack pack = MakeCurrentPresetPack(packName, *defaultPreset, current);
        const auto path = ShowSaveJsonDialog(
            window_,
            T(TextId::ExportCurrent),
            SafeFileName(packName) + L".json",
            T(TextId::JsonPresetFiles),
            T(TextId::AllFiles));
        if (!path) return;

        std::wstring error;
        if (!SavePresetPack(*path, pack, error)) {
            const std::wstring message = std::wstring(T(TextId::ExportFailed)) + T(TextId::TechnicalDetails) + error;
            MessageBoxW(window_, message.c_str(), kWindowTitle, MB_ICONERROR | MB_OK);
            return;
        }
        ShowStatus(T(TextId::ExportSucceeded));
    }

    void ExportAllPresets() {
        PresetPack pack;
        pack.name = settings_.presetPackName.empty() ? L"ChromaLite" : settings_.presetPackName;
        pack.description = settings_.presetPackDescription.empty()
            ? L"ChromaLite preset pack"
            : settings_.presetPackDescription;
        pack.presets = settings_.presets;
        const auto path = ShowSaveJsonDialog(
            window_,
            T(TextId::ExportPack),
            SafeFileName(pack.name) + L".json",
            T(TextId::JsonPresetFiles),
            T(TextId::AllFiles));
        if (!path) return;

        std::wstring error;
        if (!SavePresetPack(*path, pack, error)) {
            const std::wstring message = std::wstring(T(TextId::ExportFailed)) + T(TextId::TechnicalDetails) + error;
            MessageBoxW(window_, message.c_str(), kWindowTitle, MB_ICONERROR | MB_OK);
            return;
        }
        ShowStatus(T(TextId::ExportSucceeded));
    }

    void BeginHotkeyCapture(int index) {
        if (index < 0 || index >= static_cast<int>(settings_.presets.size())) {
            return;
        }
        hotkeyCapturePreset_ = index;
        SetFocus(window_);
        InvalidateRect(window_, nullptr, FALSE);
    }

    void EndHotkeyCapture() {
        hotkeyCapturePreset_ = -1;
        SetFocus(window_);
        InvalidateRect(window_, nullptr, FALSE);
    }

    void CaptureHotkey(UINT key) {
        if (hotkeyCapturePreset_ < 0 || hotkeyCapturePreset_ >= static_cast<int>(settings_.presets.size())) {
            return;
        }
        if (key == VK_CONTROL || key == VK_LCONTROL || key == VK_RCONTROL ||
            key == VK_MENU || key == VK_LMENU || key == VK_RMENU ||
            key == VK_SHIFT || key == VK_LSHIFT || key == VK_RSHIFT ||
            key == VK_LWIN || key == VK_RWIN) {
            return;
        }

        HotkeyBinding candidate;
        candidate.virtualKey = key;
        if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) candidate.modifiers |= HotkeyControl;
        if ((GetKeyState(VK_MENU) & 0x8000) != 0) candidate.modifiers |= HotkeyAlt;
        if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) candidate.modifiers |= HotkeyShift;
        if ((GetKeyState(VK_LWIN) & 0x8000) != 0 || (GetKeyState(VK_RWIN) & 0x8000) != 0) candidate.modifiers |= HotkeyWin;

        if (!IsHotkeyValid(candidate)) {
            ShowStatus(T(TextId::ShortcutInvalid), true);
            return;
        }
        for (int index = 0; index < static_cast<int>(settings_.presets.size()); ++index) {
            if (index != hotkeyCapturePreset_ && settings_.presets[index].hotkey == candidate) {
                ShowStatus(T(TextId::ShortcutDuplicate), true);
                return;
            }
        }

        const HotkeyBinding previous = settings_.presets[hotkeyCapturePreset_].hotkey;
        const int hotkeyId = static_cast<int>(kPresetHotkeyBase + hotkeyCapturePreset_);
        UnregisterHotKey(window_, hotkeyId);
        hotkeyRegistered_[hotkeyCapturePreset_] = false;
        if (!RegisterHotKey(window_, hotkeyId, candidate.modifiers | MOD_NOREPEAT, candidate.virtualKey)) {
            if (IsHotkeyValid(previous)) {
                hotkeyRegistered_[hotkeyCapturePreset_] = RegisterHotKey(
                    window_, hotkeyId, previous.modifiers | MOD_NOREPEAT, previous.virtualKey) != FALSE;
            }
            ShowStatus(T(TextId::ShortcutDuplicate), true);
            return;
        }
        settings_.presets[hotkeyCapturePreset_].hotkey = candidate;
        hotkeyRegistered_[hotkeyCapturePreset_] = true;
        SaveSettings();
        EndHotkeyCapture();
        ShowStatus(T(TextId::ShortcutUpdated));
    }

    void ClearCapturedHotkey() {
        if (hotkeyCapturePreset_ < 0 || hotkeyCapturePreset_ >= static_cast<int>(settings_.presets.size())) {
            return;
        }
        UnregisterHotKey(window_, static_cast<int>(kPresetHotkeyBase + hotkeyCapturePreset_));
        hotkeyRegistered_[hotkeyCapturePreset_] = false;
        settings_.presets[hotkeyCapturePreset_].hotkey = {};
        SaveSettings();
        EndHotkeyCapture();
        ShowStatus(T(TextId::ShortcutCleared));
    }

    void BeginSavePreset() {
        if (settings_.presets.size() >= kMaximumPresets || namingPreset_) {
            return;
        }
        namingPreset_ = true;
        if (!editFont_) {
            editFont_ = CreateFontW(
                -MulDiv(15, static_cast<int>(dpi_), 96), 0, 0, 0, FW_NORMAL,
                FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS,
                L"Microsoft YaHei UI");
        }
        presetEdit_ = CreateWindowExW(
            0,
            L"EDIT",
            (std::wstring(T(TextId::DefaultPresetPrefix)) + std::to_wstring(settings_.presets.size() + 1)).c_str(),
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            0, 0, 100, 24,
            window_,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(kEditControl)),
            instance_,
            nullptr);
        SendMessageW(presetEdit_, WM_SETFONT, reinterpret_cast<WPARAM>(editFont_), TRUE);
        SendMessageW(presetEdit_, EM_SETSEL, 0, -1);
        SetFocus(presetEdit_);
        InvalidateRect(window_, nullptr, FALSE);
    }

    void CommitSavePreset() {
        if (!presetEdit_) {
            return;
        }
        const int length = GetWindowTextLengthW(presetEdit_);
        std::wstring name(static_cast<std::size_t>(std::max(length, 0)) + 1, L'\0');
        GetWindowTextW(presetEdit_, name.data(), static_cast<int>(name.size()));
        name.resize(std::wcslen(name.c_str()));
        if (name.empty()) {
            ShowStatus(T(TextId::EnterPresetName), true);
            SetFocus(presetEdit_);
            return;
        }
        Preset preset;
        preset.name = name.substr(0, 40);
        preset.tuning = settings_.current;
        preset.hotkey = NextDefaultHotkey(settings_.presets);
        settings_.presets.push_back(std::move(preset));
        presetScroll_ = std::max(0, static_cast<int>(settings_.presets.size()) - presetVisibleCount_);
        const std::wstring savedName = settings_.presets.back().name;
        RegisterPresetHotkeys(false);
        const std::size_t savedIndex = settings_.presets.size() - 1;
        const bool shortcutReady = !settings_.presets[savedIndex].hotkey.IsAssigned() || hotkeyRegistered_[savedIndex];
        SaveSettings();
        EndSavePreset();
        if (shortcutReady) {
            ShowStatus(std::wstring(T(TextId::SavedPrefix)) + Truncate(savedName, 24) + T(TextId::SavedSuffix));
        } else {
            ShowStatus(T(TextId::SavedHotkeyConflict), true);
        }
    }

    void EndSavePreset() {
        namingPreset_ = false;
        if (presetEdit_) {
            DestroyWindow(presetEdit_);
            presetEdit_ = nullptr;
        }
        SetFocus(window_);
        InvalidateRect(window_, nullptr, FALSE);
    }

    void ResetSoftwareTuning() {
        const Preset* defaultPreset = FindDefaultPreset();
        if (defaultPreset) {
            const int previousBacklight = settings_.current.backlight;
            settings_.current = defaultPreset->tuning;
            if (!defaultPreset->applyBacklight) {
                settings_.current.backlight = previousBacklight;
            }
        } else {
            settings_.current = {};
        }
        const bool success = monitorService_.ApplyGamma(
            settings_.current,
            settings_.targetAllMonitors,
            settings_.selectedMonitor);
        if (defaultPreset && defaultPreset->applyBacklight &&
            monitorService_.HasBacklightSupport(settings_.targetAllMonitors, settings_.selectedMonitor)) {
            KillTimer(window_, kHardwareTimer);
            SetTimer(window_, kHardwareTimer, 1, nullptr);
        }
        SaveSettings();
        ShowStatus(success ? T(TextId::ResetSuccess) : T(TextId::ResetFailed), !success);
        InvalidateRect(window_, nullptr, FALSE);
    }

    void ToggleStartup() {
        const bool target = !settings_.startWithWindows;
        if (settingsStore_.SetStartWithWindows(target)) {
            settings_.startWithWindows = target;
            ShowStatus(target ? T(TextId::StartupEnabled) : T(TextId::StartupDisabled));
        } else {
            ShowStatus(T(TextId::StartupFailed), true);
        }
        SaveSettings();
        InvalidateRect(window_, nullptr, FALSE);
    }

    void ToggleLanguage() {
        const UiLanguage next = settings_.language == UiLanguage::Chinese
            ? UiLanguage::English
            : UiLanguage::Chinese;

        for (auto& preset : settings_.presets) {
            switch (preset.builtIn) {
            case BuiltInPreset::ClearDay: preset.name = Translate(next, TextId::ClearDay); break;
            case BuiltInPreset::SoftNight: preset.name = Translate(next, TextId::SoftNight); break;
            case BuiltInPreset::CinemaBoost: preset.name = Translate(next, TextId::CinemaBoost); break;
            default: break;
            }
        }
        settings_.language = next;
        SaveSettings();
        UpdateTrayTooltip();
        ShowStatus(T(next == UiLanguage::Chinese ? TextId::LanguageChangedChinese : TextId::LanguageChangedEnglish));
        InvalidateRect(window_, nullptr, FALSE);
    }

    void SaveSettings() {
        settingsStore_.Save(settings_);
    }

    void ShowStatus(const std::wstring& message, bool error = false) {
        statusMessage_ = message;
        statusIsError_ = error;
        KillTimer(window_, kToastTimer);
        SetTimer(window_, kToastTimer, 2800, nullptr);
        InvalidateRect(window_, nullptr, FALSE);
    }

    void ClampMonitorSelection() {
        const auto count = static_cast<int>(monitorService_.Monitors().size());
        if (count == 0) {
            settings_.selectedMonitor = 0;
        } else {
            settings_.selectedMonitor = std::clamp(settings_.selectedMonitor, 0, count - 1);
        }
    }

    void UnregisterPresetHotkeys() {
        for (UINT index = 0; index < kMaximumPresets; ++index) {
            UnregisterHotKey(window_, static_cast<int>(kPresetHotkeyBase + index));
        }
        hotkeyRegistered_.fill(false);
    }

    bool RegisterPresetHotkeys(bool notifyConflict = true) {
        UnregisterPresetHotkeys();
        bool success = true;
        const std::size_t count = std::min(settings_.presets.size(), kMaximumPresets);
        for (std::size_t index = 0; index < count; ++index) {
            const HotkeyBinding& hotkey = settings_.presets[index].hotkey;
            if (!hotkey.IsAssigned()) {
                continue;
            }
            if (!IsHotkeyValid(hotkey) || !RegisterHotKey(
                    window_,
                    static_cast<int>(kPresetHotkeyBase + index),
                    hotkey.modifiers | MOD_NOREPEAT,
                    hotkey.virtualKey)) {
                success = false;
            } else {
                hotkeyRegistered_[index] = true;
            }
        }
        if (!success && notifyConflict) {
            ShowStatus(T(TextId::HotkeyConflict), true);
        }
        return success;
    }

    void HandleHotkey(UINT id) {
        const int index = static_cast<int>(id - kPresetHotkeyBase);
        if (index >= 0 && index < static_cast<int>(settings_.presets.size())) {
            ApplyPreset(index);
        }
    }

    void AddTrayIcon() {
        if (trayAdded_) {
            return;
        }
        trayData_ = {};
        trayData_.cbSize = sizeof(trayData_);
        trayData_.hWnd = window_;
        trayData_.uID = 1;
        trayData_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
        trayData_.uCallbackMessage = kTrayMessage;
        trayData_.hIcon = trayIcon_;
        wcscpy_s(trayData_.szTip, T(TextId::TrayTip));
        trayAdded_ = Shell_NotifyIconW(NIM_ADD, &trayData_) != FALSE;
        if (trayAdded_) {
            trayData_.uVersion = NOTIFYICON_VERSION_4;
            Shell_NotifyIconW(NIM_SETVERSION, &trayData_);
        }
    }

    void UpdateTrayTooltip() {
        if (!trayAdded_) {
            return;
        }
        trayData_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
        wcscpy_s(trayData_.szTip, T(TextId::TrayTip));
        Shell_NotifyIconW(NIM_MODIFY, &trayData_);
    }

    void RemoveTrayIcon() {
        if (trayAdded_) {
            Shell_NotifyIconW(NIM_DELETE, &trayData_);
            trayAdded_ = false;
        }
    }

    void HideToTray() {
        ShowWindow(window_, SW_HIDE);
        if (!settings_.firstTrayHintShown && trayAdded_) {
            settings_.firstTrayHintShown = true;
            SaveSettings();
            trayData_.uFlags = NIF_INFO;
            wcscpy_s(trayData_.szInfoTitle, T(TextId::TrayInfoTitle));
            wcscpy_s(trayData_.szInfo, T(TextId::TrayInfoBody));
            trayData_.dwInfoFlags = NIIF_INFO;
            Shell_NotifyIconW(NIM_MODIFY, &trayData_);
            trayData_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
        }
    }

    void ShowMainWindow() {
        ShowWindow(window_, SW_SHOW);
        if (IsIconic(window_)) {
            ShowWindow(window_, SW_RESTORE);
        }
        SetForegroundWindow(window_);
        InvalidateRect(window_, nullptr, FALSE);
    }

    void ShowTrayMenu() {
        HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING, kCommandOpen, T(TextId::TrayOpen));
        AppendMenuW(menu, MF_STRING, kCommandReset, T(TextId::TrayReset));
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, kCommandExit, T(TextId::Exit));
        POINT point{};
        GetCursorPos(&point);
        SetForegroundWindow(window_);
        TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | TPM_LEFTALIGN, point.x, point.y, 0, window_, nullptr);
        DestroyMenu(menu);
    }

    void ExitApplication() {
        exiting_ = true;
        SaveSettings();
        RemoveTrayIcon();
        DestroyWindow(window_);
    }

    void HandleCommand(UINT command) {
        switch (command) {
        case kCommandOpen: ShowMainWindow(); break;
        case kCommandReset: ResetSoftwareTuning(); break;
        case kCommandExit: ExitApplication(); break;
        default: break;
        }
    }

    void HandleTrayMessage(LPARAM eventCode) {
        switch (LOWORD(eventCode)) {
        case WM_LBUTTONDBLCLK:
        case NIN_SELECT:
        case NIN_KEYSELECT:
            ShowMainWindow();
            break;
        case WM_CONTEXTMENU:
        case WM_RBUTTONUP:
            ShowTrayMenu();
            break;
        default:
            break;
        }
    }

    void ScheduleMonitorRefresh() {
        KillTimer(window_, kRefreshTimer);
        SetTimer(window_, kRefreshTimer, 1200, nullptr);
    }

    void StartMonitorRefresh() {
        if (monitorRefreshInFlight_) {
            return;
        }
        monitorRefreshInFlight_ = true;
        const HWND destination = window_;
        std::thread([destination] {
            auto refreshed = std::make_unique<MonitorService>();
            refreshed->Refresh(true);
            MonitorService* result = refreshed.release();
            if (!PostMessageW(destination, kMonitorReadyMessage, 0, reinterpret_cast<LPARAM>(result))) {
                delete result;
            }
        }).detach();
    }

    void CompleteMonitorRefresh(MonitorService* refreshed) {
        std::unique_ptr<MonitorService> result(refreshed);
        if (!result) {
            monitorRefreshInFlight_ = false;
            return;
        }
        monitorService_ = std::move(*result);
        monitorRefreshInFlight_ = false;
        ClampMonitorSelection();
        monitorService_.ApplyGamma(settings_.current, settings_.targetAllMonitors, settings_.selectedMonitor);
        InvalidateRect(window_, nullptr, FALSE);
    }

    LRESULT WindowProc(UINT message, WPARAM wParam, LPARAM lParam) {
        switch (message) {
        case WM_PAINT: {
            PAINTSTRUCT paint{};
            BeginPaint(window_, &paint);
            Render();
            EndPaint(window_, &paint);
            return 0;
        }
        case WM_SIZE:
            if (renderTarget_) {
                renderTarget_->Resize(D2D1::SizeU(LOWORD(lParam), HIWORD(lParam)));
            }
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        case WM_DPICHANGED: {
            dpi_ = HIWORD(wParam);
            const auto* suggested = reinterpret_cast<RECT*>(lParam);
            SetWindowPos(window_, nullptr, suggested->left, suggested->top,
                suggested->right - suggested->left, suggested->bottom - suggested->top,
                SWP_NOACTIVATE | SWP_NOZORDER);
            if (renderTarget_) {
                renderTarget_->SetDpi(static_cast<float>(dpi_), static_cast<float>(dpi_));
            }
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        }
        case WM_GETMINMAXINFO: {
            auto* minMax = reinterpret_cast<MINMAXINFO*>(lParam);
            minMax->ptMinTrackSize.x = static_cast<LONG>(1040 * Scale());
            minMax->ptMinTrackSize.y = static_cast<LONG>(700 * Scale());
            return 0;
        }
        case WM_LBUTTONDOWN:
            HandleMouseDown(GET_X_LPARAM(lParam) / Scale(), GET_Y_LPARAM(lParam) / Scale());
            return 0;
        case WM_MOUSEMOVE:
            if (draggingSlider_ >= 0) {
                UpdateSlider(draggingSlider_, GET_X_LPARAM(lParam) / Scale(), false);
            }
            return 0;
        case WM_LBUTTONUP:
            if (draggingSlider_ >= 0) {
                UpdateSlider(draggingSlider_, GET_X_LPARAM(lParam) / Scale(), true);
                draggingSlider_ = -1;
                ReleaseCapture();
            }
            return 0;
        case WM_MOUSEWHEEL: {
            if (namingPreset_ || hotkeyCapturePreset_ >= 0) {
                return 0;
            }
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(window_, &point);
            const float x = point.x / Scale();
            const float y = point.y / Scale();
            const auto target = HitTest(x, y);
            if (target && target->kind == HitKind::Slider) {
                const int direction = GET_WHEEL_DELTA_WPARAM(wParam) > 0 ? 1 : -1;
                NudgeSlider(target->index, direction);
            } else if (Contains(presetListRect_, x, y)) {
                const int direction = GET_WHEEL_DELTA_WPARAM(wParam) > 0 ? -1 : 1;
                const int maxScroll = std::max(0, static_cast<int>(settings_.presets.size()) - presetVisibleCount_);
                presetScroll_ = std::clamp(presetScroll_ + direction, 0, maxScroll);
                InvalidateRect(window_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if (hotkeyCapturePreset_ >= 0) {
                if (wParam == VK_ESCAPE) {
                    EndHotkeyCapture();
                } else if (wParam == VK_BACK) {
                    ClearCapturedHotkey();
                } else {
                    CaptureHotkey(static_cast<UINT>(wParam));
                }
                return 0;
            }
            if (namingPreset_ && wParam == VK_ESCAPE) {
                EndSavePreset();
                return 0;
            }
            if (namingPreset_ && wParam == VK_RETURN) {
                CommitSavePreset();
                return 0;
            }
            break;
        case WM_COMMAND:
            HandleCommand(LOWORD(wParam));
            return 0;
        case WM_HOTKEY:
            if (hotkeyCapturePreset_ >= 0) {
                const int pressedPreset = static_cast<int>(wParam - kPresetHotkeyBase);
                if (pressedPreset == hotkeyCapturePreset_) {
                    EndHotkeyCapture();
                    ShowStatus(T(TextId::ShortcutUpdated));
                } else {
                    ShowStatus(T(TextId::ShortcutDuplicate), true);
                }
                return 0;
            }
            if (namingPreset_) {
                return 0;
            }
            HandleHotkey(static_cast<UINT>(wParam));
            return 0;
        case WM_TIMER:
            HandleTimer(wParam);
            return 0;
        case WM_DISPLAYCHANGE:
        case WM_DEVICECHANGE:
            ScheduleMonitorRefresh();
            return 0;
        case WM_POWERBROADCAST:
            if (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND) {
                ScheduleMonitorRefresh();
            }
            return TRUE;
        case WM_CLOSE:
            if (exiting_) {
                DestroyWindow(window_);
            } else {
                HideToTray();
            }
            return 0;
        case WM_DESTROY:
            UnregisterPresetHotkeys();
            PostQuitMessage(0);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_CTLCOLOREDIT: {
            HDC dc = reinterpret_cast<HDC>(wParam);
            SetTextColor(dc, RGB(241, 245, 249));
            SetBkColor(dc, RGB(23, 30, 43));
            if (!editBrush_) {
                editBrush_ = CreateSolidBrush(RGB(23, 30, 43));
            }
            return reinterpret_cast<LRESULT>(editBrush_);
        }
        case kTrayMessage:
            HandleTrayMessage(lParam);
            return 0;
        case kMonitorReadyMessage:
            CompleteMonitorRefresh(reinterpret_cast<MonitorService*>(lParam));
            return 0;
        default:
            break;
        }
        return DefWindowProcW(window_, message, wParam, lParam);
    }

    void NudgeSlider(int index, int direction) {
        if (index < 0 || index >= 5) {
            return;
        }
        int* value = nullptr;
        int minimum = 0;
        int maximum = 100;
        int step = 2;
        switch (index) {
        case 0: value = &settings_.current.brightness; break;
        case 1:
            value = &settings_.current.contrast;
            minimum = 650;
            maximum = 1700;
            step = 10;
            break;
        case 2:
            value = &settings_.current.gamma;
            minimum = 60;
            maximum = 300;
            step = 5;
            break;
        case 3: value = &settings_.current.warmth; break;
        case 4:
            if (!monitorService_.HasBacklightSupport(settings_.targetAllMonitors, settings_.selectedMonitor)) {
                return;
            }
            value = &settings_.current.backlight;
            break;
        default: return;
        }
        *value = std::clamp(*value + direction * step, minimum, maximum);
        if (index < 4) {
            monitorService_.ApplyGamma(settings_.current, settings_.targetAllMonitors, settings_.selectedMonitor);
        } else {
            KillTimer(window_, kHardwareTimer);
            SetTimer(window_, kHardwareTimer, 120, nullptr);
        }
        SaveSettings();
        InvalidateRect(window_, nullptr, FALSE);
    }

    void HandleTimer(WPARAM timerId) {
        switch (timerId) {
        case kHardwareTimer: {
            KillTimer(window_, kHardwareTimer);
            const bool success = monitorService_.ApplyBacklight(
                settings_.current.backlight,
                settings_.targetAllMonitors,
                settings_.selectedMonitor);
            if (!success) {
                ShowStatus(T(TextId::BacklightFailed), true);
            }
            SaveSettings();
            break;
        }
        case kToastTimer:
            KillTimer(window_, kToastTimer);
            statusMessage_.clear();
            InvalidateRect(window_, nullptr, FALSE);
            break;
        case kRefreshTimer:
            KillTimer(window_, kRefreshTimer);
            StartMonitorRefresh();
            break;
        default:
            break;
        }
    }

    static LRESULT CALLBACK StaticWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        ChromaLiteApp* app = reinterpret_cast<ChromaLiteApp*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            const auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
            app = static_cast<ChromaLiteApp*>(create->lpCreateParams);
            app->window_ = window;
            app->dpi_ = GetDpiForWindow(window);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
        }
        return app ? app->WindowProc(message, wParam, lParam) : DefWindowProcW(window, message, wParam, lParam);
    }

    HINSTANCE instance_ = nullptr;
    HWND window_ = nullptr;
    HWND presetEdit_ = nullptr;
    UINT dpi_ = 96;
    bool exiting_ = false;
    bool namingPreset_ = false;
    bool trayAdded_ = false;
    bool monitorRefreshInFlight_ = false;
    int draggingSlider_ = -1;
    int presetScroll_ = 0;
    int hotkeyCapturePreset_ = -1;

    SettingsStore settingsStore_;
    AppSettings settings_;
    MonitorService monitorService_;

    std::array<std::pair<float, float>, 5> sliderTracks_{};
    std::array<bool, kMaximumPresets> hotkeyRegistered_{};
    D2D1_RECT_F presetListRect_{};
    int presetVisibleCount_ = 1;
    std::vector<HitTarget> hits_;
    std::wstring statusMessage_;
    bool statusIsError_ = false;

    HICON trayIcon_ = nullptr;
    NOTIFYICONDATAW trayData_{};
    HBRUSH editBrush_ = nullptr;
    HFONT editFont_ = nullptr;

    ComPtr<ID2D1Factory> factory_;
    ComPtr<ID2D1HwndRenderTarget> renderTarget_;
    ComPtr<ID2D1SolidColorBrush> solidBrush_;
    ComPtr<ID2D1LinearGradientBrush> accentBrush_;
    ComPtr<IDWriteFactory> writeFactory_;
    ComPtr<IDWriteTextFormat> titleFormat_;
    ComPtr<IDWriteTextFormat> headingFormat_;
    ComPtr<IDWriteTextFormat> bodyFormat_;
    ComPtr<IDWriteTextFormat> smallFormat_;
    ComPtr<IDWriteTextFormat> metricFormat_;
};

} // namespace chromalite

int APIENTRY wWinMain(HINSTANCE instance, HINSTANCE, PWSTR commandLine, int showCommand) {
    const HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\ChromaLite.SingleInstance");
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND existing = FindWindowW(L"ChromaLite.MainWindow", nullptr)) {
            ShowWindow(existing, SW_SHOW);
            SetForegroundWindow(existing);
        }
        if (mutex) {
            CloseHandle(mutex);
        }
        return 0;
    }

    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool startInTray = commandLine && std::wstring(commandLine).find(L"--tray") != std::wstring::npos;
    chromalite::ChromaLiteApp application(instance);
    const int result = application.Run(showCommand, startInTray);
    if (SUCCEEDED(comResult)) {
        CoUninitialize();
    }
    ReleaseMutex(mutex);
    CloseHandle(mutex);
    return result;
}
