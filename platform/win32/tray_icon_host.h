#pragma once

#include "domain/geometry.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace gn::platform {

struct TrayIconCallbacks {
    std::function<void()> onLeftClick;
    std::function<void()> onDoubleClick;
    std::function<void(domain::PointI screenPx)> onRightClick;
    // Fired on WM_QUERYENDSESSION (flush synchronously, do NOT quit).
    std::function<void()> onSessionEnding;
    // Fired on confirmed WM_ENDSESSION (flush and exit).
    std::function<void()> onSessionEnded;
    std::function<void()> onSystemPrefsChanged;
    std::function<void()> onDisplayChanged;
};

// Pure C++20 system tray icon + top-level session shutdown listener (zero Win32 TrackPopupMenu).
class TrayIconHost final {
public:
    struct Impl;

    TrayIconHost();
    ~TrayIconHost();

    TrayIconHost(const TrayIconHost&) = delete;
    TrayIconHost& operator=(const TrayIconHost&) = delete;

    [[nodiscard]] bool create(
        std::string_view tooltipUtf8,
        TrayIconCallbacks callbacks,
        std::string& error);

    void destroy() noexcept;
    [[nodiscard]] bool isCreated() const noexcept;

    void setTooltip(std::string_view tooltipUtf8);

private:
    std::unique_ptr<Impl> impl_;
};

} // namespace gn::platform
