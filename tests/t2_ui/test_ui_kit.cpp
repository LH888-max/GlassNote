#include "catch_amalgamated.hpp"

#include "glass_gfx/d2d_device_hub.h"
#include "glass_gfx/d2d_device_hub_internal.h"
#include "glass_gfx/overlay_renderer_internal.h"
#include "kit/spring_physics.h"
#include "kit/theme_tokens.h"
#include "kit/ui_draw_list.h"
#include "kit/ui_geometry.h"
#include "kit/ui_primitives.h"
#include "kit/vector_icons.h"
#include "shell/glass_style_adapter.h"
#include "support/fake_clock.h"

#include <array>
#include <cmath>
#include <limits>

using namespace gn::domain;
using namespace gn::gfx;
using namespace gn::shell;
using namespace gn::test;
using namespace gn::ui::kit;

TEST_CASE("SpringPhysics settles cleanly to exact target with 0 idle motion and respects reduceMotion", "[ui_kit]") {
    SpringPhysics spring(0.0f, {380.0f, 30.0f, 1.0f, 0.001f, 0.001f});
    CHECK(spring.isSettled());
    CHECK_FALSE(spring.isAnimating());

    spring.setTarget(1.0f, false);
    CHECK(spring.isAnimating());

    float elapsed = 0.0f;
    int steps = 0;
    while (spring.isAnimating() && steps < 200) {
        (void)spring.step(1.0f / 60.0f, false);
        elapsed += 1.0f / 60.0f;
        ++steps;
    }
    CHECK(spring.isSettled());
    CHECK_FALSE(spring.isAnimating());
    CHECK(spring.value() == Catch::Approx(1.0f));
    CHECK(spring.velocity() == Catch::Approx(0.0f));
    CHECK(elapsed >= 0.15f);
    CHECK(elapsed <= 0.80f);

    // Extreme dt spike / NaN / negative dt never diverges.
    spring.setTarget(0.0f, false);
    CHECK_FALSE(spring.step(std::numeric_limits<float>::quiet_NaN(), false));
    CHECK_FALSE(spring.step(-0.5f, false));
    CHECK(spring.step(2.0f, false));
    CHECK(std::isfinite(spring.value()));
    CHECK(std::isfinite(spring.velocity()));

    // Reduce motion snaps instantaneously in 0 frames.
    spring.setTarget(1.0f, true);
    CHECK(spring.isSettled());
    CHECK(spring.value() == Catch::Approx(1.0f));
}

TEST_CASE("Squircle geometry, concentric radii, and layout auditor catch real layout defects", "[ui_kit]") {
    CHECK(concentricCornerRadius(20.0f, 14.0f) == Catch::Approx(6.0f));
    CHECK(concentricCornerRadius(20.0f, 4.0f) == Catch::Approx(16.0f));
    CHECK(concentricCornerRadius(10.0f, 8.0f) == Catch::Approx(6.0f));

    const auto pts = sampleSquircleDip({10.0f, 20.0f, 300.0f, 280.0f}, 20.0f, 12);
    REQUIRE(pts.size() == 52);
    for (const auto& pt : pts) {
        CHECK(pt.x >= 9.99f);
        CHECK(pt.x <= 310.01f);
        CHECK(pt.y >= 19.99f);
        CHECK(pt.y <= 300.01f);
    }

    // Prove layout auditor is non-vacuous: catches zero-size, out-of-bounds, overlap, truncation, missing tooltip.
    std::vector<LayoutAuditBox> defective = {
        {"zero", LayoutAuditKind::Control, 1u, {0.0f, 0.0f, 0.0f, 20.0f}, {}, 12.0f, 2.0f},
        {"oob", LayoutAuditKind::Control, 1u, {190.0f, 10.0f, 30.0f, 20.0f}, {}, 12.0f, 2.0f},
        {"ov_a", LayoutAuditKind::Control, 2u, {10.0f, 10.0f, 40.0f, 20.0f}, {}, 12.0f, 2.0f},
        {"ov_b", LayoutAuditKind::Control, 2u, {30.0f, 10.0f, 40.0f, 20.0f}, {}, 12.0f, 2.0f},
        {"trunc", LayoutAuditKind::Label, 0u, {10.0f, 50.0f, 32.0f, 20.0f}, "VeryLongLabelText", 12.0f, 4.0f},
        {"notip", LayoutAuditKind::Control, 3u, {10.0f, 90.0f, 24.0f, 22.0f}, {}, 12.0f, 2.0f, {}, true},
    };
    const auto issues = auditLayoutBoxes(defective, {200.0f, 160.0f});
    CHECK(issues.size() >= 5u);
}

TEST_CASE("All 6 Liquid Glass primitives, 13 SF icons, ToastController, and WCAG popover contrast pass on WARP", "[ui_kit]") {
    FakeClock clock(1000);
    ToastController toast(clock);
    CHECK_FALSE(toast.isVisible());
    CHECK_FALSE(toast.nextDueInMs().has_value());

    toast.show("已移入归档箱", 1800u);
    CHECK(toast.isVisible());
    CHECK(toast.nextDueInMs().value() == 1800u);
    clock.advanceMs(1799);
    CHECK_FALSE(toast.tick());
    CHECK(toast.isVisible());
    clock.advanceMs(1);
    CHECK(toast.tick());
    CHECK_FALSE(toast.isVisible());
    CHECK_FALSE(toast.nextDueInMs().has_value());

    // Slider & segmented pill value mapping.
    const RectF sliderRect{20.0f, 80.0f, 160.0f, 20.0f};
    CHECK(glassSliderValueFromX(sliderRect, 0.0f, 0.2f, 1.0f) == Catch::Approx(0.2f));
    CHECK(glassSliderValueFromX(sliderRect, 300.0f, 0.2f, 1.0f) == Catch::Approx(1.0f));
    const RectF segRect{20.0f, 110.0f, 180.0f, 26.0f};
    CHECK(segmentedPillHitTest(segRect, 3, {30.0f, 120.0f}) == 0u);
    CHECK(segmentedPillHitTest(segRect, 3, {110.0f, 120.0f}) == 1u);
    CHECK(segmentedPillHitTest(segRect, 3, {190.0f, 120.0f}) == 2u);
    CHECK_FALSE(segmentedPillHitTest(segRect, 3, {5.0f, 120.0f}).has_value());

    // Popover & Toast WCAG >= 4.5:1 over white/gray/black wallpapers in both Light & Dark themes.
    constexpr std::array<RgbaColor, 3> kWallpapers = {{
        {1.0f, 1.0f, 1.0f, 1.0f},
        {0.5f, 0.5f, 0.5f, 1.0f},
        {0.0f, 0.0f, 0.0f, 1.0f},
    }};
    for (const bool dark : {false, true}) {
        const ThemeTokens tokens = defaultThemeTokens(dark);
        for (const auto& wp : kWallpapers) {
            const RgbaColor popBg = alphaBlendOver(tokens.popoverSurfaceFill, wp);
            CHECK(contrastRatio(tokens.primaryText, popBg) >= 4.5f);
            const RgbaColor toastBg = alphaBlendOver(tokens.toastFill, wp);
            CHECK(contrastRatio(tokens.toastText, toastBg) >= 4.5f);
        }
    }

    // Render all 6 primitives + vector icons onto real WARP offscreen target and verify pixels.
    D2DDeviceHub hub;
    std::string err;
    REQUIRE(hub.initialize({.preferHardwareD3D = false, .offscreenOnly = true}, err));

    const ThemeTokens tokens = defaultThemeTokens(false);
    UiDrawList uiList;
    LayoutAuditList audit;
    drawGlassPillBar(uiList, {16.0f, 12.0f, 268.0f, 28.0f}, tokens, 1.0f, &audit);
    drawGlassButton(uiList, {"b_pin", {22.0f, 16.0f, 20.0f, 20.0f}, IconId::PinFilled, {}, std::nullopt, true, false, true, false, 1.0f, 11.5f, 1u, "置顶便签"}, tokens, &audit);
    drawGlassButton(uiList, {"b_sw", {48.0f, 16.0f, 20.0f, 20.0f}, std::nullopt, {}, tintPalette(NoteTint::Mist, false).capsuleGlow, false, false, true, false, 1.0f, 11.5f, 1u, "雾霭蓝"}, tokens, &audit);
    drawToggleSwitch(uiList, {"t_fade", {20.0f, 52.0f, 36.0f, 20.0f}, true, 1.0f, false, 1.0f, 2u}, tokens, &audit);
    drawGlassSlider(uiList, {"s_op", sliderRect, 0.2f, 1.0f, 0.85f, true, false, 1.0f, 3u}, tokens, &audit);
    drawSegmentedPill(uiList, {"seg_f", segRect, {"标准", "雅黑", "等宽"}, 1u, std::nullopt, 1.0f, 11.0f, 4u}, tokens, &audit);
    drawToastPill(uiList, {300.0f, 220.0f}, "Saved", tokens, 1.0f, &audit);

    // Emit all 13 SF vector icons to verify zero degenerate geometry.
    for (uint8_t idx = 0; idx <= static_cast<uint8_t>(IconId::Check); ++idx) {
        drawVectorIcon(uiList, static_cast<IconId>(idx), {16.0f + idx * 18.0f, 148.0f, 16.0f, 16.0f}, tokens.primaryText);
    }

    const auto issues = auditLayoutBoxes(audit, {300.0f, 220.0f});
    CHECK(issues.empty());

    GlassFrameInput frame{};
    frame.widthPx = 450;  // 300 dip @ 150%
    frame.heightPx = 330; // 220 dip @ 150%
    frame.dpiScale = 1.5f;
    frame.applyOpacityInShader = true;
    frame.style = makeGlassSurfaceStyle(tokens, NoteTint::Frost, BackdropTier::HighContrastSolid, 0.94f);

    const auto bare = hub.renderOffscreenGlass(frame);
    const auto withUi = hub.renderOffscreenGlassWithOverlay(frame, toOverlayDrawList(uiList));
    REQUIRE(bare.ok);
    REQUIRE(withUi.ok);
    REQUIRE(bare.bgraPixels.size() == withUi.bgraPixels.size());

    size_t changedPixels = 0;
    for (size_t i = 0; i < bare.bgraPixels.size(); i += 4) {
        if (bare.bgraPixels[i] != withUi.bgraPixels[i]
            || bare.bgraPixels[i + 1] != withUi.bgraPixels[i + 1]
            || bare.bgraPixels[i + 2] != withUi.bgraPixels[i + 2]) {
            ++changedPixels;
        }
    }
    CHECK(changedPixels > 2500u);
}

TEST_CASE("OverlayRenderer renders identically in D2D1_UNIT_MODE_DIPS at 150% DPI without double-scaling (P0-1 regression)", "[ui_kit]") {
    D2DDeviceHub hub;
    std::string err;
    REQUIRE(hub.initialize({.preferHardwareD3D = false, .offscreenOnly = true}, err));

    const ThemeTokens tokens = defaultThemeTokens(false);
    UiDrawList uiList;
    drawGlassPillBar(uiList, {16.0f, 12.0f, 200.0f, 28.0f}, tokens, 1.0f);
    const auto overlay = toOverlayDrawList(uiList);

    constexpr uint32_t kW = 360;
    constexpr uint32_t kH = 120;
    constexpr float kDpi = 1.5f;

    auto renderWithMode = [&](D2D1_UNIT_MODE mode) -> std::vector<uint8_t> {
        Microsoft::WRL::ComPtr<ID2D1DeviceContext> ctx;
        REQUIRE(SUCCEEDED(hub.internalImpl()->d2dDevice->CreateDeviceContext(
            D2D1_DEVICE_CONTEXT_OPTIONS_NONE, ctx.GetAddressOf())));
        const D2D1_BITMAP_PROPERTIES1 tgtProps = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> tgt;
        REQUIRE(SUCCEEDED(ctx->CreateBitmap(D2D1::SizeU(kW, kH), nullptr, 0, &tgtProps, tgt.GetAddressOf())));
        ctx->SetTarget(tgt.Get());
        ctx->SetDpi(96.0f * kDpi, 96.0f * kDpi);
        ctx->SetUnitMode(mode);

        ctx->BeginDraw();
        ctx->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
        OverlayRenderer renderer;
        renderer.draw(ctx.Get(), hub.internalImpl()->d2dFactory.Get(),
            hub.internalImpl()->dwriteFactory.Get(), overlay, kDpi);
        REQUIRE(SUCCEEDED(ctx->EndDraw()));
        CHECK(ctx->GetUnitMode() == mode);

        const D2D1_BITMAP_PROPERTIES1 cpuProps = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> cpu;
        REQUIRE(SUCCEEDED(ctx->CreateBitmap(D2D1::SizeU(kW, kH), nullptr, 0, &cpuProps, cpu.GetAddressOf())));
        REQUIRE(SUCCEEDED(cpu->CopyFromBitmap(nullptr, tgt.Get(), nullptr)));
        D2D1_MAPPED_RECT mapped{};
        REQUIRE(SUCCEEDED(cpu->Map(D2D1_MAP_OPTIONS_READ, &mapped)));
        std::vector<uint8_t> out(static_cast<size_t>(kW) * kH * 4u);
        for (uint32_t y = 0; y < kH; ++y) {
            std::memcpy(out.data() + static_cast<size_t>(y) * kW * 4u,
                mapped.bits + static_cast<size_t>(y) * mapped.pitch, kW * 4u);
        }
        cpu->Unmap();
        return out;
    };

    const auto pxMode = renderWithMode(D2D1_UNIT_MODE_PIXELS);
    const auto dipMode = renderWithMode(D2D1_UNIT_MODE_DIPS);
    CHECK(pxMode == dipMode);
    // Pill bottom at 40 dip * 1.5 = 60 px; row 95 must remain transparent (would be filled under dpiScale^2!).
    CHECK(dipMode[(95u * kW + 100u) * 4u + 3u] == 0u);
    CHECK(dipMode[(36u * kW + 100u) * 4u + 3u] > 100u);
}
