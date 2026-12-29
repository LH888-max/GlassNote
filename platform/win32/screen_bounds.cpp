#include "win32/screen_bounds.h"

#include "domain/note_types.h"

#include <windows.h>
#include <ShellScalingApi.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <limits>
#include <string>

namespace gn::platform {

namespace {

using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, MONITOR_DPI_TYPE, UINT*, UINT*);

[[nodiscard]] std::string wideToUtf8(const wchar_t* wide) {
    if (wide == nullptr || wide[0] == L'\0') {
        return {};
    }
    const int wideLen = static_cast<int>(std::wcslen(wide));
    const int needed = ::WideCharToMultiByte(CP_UTF8, 0, wide, wideLen, nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string out(static_cast<size_t>(needed), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, wide, wideLen, out.data(), needed, nullptr, nullptr);
    return out;
}

[[nodiscard]] float queryMonitorDpiScale(HMONITOR hmon) noexcept {
    static const GetDpiForMonitorFn fn = []() noexcept -> GetDpiForMonitorFn {
        HMODULE shcore = ::LoadLibraryW(L"Shcore.dll");
        if (shcore == nullptr) {
            return nullptr;
        }
        return reinterpret_cast<GetDpiForMonitorFn>(
            ::GetProcAddress(shcore, "GetDpiForMonitor"));
    }();

    if (fn != nullptr && hmon != nullptr) {
        UINT dpiX = 96;
        UINT dpiY = 96;
        if (SUCCEEDED(fn(hmon, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)) && dpiX >= 48 && dpiX <= 960) {
            return ScreenBounds::sanitizeDpiScale(static_cast<float>(dpiX) / 96.0f);
        }
    }
    const UINT sysDpi = ::GetDpiForSystem();
    if (sysDpi >= 48 && sysDpi <= 960) {
        return ScreenBounds::sanitizeDpiScale(static_cast<float>(sysDpi) / 96.0f);
    }
    return 1.0f;
}

[[nodiscard]] domain::RectI fromWinRect(const RECT& rc) noexcept {
    const int64_t w = static_cast<int64_t>(rc.right) - static_cast<int64_t>(rc.left);
    const int64_t h = static_cast<int64_t>(rc.bottom) - static_cast<int64_t>(rc.top);
    return {
        static_cast<int32_t>(rc.left),
        static_cast<int32_t>(rc.top),
        static_cast<int32_t>(std::clamp<int64_t>(w, 0, std::numeric_limits<int32_t>::max())),
        static_cast<int32_t>(std::clamp<int64_t>(h, 0, std::numeric_limits<int32_t>::max())),
    };
}

BOOL CALLBACK enumMonitorProc(HMONITOR hmon, HDC, LPRECT, LPARAM lparam) {
    auto* layout = reinterpret_cast<domain::DisplayLayout*>(lparam);
    if (layout == nullptr) {
        return FALSE;
    }

    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!::GetMonitorInfoW(hmon, &info)) {
        return TRUE;
    }

    domain::MonitorInfo mon{};
    mon.id = wideToUtf8(info.szDevice);
    if (mon.id.empty()) {
        mon.id = "monitor-" + std::to_string(layout->monitors.size() + 1);
    }
    mon.monitorArea = fromWinRect(info.rcMonitor);
    mon.workArea = fromWinRect(info.rcWork);
    mon.dpiScale = queryMonitorDpiScale(hmon);
    mon.isPrimary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
    layout->monitors.push_back(std::move(mon));
    return TRUE;
}

[[nodiscard]] const domain::MonitorInfo* findMonitorForNoteOrigin(
    const domain::NoteModel& note,
    const domain::DisplayLayout& layout) noexcept {
    // First locate monitor by physical top-left anchor to avoid DIP-vs-pixel width distortion.
    if (const auto* byPoint = layout.findMonitorContainingPoint({note.bounds.x, note.bounds.y})) {
        return byPoint;
    }
    // Anchor is off-screen: find nearest monitor using primary/fallback scale estimate.
    const auto* primary = layout.primaryMonitor();
    const float estDpi = primary != nullptr ? ScreenBounds::sanitizeDpiScale(primary->dpiScale) : 1.0f;
    const domain::RectI estPhys{
        note.bounds.x,
        note.bounds.y,
        ScreenBounds::dipToPx(static_cast<float>(note.bounds.width), estDpi),
        ScreenBounds::dipToPx(static_cast<float>(note.bounds.height), estDpi),
    };
    return layout.findMonitorForRect(estPhys);
}

} // namespace

domain::DisplayLayout ScreenBounds::queryDisplayLayout() const {
    domain::DisplayLayout layout;
    ::EnumDisplayMonitors(nullptr, nullptr, enumMonitorProc, reinterpret_cast<LPARAM>(&layout));
    return layout;
}

float ScreenBounds::dpiScaleForPoint(domain::PointI pt) const noexcept {
    const POINT winPt{pt.x, pt.y};
    HMONITOR hmon = ::MonitorFromPoint(winPt, MONITOR_DEFAULTTONEAREST);
    return queryMonitorDpiScale(hmon);
}

float ScreenBounds::dpiScaleForRect(const domain::RectI& rect) const noexcept {
    const RECT winRc{
        rect.left(),
        rect.top(),
        static_cast<LONG>(std::clamp<int64_t>(
            rect.right64(),
            std::numeric_limits<int32_t>::min(),
            std::numeric_limits<int32_t>::max())),
        static_cast<LONG>(std::clamp<int64_t>(
            rect.bottom64(),
            std::numeric_limits<int32_t>::min(),
            std::numeric_limits<int32_t>::max())),
    };
    HMONITOR hmon = ::MonitorFromRect(&winRc, MONITOR_DEFAULTTONEAREST);
    return queryMonitorDpiScale(hmon);
}

float ScreenBounds::sanitizeDpiScale(float dpiScale) noexcept {
    if (!std::isfinite(dpiScale) || dpiScale <= 0.0f) {
        return 1.0f;
    }
    return std::clamp(dpiScale, 0.5f, 5.0f);
}

int32_t ScreenBounds::dipToPx(float dip, float dpiScale) noexcept {
    if (!std::isfinite(dip)) {
        return 0;
    }
    const double scaled = std::round(
        static_cast<double>(dip) * static_cast<double>(sanitizeDpiScale(dpiScale)));
    const double clamped = std::clamp<double>(
        scaled,
        static_cast<double>(std::numeric_limits<int32_t>::min()),
        static_cast<double>(std::numeric_limits<int32_t>::max()));
    return static_cast<int32_t>(clamped);
}

float ScreenBounds::pxToDip(int32_t px, float dpiScale) noexcept {
    return static_cast<float>(px) / sanitizeDpiScale(dpiScale);
}

domain::RectI ScreenBounds::clampPhysicalRectToLayout(
    domain::RectI physRect,
    domain::SizeI minSizeDip,
    domain::SizeI maxSizeDip,
    const domain::DisplayLayout& layout,
    int32_t minVisibleGrabDip) noexcept {
    const domain::MonitorInfo* target = layout.findMonitorForRect(physRect);
    const float dpi = target != nullptr ? sanitizeDpiScale(target->dpiScale) : 1.0f;

    const domain::SizeI minPx{
        std::max<int32_t>(1, dipToPx(static_cast<float>(minSizeDip.width), dpi)),
        std::max<int32_t>(1, dipToPx(static_cast<float>(minSizeDip.height), dpi)),
    };
    const domain::SizeI maxPx{
        std::max<int32_t>(minPx.width, dipToPx(static_cast<float>(maxSizeDip.width), dpi)),
        std::max<int32_t>(minPx.height, dipToPx(static_cast<float>(maxSizeDip.height), dpi)),
    };
    const int32_t grabPx = std::max<int32_t>(16, dipToPx(static_cast<float>(minVisibleGrabDip), dpi));

    return layout.clampWindowRect(physRect, minPx, maxPx, grabPx);
}

domain::RectI ScreenBounds::computeInitialPhysicalBounds(
    const domain::NoteModel& note,
    const domain::DisplayLayout& layout) noexcept {
    const domain::MonitorInfo* target = findMonitorForNoteOrigin(note, layout);
    const float dpi = target != nullptr ? sanitizeDpiScale(target->dpiScale) : 1.0f;

    domain::RectI desired{
        note.bounds.x,
        note.bounds.y,
        dipToPx(static_cast<float>(note.bounds.width), dpi),
        dipToPx(static_cast<float>(note.bounds.height), dpi),
    };
    // Re-evaluate if the physical rect overlaps a different monitor more strongly,
    // then clamp in physical pixels using that monitor's DPI-scaled limits.
    return clampPhysicalRectToLayout(
        desired,
        {domain::limits::kMinNoteWidthDip, domain::limits::kMinNoteHeightDip},
        {domain::limits::kMaxNoteWidthDip, domain::limits::kMaxNoteHeightDip},
        layout);
}

bool ScreenBounds::clampNoteBoundsToDisplay(
    domain::NoteModel& note,
    const domain::DisplayLayout& layout) noexcept {
    if (layout.empty()) {
        return false;
    }
    const domain::RectI clampedPhys = computeInitialPhysicalBounds(note, layout);
    const domain::MonitorInfo* finalMon = layout.findMonitorForRect(clampedPhys);
    const float finalDpi = finalMon != nullptr ? sanitizeDpiScale(finalMon->dpiScale) : 1.0f;
    const domain::SizeI dipSz = physicalSizeToDip({clampedPhys.width, clampedPhys.height}, finalDpi);

    const domain::RectI nextBounds{
        clampedPhys.x,
        clampedPhys.y,
        std::clamp(dipSz.width, domain::limits::kMinNoteWidthDip, domain::limits::kMaxNoteWidthDip),
        std::clamp(dipSz.height, domain::limits::kMinNoteHeightDip, domain::limits::kMaxNoteHeightDip),
    };
    if (nextBounds == note.bounds) {
        return false;
    }
    note.bounds = nextBounds;
    return true;
}

domain::SizeI ScreenBounds::physicalSizeToDip(domain::SizeI physSize, float dpiScale) noexcept {
    const float dpi = sanitizeDpiScale(dpiScale);
    return {
        std::max<int32_t>(1, static_cast<int32_t>(std::lround(pxToDip(physSize.width, dpi)))),
        std::max<int32_t>(1, static_cast<int32_t>(std::lround(pxToDip(physSize.height, dpi)))),
    };
}

} // namespace gn::platform
