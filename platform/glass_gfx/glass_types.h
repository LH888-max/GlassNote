#pragma once

#include "domain/note_types.h"
#include "glass_gfx/glass_gfx_module.h"

#include <cstdint>
#include <vector>

namespace gn::gfx {

struct RgbaF {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;
};

struct PointF {
    float x = 0.0f;
    float y = 0.0f;
};

struct BackdropCapabilities {
    bool d3dHardware = false;
    bool directComposition = false;
    bool hostBackdropBrush = false;
    bool warpMode = false;
};

// Pure data optical style (populated by ui/kit/theme_tokens; zero hardcoded colors in platform/).
struct GlassSurfaceStyle {
    float cornerRadiusDip = 20.0f;
    float backdropBlurDip = 24.0f;
    float backdropSaturation = 1.35f;

    RgbaF tintFill{};
    RgbaF safetyVeil{};
    RgbaF fresnelTopLeft{};
    RgbaF fresnelBottomRight{};
    RgbaF outerHairline{};
    RgbaF cursorSheen{};
    float cursorSheenRadiusDip = 160.0f;
    RgbaF dragHandlePill{};

    RgbaF primaryText{};
    RgbaF secondaryText{};
    RgbaF accent{};
    RgbaF selectionFill{};

    float surfaceOpacity = domain::limits::kDefaultActiveOpacity;
    BackdropTier tier = BackdropTier::DirectComposition;
    bool dark = false;
};

struct GlassFrameInput {
    int32_t widthPx = 0;
    int32_t heightPx = 0;
    float dpiScale = 1.0f;

    bool cursorHovering = false;
    float cursorDipX = 0.0f;
    float cursorDipY = 0.0f;

    bool focused = true;
    bool showTopDragHint = false;
    bool applyOpacityInShader = false;

    GlassSurfaceStyle style{};
};

// Single Source of Truth for Apple G2 continuous squircle exponent (shared by HLSL & DComp clip).
inline constexpr float kSquircleExponent = 4.4f;

[[nodiscard]] BackdropTier resolveBackdropTier(
    bool dcompAvailable,
    bool hostBackdropAvailable,
    bool reduceTransparency,
    bool highContrast,
    bool forceWarp) noexcept;

// Samples closed G2 continuous Apple Squircle perimeter points in DIPs (for D2D / DComp clipping).
[[nodiscard]] std::vector<PointF> sampleSquirclePerimeterDip(
    float widthDip,
    float heightDip,
    float cornerRadiusDip,
    uint32_t cornerSegments = 16);

} // namespace gn::gfx
