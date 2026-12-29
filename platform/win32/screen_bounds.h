#pragma once

#include "domain/geometry.h"
#include "domain/note_model.h"

#include <cstdint>

namespace gn::platform {

// Pure C++20 display & DPI contract (zero OS types; portable to macOS/Linux backends).
// Coordinate contract:
// - DisplayLayout::MonitorInfo::{workArea, monitorArea} are in virtual-desktop physical pixels.
// - NoteModel::bounds stores {x = virtualPhysX, y = virtualPhysY, width = dipW, height = dipH}.
class IScreenProvider {
public:
    virtual ~IScreenProvider() = default;

    [[nodiscard]] virtual domain::DisplayLayout queryDisplayLayout() const = 0;
    [[nodiscard]] virtual float dpiScaleForPoint(domain::PointI pt) const noexcept = 0;
    [[nodiscard]] virtual float dpiScaleForRect(const domain::RectI& rect) const noexcept = 0;
};

class ScreenBounds final : public IScreenProvider {
public:
    [[nodiscard]] domain::DisplayLayout queryDisplayLayout() const override;
    [[nodiscard]] float dpiScaleForPoint(domain::PointI pt) const noexcept override;
    [[nodiscard]] float dpiScaleForRect(const domain::RectI& rect) const noexcept override;

    // Pure DPI conversion and multi-monitor clamping helpers (unit-testable with synthetic layouts).
    [[nodiscard]] static float sanitizeDpiScale(float dpiScale) noexcept;
    [[nodiscard]] static int32_t dipToPx(float dip, float dpiScale) noexcept;
    [[nodiscard]] static float pxToDip(int32_t px, float dpiScale) noexcept;

    [[nodiscard]] static domain::RectI clampPhysicalRectToLayout(
        domain::RectI physRect,
        domain::SizeI minSizeDip,
        domain::SizeI maxSizeDip,
        const domain::DisplayLayout& layout,
        int32_t minVisibleGrabDip = 48) noexcept;

    // Converts persisted NoteModel::bounds ({physX, physY, dipW, dipH}) to a clamped physical rect.
    [[nodiscard]] static domain::RectI computeInitialPhysicalBounds(
        const domain::NoteModel& note,
        const domain::DisplayLayout& layout) noexcept;

    // Clamps persisted NoteModel::bounds in physical space and converts size back to DIP.
    // Returns true if note.bounds was modified.
    [[nodiscard]] static bool clampNoteBoundsToDisplay(
        domain::NoteModel& note,
        const domain::DisplayLayout& layout) noexcept;

    [[nodiscard]] static domain::SizeI physicalSizeToDip(
        domain::SizeI physSize, float dpiScale) noexcept;
};

} // namespace gn::platform
