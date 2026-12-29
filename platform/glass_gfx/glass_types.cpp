#include "glass_gfx/glass_types.h"

#include <algorithm>
#include <cmath>

namespace gn::gfx {

BackdropTier resolveBackdropTier(
    bool dcompAvailable,
    bool hostBackdropAvailable,
    bool reduceTransparency,
    bool highContrast,
    bool forceWarp) noexcept {
    if (reduceTransparency || highContrast || forceWarp) {
        return BackdropTier::HighContrastSolid;
    }
    if (dcompAvailable && hostBackdropAvailable) {
        return BackdropTier::DirectComposition;
    }
    return BackdropTier::FrostedFallback;
}

std::vector<PointF> sampleSquirclePerimeterDip(
    float widthDip,
    float heightDip,
    float cornerRadiusDip,
    uint32_t cornerSegments) {
    std::vector<PointF> pts;
    if (widthDip <= 0.0f || heightDip <= 0.0f) {
        return pts;
    }

    const float halfW = widthDip * 0.5f;
    const float halfH = heightDip * 0.5f;
    const float r = std::clamp(cornerRadiusDip, 0.0f, std::min(halfW, halfH));
    if (r <= 0.5f) {
        pts.push_back({0.0f, 0.0f});
        pts.push_back({widthDip, 0.0f});
        pts.push_back({widthDip, heightDip});
        pts.push_back({0.0f, heightDip});
        return pts;
    }

    const uint32_t segs = std::clamp<uint32_t>(cornerSegments, 4u, 48u);
    const float invExp = 2.0f / kSquircleExponent;
    constexpr float kHalfPi = 1.5707963267948966f;
    pts.reserve(static_cast<size_t>(segs + 1u) * 4u);

    auto emitCorner = [&](float cx, float cy, float sx, float sy, bool reverseAngle) {
        for (uint32_t i = 0; i <= segs; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(segs);
            const float theta = reverseAngle ? (1.0f - t) * kHalfPi : t * kHalfPi;
            const float c = std::cos(theta);
            const float s = std::sin(theta);
            const float ox = std::pow(std::max(c, 0.0f), invExp) * r;
            const float oy = std::pow(std::max(s, 0.0f), invExp) * r;
            pts.push_back({cx + sx * ox, cy + sy * oy});
        }
    };

    // Clockwise perimeter starting at top-right corner arc:
    // 1) Top-right: angle 90->0 (top edge to right edge)
    emitCorner(widthDip - r, r, +1.0f, -1.0f, true);
    // 2) Bottom-right: angle 0->90 (right edge to bottom edge)
    emitCorner(widthDip - r, heightDip - r, +1.0f, +1.0f, false);
    // 3) Bottom-left: angle 90->0 (bottom edge to left edge)
    emitCorner(r, heightDip - r, -1.0f, +1.0f, true);
    // 4) Top-left: angle 0->90 (left edge to top edge)
    emitCorner(r, r, -1.0f, -1.0f, false);

    return pts;
}

} // namespace gn::gfx
