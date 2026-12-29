#include "domain/geometry.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace gn::domain {

int64_t RectI::intersectionArea(const RectI& other) const noexcept {
    if (!isValid() || !other.isValid()) {
        return 0;
    }
    const int64_t l = std::max<int64_t>(left(), other.left());
    const int64_t t = std::max<int64_t>(top(), other.top());
    const int64_t r = std::min<int64_t>(right64(), other.right64());
    const int64_t b = std::min<int64_t>(bottom64(), other.bottom64());
    if (r <= l || b <= t) {
        return 0;
    }
    return (r - l) * (b - t);
}

bool RectI::intersects(const RectI& other) const noexcept {
    return intersectionArea(other) > 0;
}

const MonitorInfo* DisplayLayout::primaryMonitor() const noexcept {
    for (const auto& mon : monitors) {
        if (mon.isPrimary && mon.workArea.isValid()) {
            return &mon;
        }
    }
    for (const auto& mon : monitors) {
        if (mon.workArea.isValid()) {
            return &mon;
        }
    }
    return nullptr;
}

const MonitorInfo* DisplayLayout::findMonitorContainingPoint(PointI pt) const noexcept {
    for (const auto& mon : monitors) {
        if (mon.workArea.contains(pt)) {
            return &mon;
        }
    }
    for (const auto& mon : monitors) {
        if (mon.monitorArea.contains(pt)) {
            return &mon;
        }
    }
    return nullptr;
}

const MonitorInfo* DisplayLayout::findMonitorForRect(const RectI& rect) const noexcept {
    const MonitorInfo* best = nullptr;
    int64_t bestArea = 0;

    for (const auto& mon : monitors) {
        if (!mon.workArea.isValid()) {
            continue;
        }
        const int64_t area = rect.intersectionArea(mon.workArea);
        if (area > bestArea) {
            bestArea = area;
            best = &mon;
        }
    }
    if (best != nullptr) {
        return best;
    }

    // Rect is completely off-screen (e.g., monitor disconnected): pick nearest valid monitor.
    // Use double-precision distance squared to avoid int64 overflow on extreme JSON coordinates.
    const int64_t rcx = rect.centerX64();
    const int64_t rcy = rect.centerY64();
    double bestDistSq = std::numeric_limits<double>::infinity();
    for (const auto& mon : monitors) {
        if (!mon.workArea.isValid()) {
            continue;
        }
        const int64_t clampedX = std::clamp<int64_t>(rcx, mon.workArea.left(), mon.workArea.right64());
        const int64_t clampedY = std::clamp<int64_t>(rcy, mon.workArea.top(), mon.workArea.bottom64());
        const double dx = static_cast<double>(rcx) - static_cast<double>(clampedX);
        const double dy = static_cast<double>(rcy) - static_cast<double>(clampedY);
        const double distSq = dx * dx + dy * dy;
        if (distSq < bestDistSq) {
            bestDistSq = distSq;
            best = &mon;
        }
    }
    return best != nullptr ? best : primaryMonitor();
}

RectI DisplayLayout::clampWindowRect(
    RectI rect,
    SizeI minSize,
    SizeI maxSize,
    int32_t minVisibleGrabDip) const noexcept {
    const int32_t safeMinW = std::max<int32_t>(1, minSize.width);
    const int32_t safeMinH = std::max<int32_t>(1, minSize.height);
    const int32_t safeMaxW = std::max<int32_t>(safeMinW, maxSize.width);
    const int32_t safeMaxH = std::max<int32_t>(safeMinH, maxSize.height);

    rect.width = std::clamp(rect.width, safeMinW, safeMaxW);
    rect.height = std::clamp(rect.height, safeMinH, safeMaxH);

    const MonitorInfo* target = findMonitorForRect(rect);
    if (target == nullptr) {
        return rect;
    }

    const RectI& wa = target->workArea;
    if (rect.width > wa.width) {
        rect.width = wa.width;
    }
    if (rect.height > wa.height) {
        rect.height = wa.height;
    }

    const bool hadOverlap = rect.intersectionArea(wa) > 0;
    const int32_t maxGrabW = std::max<int32_t>(1, std::min(rect.width, wa.width));
    const int32_t maxGrabH = std::max<int32_t>(1, std::min(rect.height, wa.height));
    const int32_t grab = std::clamp(minVisibleGrabDip, std::min<int32_t>(16, maxGrabW), maxGrabW);
    const int32_t grabH = std::clamp(minVisibleGrabDip, std::min<int32_t>(16, maxGrabH), maxGrabH);

    if (!hadOverlap) {
        // Completely off-screen (e.g., monitor unplugged): place fully inside target work area.
        const int64_t waLeft = wa.left();
        const int64_t waTop = wa.top();
        const int64_t maxX = std::max<int64_t>(waLeft, wa.right64() - rect.width);
        const int64_t maxY = std::max<int64_t>(waTop, wa.bottom64() - rect.height);
        rect.x = static_cast<int32_t>(std::clamp<int64_t>(rect.x, waLeft, maxX));
        rect.y = static_cast<int32_t>(std::clamp<int64_t>(rect.y, waTop, maxY));
        return rect;
    }

    // Ensure the top drag strip is never lost above the screen or below the bottom edge,
    // and enough horizontal grip remains reachable.
    const int64_t minX = static_cast<int64_t>(wa.left()) - rect.width + grab;
    const int64_t maxX = wa.right64() - grab;
    const int64_t minY = wa.top();
    const int64_t maxY = std::max<int64_t>(minY, wa.bottom64() - grabH);

    rect.x = static_cast<int32_t>(std::clamp<int64_t>(rect.x, minX, std::max(minX, maxX)));
    rect.y = static_cast<int32_t>(std::clamp<int64_t>(rect.y, minY, maxY));
    return rect;
}

float sanitizeDpiScale(float dpiScale) noexcept {
    if (!std::isfinite(dpiScale) || dpiScale <= 0.0f) {
        return 1.0f;
    }
    return std::clamp(dpiScale, 0.5f, 5.0f);
}

int32_t dipToPx(float dip, float dpiScale) noexcept {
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

float pxToDip(int32_t px, float dpiScale) noexcept {
    return static_cast<float>(px) / sanitizeDpiScale(dpiScale);
}

SizeI physicalSizeToDip(SizeI physSize, float dpiScale) noexcept {
    const float dpi = sanitizeDpiScale(dpiScale);
    return {
        std::max<int32_t>(1, static_cast<int32_t>(std::lround(pxToDip(physSize.width, dpi)))),
        std::max<int32_t>(1, static_cast<int32_t>(std::lround(pxToDip(physSize.height, dpi)))),
    };
}

RectI DisplayLayout::computePhysicalNoteRect(
    RectI noteBounds,
    SizeI minSizeDip,
    SizeI maxSizeDip,
    int32_t minVisibleGrabDip) const noexcept {
    const MonitorInfo* target = findMonitorContainingPoint({noteBounds.x, noteBounds.y});
    if (target == nullptr) {
        const MonitorInfo* primary = primaryMonitor();
        const float estDpi = primary != nullptr ? sanitizeDpiScale(primary->dpiScale) : 1.0f;
        const RectI estPhys{
            noteBounds.x,
            noteBounds.y,
            dipToPx(static_cast<float>(noteBounds.width), estDpi),
            dipToPx(static_cast<float>(noteBounds.height), estDpi),
        };
        target = findMonitorForRect(estPhys);
    }
    const float dpi = target != nullptr ? sanitizeDpiScale(target->dpiScale) : 1.0f;

    RectI desiredPhys{
        noteBounds.x,
        noteBounds.y,
        dipToPx(static_cast<float>(noteBounds.width), dpi),
        dipToPx(static_cast<float>(noteBounds.height), dpi),
    };

    const MonitorInfo* physTarget = findMonitorForRect(desiredPhys);
    const float clampDpi = physTarget != nullptr ? sanitizeDpiScale(physTarget->dpiScale) : dpi;
    if (physTarget != nullptr && physTarget != target) {
        desiredPhys.width = dipToPx(static_cast<float>(noteBounds.width), clampDpi);
        desiredPhys.height = dipToPx(static_cast<float>(noteBounds.height), clampDpi);
    }
    const SizeI minPx{
        std::max<int32_t>(1, dipToPx(static_cast<float>(minSizeDip.width), clampDpi)),
        std::max<int32_t>(1, dipToPx(static_cast<float>(minSizeDip.height), clampDpi)),
    };
    const SizeI maxPx{
        std::max<int32_t>(minPx.width, dipToPx(static_cast<float>(maxSizeDip.width), clampDpi)),
        std::max<int32_t>(minPx.height, dipToPx(static_cast<float>(maxSizeDip.height), clampDpi)),
    };
    const int32_t grabPx = std::max<int32_t>(16, dipToPx(static_cast<float>(minVisibleGrabDip), clampDpi));
    return clampWindowRect(desiredPhys, minPx, maxPx, grabPx);
}

RectI DisplayLayout::clampNoteBounds(
    RectI noteBounds,
    SizeI minSizeDip,
    SizeI maxSizeDip,
    int32_t minVisibleGrabDip) const noexcept {
    if (empty()) {
        return {
            noteBounds.x,
            noteBounds.y,
            std::clamp(noteBounds.width, std::max<int32_t>(1, minSizeDip.width), std::max(minSizeDip.width, maxSizeDip.width)),
            std::clamp(noteBounds.height, std::max<int32_t>(1, minSizeDip.height), std::max(minSizeDip.height, maxSizeDip.height)),
        };
    }
    const RectI clampedPhys = computePhysicalNoteRect(noteBounds, minSizeDip, maxSizeDip, minVisibleGrabDip);
    const MonitorInfo* finalMon = findMonitorForRect(clampedPhys);
    const float finalDpi = finalMon != nullptr ? sanitizeDpiScale(finalMon->dpiScale) : 1.0f;
    const SizeI dipSz = physicalSizeToDip({clampedPhys.width, clampedPhys.height}, finalDpi);
    return {
        clampedPhys.x,
        clampedPhys.y,
        std::clamp(dipSz.width, std::max<int32_t>(1, minSizeDip.width), std::max(minSizeDip.width, maxSizeDip.width)),
        std::clamp(dipSz.height, std::max<int32_t>(1, minSizeDip.height), std::max(minSizeDip.height, maxSizeDip.height)),
    };
}

} // namespace gn::domain
