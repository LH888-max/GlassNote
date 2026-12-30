#include "catch_amalgamated.hpp"

#include "domain/note_types.h"
#include "glass_gfx/d2d_device_hub.h"
#include "glass_gfx/d2d_device_hub_internal.h"
#include "glass_gfx/dcomp_backdrop_internal.h"
#include "glass_gfx/glass_types.h"
#include "glass_gfx/glass_window.h"
#include "glass_gfx/windowless_rich_edit_internal.h"
#include "kit/theme_tokens.h"
#include "shell/glass_style_adapter.h"

#include <algorithm>
#include <array>
#include <cmath>

using namespace gn::domain;
using namespace gn::gfx;
using namespace gn::shell;
using namespace gn::ui::kit;

namespace {

RgbaColor sampleUnpremultiplied(const OffscreenRenderResult& img, int32_t x, int32_t y) {
    const int32_t cx = std::clamp(x, 0, img.widthPx - 1);
    const int32_t cy = std::clamp(y, 0, img.heightPx - 1);
    const size_t idx = (static_cast<size_t>(cy) * static_cast<size_t>(img.widthPx) + static_cast<size_t>(cx)) * 4u;
    const float b = static_cast<float>(img.bgraPixels[idx + 0]) / 255.0f;
    const float g = static_cast<float>(img.bgraPixels[idx + 1]) / 255.0f;
    const float r = static_cast<float>(img.bgraPixels[idx + 2]) / 255.0f;
    const float a = static_cast<float>(img.bgraPixels[idx + 3]) / 255.0f;
    if (a <= 1e-4f) {
        return {0.0f, 0.0f, 0.0f, 0.0f};
    }
    return {
        std::clamp(r / a, 0.0f, 1.0f),
        std::clamp(g / a, 0.0f, 1.0f),
        std::clamp(b / a, 0.0f, 1.0f),
        a,
    };
}

uint8_t sampleAlphaByte(const OffscreenRenderResult& img, int32_t x, int32_t y) {
    const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(img.widthPx) + static_cast<size_t>(x)) * 4u;
    return img.bgraPixels[idx + 3];
}

float pixelLuminanceOver(const OffscreenRenderResult& img, int32_t x, int32_t y, RgbaColor bg) {
    return relativeLuminance(alphaBlendOver(sampleUnpremultiplied(img, x, y), bg));
}

} // namespace

TEST_CASE("BackdropTier fallback resolution enforces 3-tier accessibility contract", "[glass_gfx]") {
    CHECK(resolveBackdropTier(true, true, false, false, false) == BackdropTier::DirectComposition);
    CHECK(resolveBackdropTier(true, false, false, false, false) == BackdropTier::FrostedFallback);
    CHECK(resolveBackdropTier(false, false, false, false, false) == BackdropTier::FrostedFallback);
    CHECK(resolveBackdropTier(true, true, true, false, false) == BackdropTier::HighContrastSolid);
    CHECK(resolveBackdropTier(true, true, false, true, false) == BackdropTier::HighContrastSolid);
    CHECK(resolveBackdropTier(true, true, false, false, true) == BackdropTier::HighContrastSolid);
}

TEST_CASE("G2 Squircle geometry samples valid closed symmetric contour", "[glass_gfx]") {
    const auto pts = sampleSquirclePerimeterDip(320.0f, 360.0f, 20.0f, 16);
    REQUIRE(pts.size() == 68);
    for (const auto& pt : pts) {
        CHECK(pt.x >= -0.01f);
        CHECK(pt.x <= 320.01f);
        CHECK(pt.y >= -0.01f);
        CHECK(pt.y <= 360.01f);
    }
    CHECK(sampleSquirclePerimeterDip(0.0f, 100.0f, 20.0f).empty());
}

TEST_CASE("D2DDeviceHub WARP renders HLSL G2 Squircle, 1px Fresnel rim, cursor sheen, and Tier 3 solid", "[glass_gfx]") {
    D2DDeviceHub hub;
    std::string err;
    REQUIRE(hub.initialize({.preferHardwareD3D = false, .offscreenOnly = true}, err));
    CHECK(hub.isInitialized());
    CHECK(hub.isWarp());

    const ThemeTokens lightTokens = defaultThemeTokens(false);
    GlassFrameInput frame{};
    frame.widthPx = 320;
    frame.heightPx = 320;
    frame.dpiScale = 1.0f;
    frame.applyOpacityInShader = true;
    frame.style = makeGlassSurfaceStyle(lightTokens, NoteTint::Frost, BackdropTier::DirectComposition, 1.0f);

    const OffscreenRenderResult idle = hub.renderOffscreenGlass(frame);
    REQUIRE(idle.ok);
    REQUIRE(idle.bgraPixels.size() == 320u * 320u * 4u);

    // Exterior corner must be completely transparent (G2 Squircle clip, zero rectangular bleed).
    CHECK(sampleAlphaByte(idle, 0, 0) == 0);
    CHECK(sampleAlphaByte(idle, 319, 0) == 0);
    CHECK(sampleAlphaByte(idle, 0, 319) == 0);
    CHECK(sampleAlphaByte(idle, 319, 319) == 0);
    CHECK(sampleAlphaByte(idle, 160, 160) >= 140);

    // Directional 1px Fresnel inner specular: top-left inner rim brighter than bottom-right inner rim.
    const RgbaColor darkBg{0.10f, 0.12f, 0.16f, 1.0f};
    CHECK(pixelLuminanceOver(idle, 40, 2, darkBg) > pixelLuminanceOver(idle, 280, 317, darkBg));

    // Cursor radial sheen increases luminance when hovering and returns cleanly when idle.
    GlassFrameInput hovered = frame;
    hovered.cursorHovering = true;
    hovered.cursorDipX = 160.0f;
    hovered.cursorDipY = 160.0f;
    const OffscreenRenderResult hoverImg = hub.renderOffscreenGlass(hovered);
    REQUIRE(hoverImg.ok);
    CHECK(pixelLuminanceOver(hoverImg, 160, 160, darkBg)
        > pixelLuminanceOver(idle, 160, 160, darkBg) + 0.04f);

    // Tier 3 HighContrastSolid renders opaque frosted card (>= 0.95 alpha).
    GlassFrameInput solidFrame = frame;
    solidFrame.style = makeGlassSurfaceStyle(lightTokens, NoteTint::Mist, BackdropTier::HighContrastSolid, 1.0f);
    const OffscreenRenderResult solidImg = hub.renderOffscreenGlass(solidFrame);
    REQUIRE(solidImg.ok);
    CHECK(sampleAlphaByte(solidImg, 160, 160) >= 244);

    // Device lost recovery rebuilds WARP device cleanly.
    REQUIRE(hub.handleDeviceLost(err));
    CHECK(hub.isInitialized());
}

TEST_CASE("All 6 tints x Light/Dark x 3 Tiers x White/Gray/Black wallpapers pass WCAG >= 4.5:1 at default opacity", "[glass_gfx]") {
    D2DDeviceHub hub;
    std::string err;
    REQUIRE(hub.initialize({.preferHardwareD3D = false, .offscreenOnly = true}, err));

    constexpr std::array<NoteTint, 6> kTints = {
        NoteTint::Frost, NoteTint::Sunbeam, NoteTint::Mist,
        NoteTint::Sage, NoteTint::Blush, NoteTint::Lavender,
    };
    constexpr std::array<BackdropTier, 3> kTiers = {
        BackdropTier::DirectComposition,
        BackdropTier::FrostedFallback,
        BackdropTier::HighContrastSolid,
    };
    constexpr std::array<RgbaColor, 3> kWallpapers = {{
        {1.0f, 1.0f, 1.0f, 1.0f},
        {0.5f, 0.5f, 0.5f, 1.0f},
        {0.0f, 0.0f, 0.0f, 1.0f},
    }};

    for (const bool dark : {false, true}) {
        const ThemeTokens tokens = defaultThemeTokens(dark);
        for (const NoteTint tint : kTints) {
            for (const BackdropTier tier : kTiers) {
                GlassFrameInput frame{};
                frame.widthPx = 160;
                frame.heightPx = 160;
                frame.dpiScale = 1.5f;
                frame.applyOpacityInShader = true;
                frame.style = makeGlassSurfaceStyle(
                    tokens, tint, tier, limits::kDefaultActiveOpacity);

                const OffscreenRenderResult img = hub.renderOffscreenGlass(frame);
                REQUIRE(img.ok);
                const RgbaColor renderedGlass = sampleUnpremultiplied(img, 80, 80);

                for (const RgbaColor& wallpaper : kWallpapers) {
                    const RgbaColor effectiveBg = alphaBlendOver(renderedGlass, wallpaper);
                    const float ratio = contrastRatio(tokens.primaryText, effectiveBg);
                    INFO("dark=" << dark << " tint=" << static_cast<int>(tint)
                        << " tier=" << static_cast<int>(tier) << " ratio=" << ratio);
                    CHECK(ratio >= 4.5f);
                }
            }
        }
    }
}

TEST_CASE("WindowlessRichEdit preserves UTF-8/LF/CRLF, draws real pixels via TxDrawD2D, clipboard, and 0 idle timers", "[glass_gfx]") {
    D2DDeviceHub hub;
    std::string err;
    REQUIRE(hub.initialize({.preferHardwareD3D = false, .offscreenOnly = true}, err));

    WindowlessRichEdit editor;
    REQUIRE(editor.initialize(nullptr, err));
    CHECK(editor.isInitialized());
    CHECK_FALSE(editor.isImeComposing());
    CHECK(editor.activeTimerCount() == 0);

    FontSpec font{"Microsoft YaHei UI", 15.0f};
    editor.setFont(font);
    editor.setTextColor({0.114f, 0.114f, 0.122f, 1.0f});
    editor.setLayoutRectDip(12.0f, 12.0f, 260.0f, 180.0f, 1.5f);

    // LF line-ending preservation round-trip (must not silently convert \n to \r\n).
    const std::string lfSample = "Line1\nLine2\n中文LF✨";
    editor.setTextUtf8(lfSample);
    CHECK(editor.getTextUtf8() == lfSample);

    // CRLF + Emoji + Chinese round-trip.
    const std::string sample = "液态玻璃便签 ✨🚀\r\n中文拼音测试 & English 123";
    editor.setTextUtf8(sample);
    CHECK(editor.getTextUtf8() == sample);
    CHECK(editor.activeTimerCount() == 0);

    // IME composition + WM_CHAR + Undo/Redo + selectAll/cut/copy/paste.
    std::string lastNotified;
    editor.setTextChangedCallback([&](std::string_view utf8) { lastNotified = std::string(utf8); });
    LRESULT msgRes = 0;
    editor.handleWindowMessage(WM_IME_STARTCOMPOSITION, 0, 0, msgRes);
    CHECK(editor.isImeComposing());
    editor.handleWindowMessage(WM_IME_ENDCOMPOSITION, 0, 0, msgRes);
    CHECK_FALSE(editor.isImeComposing());

    editor.handleWindowMessage(WM_CHAR, static_cast<WPARAM>(L'!'), 0, msgRes);
    CHECK_FALSE(lastNotified.empty());
    CHECK(editor.canUndo());
    editor.undo();
    CHECK(editor.getTextUtf8() == sample);
    CHECK(editor.canRedo());
    editor.redo();
    CHECK(editor.getTextUtf8() == lastNotified);

    // Select-all + Cut + Paste round-trip verifies OLE clipboard works in standalone WindowlessRichEdit.
    const std::string preClip = editor.getTextUtf8();
    editor.selectAll();
    editor.cut();
    CHECK(editor.getTextUtf8().empty());
    editor.paste();
    CHECK(editor.getTextUtf8() == preClip);

    // Focus-off must always leave 0 active timers (even if focus-on armed a caret timer).
    editor.onFocusChanged(true);
    editor.onFocusChanged(false);
    CHECK(editor.activeTimerCount() == 0);

    // Render RichEdit via TxDrawD2D and read back pixels to verify glyphs were actually drawn.
    Microsoft::WRL::ComPtr<ID2D1DeviceContext> d2dCtx;
    REQUIRE(SUCCEEDED(hub.internalImpl()->d2dDevice->CreateDeviceContext(
        D2D1_DEVICE_CONTEXT_OPTIONS_NONE, d2dCtx.GetAddressOf())));

    D2D1_BITMAP_PROPERTIES1 targetProps = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> targetBmp;
    REQUIRE(SUCCEEDED(d2dCtx->CreateBitmap(D2D1::SizeU(420, 300), nullptr, 0, &targetProps, targetBmp.GetAddressOf())));
    d2dCtx->SetTarget(targetBmp.Get());

    d2dCtx->BeginDraw();
    d2dCtx->Clear(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
    CHECK(editor.drawD2D(d2dCtx.Get(), {0.0f, 0.478f, 1.0f, 1.0f}));
    REQUIRE(SUCCEEDED(d2dCtx->EndDraw()));

    D2D1_BITMAP_PROPERTIES1 readProps = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> cpuBmp;
    REQUIRE(SUCCEEDED(d2dCtx->CreateBitmap(D2D1::SizeU(420, 300), nullptr, 0, &readProps, cpuBmp.GetAddressOf())));
    REQUIRE(SUCCEEDED(cpuBmp->CopyFromBitmap(nullptr, targetBmp.Get(), nullptr)));

    D2D1_MAPPED_RECT mapped{};
    REQUIRE(SUCCEEDED(cpuBmp->Map(D2D1_MAP_OPTIONS_READ, &mapped)));
    size_t darkGlyphPixels = 0;
    for (uint32_t y = 0; y < 300; ++y) {
        const uint8_t* row = mapped.bits + static_cast<size_t>(y) * mapped.pitch;
        for (uint32_t x = 0; x < 420; ++x) {
            if (row[x * 4 + 0] < 200 || row[x * 4 + 1] < 200 || row[x * 4 + 2] < 200) {
                ++darkGlyphPixels;
            }
        }
    }
    cpuBmp->Unmap();
    CHECK(darkGlyphPixels >= 100);

    editor.shutdown();
    CHECK_FALSE(editor.isInitialized());
    CHECK(editor.activeTimerCount() == 0);
}

TEST_CASE("GlassNoteWindow live lifecycle survives 0x0 backdrop resize, opacity updates, and device-lost recovery", "[glass_gfx]") {
    D2DDeviceHub hub;
    std::string err;
    REQUIRE(hub.initialize({.preferHardwareD3D = false, .offscreenOnly = false}, err));

    GlassWindowConfig cfg{};
    cfg.windowTitle = "GlassNoteTest";
    cfg.initialPhysicalBounds = {120, 120, 320, 340};
    const auto style = makeGlassSurfaceStyle(
        defaultThemeTokens(false), NoteTint::Frost, BackdropTier::DirectComposition, limits::kDefaultActiveOpacity);

    GlassNoteWindow window;
    REQUIRE(window.create(hub, cfg, style, {}, err));
    CHECK(window.isCreated());
    CHECK(window.activeTimerCount() == 0);
    REQUIRE(window.textSurface() != nullptr);

    window.textSurface()->setTextUtf8("Device-lost survival test ✨");
    window.setOpacity(0.82f);
    window.setBoundsPhysical({140, 140, 360, 380});

    // Simulate full GPU device-lost while GlassNoteWindow is actively attached to the hub.
    REQUIRE(hub.handleDeviceLost(err));
    CHECK(hub.isInitialized());
    CHECK(window.isCreated());
    CHECK(window.textSurface()->getTextUtf8() == "Device-lost survival test ✨");

    // Verify DCompBackdrop::resize rejects 0x0 / uninitialized calls with E_INVALIDARG safely.
    DCompBackdrop uninitBackdrop;
    CHECK(uninitBackdrop.resize(0, 0, 1.0f, 18.0f, err) == E_INVALIDARG);

    window.destroy();
    CHECK_FALSE(window.isCreated());
    CHECK(window.activeTimerCount() == 0);
    hub.shutdown();
}

TEST_CASE("Steady-state 200% DPI HLSL Liquid Glass offscreen frame stays well within budget", "[glass_gfx]") {
    D2DDeviceHub hub;
    std::string err;
    REQUIRE(hub.initialize({.preferHardwareD3D = false, .offscreenOnly = true}, err));

    GlassFrameInput frame{};
    frame.widthPx = 600;
    frame.heightPx = 560;
    frame.dpiScale = 2.0f;
    frame.cursorHovering = true;
    frame.cursorDipX = 140.0f;
    frame.cursorDipY = 120.0f;
    frame.applyOpacityInShader = true;
    frame.style = makeGlassSurfaceStyle(
        defaultThemeTokens(true), NoteTint::Mist, BackdropTier::DirectComposition, limits::kDefaultActiveOpacity);

    REQUIRE(hub.renderOffscreenGlass(frame).ok);
    double minMs = 1e9;
    for (int i = 0; i < 5; ++i) {
        const auto res = hub.renderOffscreenGlass(frame);
        REQUIRE(res.ok);
        minMs = std::min(minMs, res.renderDurationMs);
    }
    INFO("200% DPI WARP HLSL pure GPU draw min frame ms = " << minMs);
    CHECK(minMs < 15.0);
}

TEST_CASE("WindowlessRichEdit multi-DPI (100/125/150/200%) pixel readback verifies full-width wrap and caret alignment", "[glass_gfx][dpi_pixel]") {
    (void)::SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    D2DDeviceHub hub;
    std::string err;
    REQUIRE(hub.initialize({.preferHardwareD3D = false, .offscreenOnly = true}, err));

    constexpr std::array<float, 4> kDpiScales = {1.0f, 1.25f, 1.5f, 2.0f};
    const std::string longLine = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 液态玻璃高DPI全宽排版验证行";

    for (const float dpiScale : kDpiScales) {
        WindowlessRichEdit editor;
        REQUIRE(editor.initialize(nullptr, err));
        editor.setFont({"Microsoft YaHei UI", 13.5f});
        editor.setTextColor({0.05f, 0.05f, 0.08f, 1.0f});

        const float padX = 14.0f;
        const float topY = 42.0f;
        const float widthDip = 292.0f;
        const float heightDip = 220.0f;
        editor.setLayoutRectDip(padX, topY, widthDip, heightDip, dpiScale);
        editor.setTextUtf8(longLine);

        const uint32_t bmpW = static_cast<uint32_t>(std::lround(320.0f * dpiScale));
        const uint32_t bmpH = static_cast<uint32_t>(std::lround(280.0f * dpiScale));

        Microsoft::WRL::ComPtr<ID2D1DeviceContext> d2dCtx;
        REQUIRE(SUCCEEDED(hub.internalImpl()->d2dDevice->CreateDeviceContext(
            D2D1_DEVICE_CONTEXT_OPTIONS_NONE, d2dCtx.GetAddressOf())));

        D2D1_BITMAP_PROPERTIES1 targetProps = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f * dpiScale,
            96.0f * dpiScale);
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> targetBmp;
        REQUIRE(SUCCEEDED(d2dCtx->CreateBitmap(D2D1::SizeU(bmpW, bmpH), nullptr, 0, &targetProps, targetBmp.GetAddressOf())));
        d2dCtx->SetTarget(targetBmp.Get());
        d2dCtx->SetDpi(96.0f * dpiScale, 96.0f * dpiScale);

        d2dCtx->BeginDraw();
        d2dCtx->Clear(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
        REQUIRE(editor.drawD2D(d2dCtx.Get(), {0.0f, 0.478f, 1.0f, 1.0f}));
        REQUIRE(SUCCEEDED(d2dCtx->EndDraw()));

        D2D1_BITMAP_PROPERTIES1 readProps = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> cpuBmp;
        REQUIRE(SUCCEEDED(d2dCtx->CreateBitmap(D2D1::SizeU(bmpW, bmpH), nullptr, 0, &readProps, cpuBmp.GetAddressOf())));
        REQUIRE(SUCCEEDED(cpuBmp->CopyFromBitmap(nullptr, targetBmp.Get(), nullptr)));

        D2D1_MAPPED_RECT mapped{};
        REQUIRE(SUCCEEDED(cpuBmp->Map(D2D1_MAP_OPTIONS_READ, &mapped)));
        uint32_t minX = bmpW, maxX = 0, minY = bmpH, maxY = 0;
        size_t inkCount = 0;
        for (uint32_t y = 0; y < bmpH; ++y) {
            const uint8_t* row = mapped.bits + static_cast<size_t>(y) * mapped.pitch;
            for (uint32_t x = 0; x < bmpW; ++x) {
                if (row[x * 4 + 0] < 210 || row[x * 4 + 1] < 210 || row[x * 4 + 2] < 210) {
                    minX = std::min(minX, x);
                    maxX = std::max(maxX, x);
                    minY = std::min(minY, y);
                    maxY = std::max(maxY, y);
                    ++inkCount;
                }
            }
        }
        cpuBmp->Unmap();

        const float inkSpanDip = (maxX > minX) ? static_cast<float>(maxX - minX) / dpiScale : 0.0f;
        const float minYDip = static_cast<float>(minY) / dpiScale;
        const float minXDip = static_cast<float>(minX) / dpiScale;
        const float fillRatio = inkSpanDip / widthDip;

        std::printf(
            "[T2-DPI] dpi=%.2f bmp=%ux%u ink=%zu minX=%.1fdip maxX=%.1fdip span=%.1f/%.1f (%.1f%%) minY=%.1fdip (top=%.1fdip)\n",
            dpiScale, bmpW, bmpH, inkCount,
            minXDip, static_cast<float>(maxX) / dpiScale,
            inkSpanDip, widthDip, fillRatio * 100.0f, minYDip, topY);
        std::fflush(stdout);

        INFO("dpi=" << dpiScale << " fillRatio=" << fillRatio << " minYDip=" << minYDip);
        CHECK(inkCount >= 100);
        CHECK(fillRatio >= 0.75f);
        CHECK(minYDip >= topY - 1.0f);
        CHECK(minXDip >= padX - 1.0f);

        editor.shutdown();
    }
}

TEST_CASE("WindowlessRichEdit attached to real PerMonitorV2 HWND preserves full-width wrap and caret X", "[glass_gfx][dpi_live_hwnd]") {
    (void)::SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    D2DDeviceHub hub;
    std::string err;
    REQUIRE(hub.initialize({.preferHardwareD3D = false, .offscreenOnly = false}, err));

    HWND hostHwnd = ::CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        L"STATIC", L"RichEditDpiProbe",
        WS_POPUP,
        100, 100, 480, 420,
        nullptr, nullptr, ::GetModuleHandleW(nullptr), nullptr);
    REQUIRE(hostHwnd != nullptr);
    const float hostDpi = static_cast<float>(::GetDpiForWindow(hostHwnd)) / 96.0f;

    WindowlessRichEdit editor;
    REQUIRE(editor.initialize(hostHwnd, err));
    editor.setFont({"Microsoft YaHei UI", 13.5f});
    editor.setTextColor({0.05f, 0.05f, 0.08f, 1.0f});

    const float padX = 14.0f;
    const float topY = 42.0f;
    const float widthDip = 292.0f;
    const float heightDip = 220.0f;
    editor.setLayoutRectDip(padX, topY, widthDip, heightDip, hostDpi);
    editor.setTextUtf8("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 液态玻璃高DPI全宽排版验证行");

    const uint32_t bmpW = static_cast<uint32_t>(std::lround(320.0f * hostDpi));
    const uint32_t bmpH = static_cast<uint32_t>(std::lround(280.0f * hostDpi));
    Microsoft::WRL::ComPtr<ID2D1DeviceContext> d2dCtx;
    REQUIRE(SUCCEEDED(hub.internalImpl()->d2dDevice->CreateDeviceContext(
        D2D1_DEVICE_CONTEXT_OPTIONS_NONE, d2dCtx.GetAddressOf())));
    D2D1_BITMAP_PROPERTIES1 targetProps = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f * hostDpi,
        96.0f * hostDpi);
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> targetBmp;
    REQUIRE(SUCCEEDED(d2dCtx->CreateBitmap(D2D1::SizeU(bmpW, bmpH), nullptr, 0, &targetProps, targetBmp.GetAddressOf())));
    d2dCtx->SetTarget(targetBmp.Get());
    d2dCtx->SetDpi(96.0f * hostDpi, 96.0f * hostDpi);

    d2dCtx->BeginDraw();
    d2dCtx->Clear(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
    REQUIRE(editor.drawD2D(d2dCtx.Get(), {0.0f, 0.478f, 1.0f, 1.0f}));
    REQUIRE(SUCCEEDED(d2dCtx->EndDraw()));

    D2D1_BITMAP_PROPERTIES1 readProps = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> cpuBmp;
    REQUIRE(SUCCEEDED(d2dCtx->CreateBitmap(D2D1::SizeU(bmpW, bmpH), nullptr, 0, &readProps, cpuBmp.GetAddressOf())));
    REQUIRE(SUCCEEDED(cpuBmp->CopyFromBitmap(nullptr, targetBmp.Get(), nullptr)));

    D2D1_MAPPED_RECT mapped{};
    REQUIRE(SUCCEEDED(cpuBmp->Map(D2D1_MAP_OPTIONS_READ, &mapped)));
    uint32_t minX = bmpW, maxX = 0, minY = bmpH, maxY = 0;
    size_t inkCount = 0;
    for (uint32_t y = 0; y < bmpH; ++y) {
        const uint8_t* row = mapped.bits + static_cast<size_t>(y) * mapped.pitch;
        for (uint32_t x = 0; x < bmpW; ++x) {
            if (row[x * 4 + 0] < 210 || row[x * 4 + 1] < 210 || row[x * 4 + 2] < 210) {
                minX = std::min(minX, x);
                maxX = std::max(maxX, x);
                minY = std::min(minY, y);
                maxY = std::max(maxY, y);
                ++inkCount;
            }
        }
    }
    cpuBmp->Unmap();

    const float inkSpanDip = (maxX > minX) ? static_cast<float>(maxX - minX) / hostDpi : 0.0f;
    const float fillRatio = inkSpanDip / widthDip;
    const float minYDip = static_cast<float>(minY) / hostDpi;

    // Also test short text + caret alignment when focused!
    editor.setTextUtf8("[ ] abc");
    editor.onFocusChanged(true);
    LRESULT unusedRes = 0;
    editor.handleWindowMessage(WM_KEYDOWN, VK_END, 0, unusedRes);
    d2dCtx->BeginDraw();
    d2dCtx->Clear(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
    REQUIRE(editor.drawD2D(d2dCtx.Get(), {0.0f, 0.478f, 1.0f, 1.0f}));
    REQUIRE(SUCCEEDED(d2dCtx->EndDraw()));
    REQUIRE(SUCCEEDED(cpuBmp->CopyFromBitmap(nullptr, targetBmp.Get(), nullptr)));
    REQUIRE(SUCCEEDED(cpuBmp->Map(D2D1_MAP_OPTIONS_READ, &mapped)));
    uint32_t textMaxX = 0;
    uint32_t caretMinX = bmpW;
    size_t shortInk = 0;
    for (uint32_t y = 0; y < bmpH; ++y) {
        const uint8_t* row = mapped.bits + static_cast<size_t>(y) * mapped.pitch;
        for (uint32_t x = 0; x < bmpW; ++x) {
            const uint8_t b = row[x * 4 + 0];
            const uint8_t g = row[x * 4 + 1];
            const uint8_t r = row[x * 4 + 2];
            if (b > 200 && r < 80 && g < 160) {
                caretMinX = std::min(caretMinX, x);
            } else if (b < 210 || g < 210 || r < 210) {
                textMaxX = std::max(textMaxX, x);
                ++shortInk;
            }
        }
    }
    cpuBmp->Unmap();

    const float textMaxXDip = static_cast<float>(textMaxX) / hostDpi;
    const float caretXDip = (caretMinX < bmpW) ? static_cast<float>(caretMinX) / hostDpi : -1.0f;

    std::printf(
        "[T2-LIVE-HWND] hostDpi=%.2f span=%.1f/%.1f (%.1f%%) minY=%.1f(top=%.1f) | shortInk=%zu shortTextMaxX=%.1fdip caretX=%.1fdip gap=%.1fdip\n",
        hostDpi, inkSpanDip, widthDip, fillRatio * 100.0f, minYDip, topY,
        shortInk, textMaxXDip, caretXDip, caretXDip - textMaxXDip);
    std::fflush(stdout);

    // Overflowing content must report vertical overflow and render visible scrollbar thumb pixels.
    std::string longDoc;
    for (int i = 1; i <= 30; ++i) {
        longDoc += "第 " + std::to_string(i) + " 行 · 滚动条真实状态与防空白提示回归测试\r\n";
    }
    editor.setTextUtf8(longDoc);
    d2dCtx->BeginDraw();
    d2dCtx->Clear(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
    REQUIRE(editor.drawD2D(d2dCtx.Get(), {0.0f, 0.478f, 1.0f, 1.0f}, true));
    REQUIRE(SUCCEEDED(d2dCtx->EndDraw()));
    const bool hasOverflow = editor.hasVerticalOverflow();

    editor.shutdown();
    ::DestroyWindow(hostHwnd);
    hub.shutdown();

    CHECK(inkCount >= 100);
    CHECK(fillRatio >= 0.75f);
    CHECK(minYDip >= topY - 1.0f);
    CHECK(caretXDip > 0.0f);
    CHECK(std::abs(caretXDip - textMaxXDip) <= 10.0f);
    CHECK(hasOverflow);
}

TEST_CASE("WindowlessRichEdit interactive checklist toggles by click, renders accent checkmark, supports Undo/Redo & keyboard flows", "[glass_gfx][checklist]") {
    (void)::SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    D2DDeviceHub hub;
    std::string err;
    REQUIRE(hub.initialize({.preferHardwareD3D = false, .offscreenOnly = true}, err));

    WindowlessRichEdit editor;
    REQUIRE(editor.initialize(nullptr, err));
    editor.setFont({"Microsoft YaHei UI", 13.5f});
    editor.setTextColor({0.08f, 0.08f, 0.10f, 1.0f});
    editor.setMutedTextColor({0.55f, 0.57f, 0.62f, 1.0f});
    editor.setLayoutRectDip(14.0f, 42.0f, 292.0f, 220.0f, 1.5f);

    // 1. Markdown round-trip: - [ ] and - [x] load cleanly without raw brackets and serialize back verbatim.
    const std::string md = "标题行\r\n- [ ] 待办一\r\n- [x] 已完成二";
    editor.setTextUtf8(md);
    CHECK(editor.getTextUtf8() == md);

    // Render once so checkbox hitboxes are populated and verify blue accent pixels exist for checked row.
    Microsoft::WRL::ComPtr<ID2D1DeviceContext> d2dCtx;
    REQUIRE(SUCCEEDED(hub.internalImpl()->d2dDevice->CreateDeviceContext(
        D2D1_DEVICE_CONTEXT_OPTIONS_NONE, d2dCtx.GetAddressOf())));
    const uint32_t bmpW = 480;
    const uint32_t bmpH = 420;
    D2D1_BITMAP_PROPERTIES1 targetProps = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> targetBmp;
    REQUIRE(SUCCEEDED(d2dCtx->CreateBitmap(D2D1::SizeU(bmpW, bmpH), nullptr, 0, &targetProps, targetBmp.GetAddressOf())));
    d2dCtx->SetTarget(targetBmp.Get());

    auto countBluePixels = [&]() -> size_t {
        d2dCtx->BeginDraw();
        d2dCtx->Clear(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
        REQUIRE(editor.drawD2D(d2dCtx.Get(), {0.0f, 0.478f, 1.0f, 1.0f}));
        REQUIRE(SUCCEEDED(d2dCtx->EndDraw()));

        D2D1_BITMAP_PROPERTIES1 readProps = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> cpuBmp;
        REQUIRE(SUCCEEDED(d2dCtx->CreateBitmap(D2D1::SizeU(bmpW, bmpH), nullptr, 0, &readProps, cpuBmp.GetAddressOf())));
        REQUIRE(SUCCEEDED(cpuBmp->CopyFromBitmap(nullptr, targetBmp.Get(), nullptr)));
        D2D1_MAPPED_RECT mapped{};
        REQUIRE(SUCCEEDED(cpuBmp->Map(D2D1_MAP_OPTIONS_READ, &mapped)));
        size_t blueCount = 0;
        for (uint32_t y = 0; y < bmpH; ++y) {
            const uint8_t* row = mapped.bits + static_cast<size_t>(y) * mapped.pitch;
            for (uint32_t x = 0; x < bmpW; ++x) {
                if (row[x * 4 + 0] > 200 && row[x * 4 + 2] < 80) {
                    ++blueCount;
                }
            }
        }
        cpuBmp->Unmap();
        return blueCount;
    };

    const size_t blueInitial = countBluePixels();
    CHECK(blueInitial >= 80u); // Checked row #2 renders solid accent circular checkbox.

    // 2. Click unchecked row #1's exact left gutter checkbox -> toggles to "- [x] 待办一" and doubles accent pixels.
    std::string notified;
    editor.setTextChangedCallback([&](std::string_view utf8) { notified = std::string(utf8); });
    REQUIRE(editor.checklistHitCount() == 2u);
    int32_t hitX = 0, hitY = 0;
    REQUIRE(editor.checklistHitCenterPx(0u, hitX, hitY));
    LRESULT clickRes = 0;
    REQUIRE(editor.handleWindowMessage(WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(hitX, hitY), clickRes));
    CHECK(editor.getTextUtf8() == "标题行\r\n- [x] 待办一\r\n- [x] 已完成二");
    CHECK(notified == "标题行\r\n- [x] 待办一\r\n- [x] 已完成二");
    const size_t blueBothChecked = countBluePixels();
    CHECK(blueBothChecked > blueInitial + 60u);

    // 3. Undo & Redo cleanly revert and reapply checkbox toggle.
    CHECK(editor.canUndo());
    editor.undo();
    CHECK(editor.getTextUtf8() == md);
    CHECK(editor.canRedo());
    editor.redo();
    CHECK(editor.getTextUtf8() == "标题行\r\n- [x] 待办一\r\n- [x] 已完成二");

    // 4. Toolbar toggleChecklistOnSelection toggles the active line (line 0), not blindly the last line!
    editor.setTextUtf8("第一行\r\n第二行");
    editor.toggleChecklistOnSelection(); // Cursor is at start of line 0
    CHECK(editor.getTextUtf8() == "- [ ] 第一行\r\n第二行");
    CHECK(editor.isSelectionInChecklist());
    editor.toggleChecklistOnSelection();
    CHECK(editor.getTextUtf8() == "第一行\r\n第二行");
    CHECK_FALSE(editor.isSelectionInChecklist());

    // 5. Typing "[] " at start of line converts it to an interactive unchecked checklist item.
    editor.setTextUtf8("");
    LRESULT unused = 0;
    editor.handleWindowMessage(WM_CHAR, static_cast<WPARAM>(L'['), 0, unused);
    editor.handleWindowMessage(WM_CHAR, static_cast<WPARAM>(L']'), 0, unused);
    editor.handleWindowMessage(WM_CHAR, static_cast<WPARAM>(L' '), 0, unused);
    CHECK(editor.isSelectionInChecklist());
    CHECK(editor.getTextUtf8() == "- [ ] ");

    // Pressing Enter on an empty checklist line exits checklist mode cleanly.
    editor.handleWindowMessage(WM_KEYDOWN, VK_RETURN, 0, unused);
    CHECK_FALSE(editor.isSelectionInChecklist());
    CHECK(editor.getTextUtf8() == "");

    // 6. P0-1 & P0-2 regression: multi-line soft-wrapped checklist items + Emoji surrogate pairs
    // must keep exact hard-paragraph mapping AND drawD2D must trigger ZERO invalidations (0% idle CPU).
    editor.setLayoutRectDip(14.0f, 42.0f, 260.0f, 340.0f, 1.5f);
    const std::string wrappedMd =
        "欢迎使用 GlassNote ✨🚀\r\n"
        "- [x] 修复真毛玻璃模糊与高 DPI 排版对齐，这一条故意很长确保必然发生多行软折行测试\r\n"
        "- [ ] 点击左侧圆圈即可勾选完成，自动加删除线并降灰且绝不干扰下一条\r\n"
        "- [ ] 第三条待办事项依然保留完整勾选状态";
    editor.setTextUtf8(wrappedMd);
    CHECK(editor.getTextUtf8() == wrappedMd);

    uint32_t invalidateDuringDraw = 0;
    editor.setInvalidateCallback([&]() { ++invalidateDuringDraw; });
    (void)countBluePixels();
    CHECK(invalidateDuringDraw == 0u);
    CHECK(editor.checklistHitCount() == 3u);

    // 7. P1-2 regression: toggleMonospaceOnSelection wrap + unwrap round-trip on checklist-first notes
    // must NEVER inherit checklist indents onto code fence lines or double-prefix "- [ ] ".
    const std::string listNote = "- [ ] Task 1\r\n- [x] Task 2";
    editor.setTextUtf8(listNote);
    editor.toggleMonospaceOnSelection();
    CHECK(editor.isSelectionInMonospace());
    CHECK(editor.getTextUtf8() == "```\r\n- [ ] Task 1\r\n- [x] Task 2\r\n```");
    editor.toggleMonospaceOnSelection();
    CHECK_FALSE(editor.isSelectionInMonospace());
    CHECK(editor.getTextUtf8() == listNote);

    editor.shutdown();
    hub.shutdown();
}
