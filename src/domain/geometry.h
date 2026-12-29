#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace gn::domain {

struct PointI {
    int32_t x = 0;
    int32_t y = 0;

    [[nodiscard]] constexpr bool operator==(const PointI&) const noexcept = default;
};

struct SizeI {
    int32_t width = 0;
    int32_t height = 0;

    [[nodiscard]] constexpr bool operator==(const SizeI&) const noexcept = default;
};

struct RectI {
    int32_t x = 0;
    int32_t y = 0;
    int32_t width = 0;
    int32_t height = 0;

    [[nodiscard]] constexpr int32_t left() const noexcept { return x; }
    [[nodiscard]] constexpr int32_t top() const noexcept { return y; }
    [[nodiscard]] constexpr int64_t right64() const noexcept {
        return static_cast<int64_t>(x) + static_cast<int64_t>(width);
    }
    [[nodiscard]] constexpr int64_t bottom64() const noexcept {
        return static_cast<int64_t>(y) + static_cast<int64_t>(height);
    }
    [[nodiscard]] constexpr int32_t right() const noexcept { return x + width; }
    [[nodiscard]] constexpr int32_t bottom() const noexcept { return y + height; }
    [[nodiscard]] constexpr bool isValid() const noexcept { return width > 0 && height > 0; }

    [[nodiscard]] constexpr int64_t centerX64() const noexcept {
        return static_cast<int64_t>(x) + static_cast<int64_t>(width) / 2;
    }
    [[nodiscard]] constexpr int64_t centerY64() const noexcept {
        return static_cast<int64_t>(y) + static_cast<int64_t>(height) / 2;
    }
    [[nodiscard]] constexpr PointI center() const noexcept {
        return {static_cast<int32_t>(centerX64()), static_cast<int32_t>(centerY64())};
    }

    [[nodiscard]] constexpr bool contains(PointI pt) const noexcept {
        return isValid()
            && static_cast<int64_t>(pt.x) >= static_cast<int64_t>(left())
            && static_cast<int64_t>(pt.x) < right64()
            && static_cast<int64_t>(pt.y) >= static_cast<int64_t>(top())
            && static_cast<int64_t>(pt.y) < bottom64();
    }

    [[nodiscard]] int64_t intersectionArea(const RectI& other) const noexcept;
    [[nodiscard]] bool intersects(const RectI& other) const noexcept;

    [[nodiscard]] constexpr bool operator==(const RectI&) const noexcept = default;
};

struct MonitorInfo {
    std::string id;
    RectI workArea{};
    RectI monitorArea{};
    float dpiScale = 1.0f;
    bool isPrimary = false;

    [[nodiscard]] bool operator==(const MonitorInfo&) const noexcept = default;
};

struct DisplayLayout {
    std::vector<MonitorInfo> monitors;

    [[nodiscard]] bool empty() const noexcept { return monitors.empty(); }
    [[nodiscard]] const MonitorInfo* primaryMonitor() const noexcept;
    [[nodiscard]] const MonitorInfo* findMonitorForRect(const RectI& rect) const noexcept;
    [[nodiscard]] const MonitorInfo* findMonitorContainingPoint(PointI pt) const noexcept;

    // Clamps window bounds in a single coordinate space to a valid visible monitor workArea.
    // Supports negative-coordinate monitors, mixed DPI, and disconnected displays.
    [[nodiscard]] RectI clampWindowRect(
        RectI rect,
        SizeI minSize,
        SizeI maxSize,
        int32_t minVisibleGrab = 48) const noexcept;

    // Single Source of Truth for DPI-aware NoteModel::bounds ({physX, physY, dipW, dipH}):
    // converts DIP size -> physical pixels on target monitor and clamps in physical space.
    [[nodiscard]] RectI computePhysicalNoteRect(
        RectI noteBounds,
        SizeI minSizeDip,
        SizeI maxSizeDip,
        int32_t minVisibleGrabDip = 48) const noexcept;

    // Clamps persisted NoteModel::bounds ({physX, physY, dipW, dipH}) in physical space
    // and converts the clamped size back to DIP using the final monitor's dpiScale.
    [[nodiscard]] RectI clampNoteBounds(
        RectI noteBounds,
        SizeI minSizeDip,
        SizeI maxSizeDip,
        int32_t minVisibleGrabDip = 48) const noexcept;
};

[[nodiscard]] float sanitizeDpiScale(float dpiScale) noexcept;
[[nodiscard]] int32_t dipToPx(float dip, float dpiScale) noexcept;
[[nodiscard]] float pxToDip(int32_t px, float dpiScale) noexcept;
[[nodiscard]] SizeI physicalSizeToDip(SizeI physSize, float dpiScale) noexcept;

} // namespace gn::domain
