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

} // namespace gn::domain
