#include "glass_gfx/dcomp_backdrop_internal.h"

#include "domain/note_types.h"
#include "glass_gfx/dcomp_effects_internal.h"

#include <dwmapi.h>
#include <roapi.h>
#include <windows.foundation.h>
#include <windows.ui.composition.desktop.h>
#include <windows.ui.composition.h>
#include <windows.ui.composition.interop.h>
#include <wrl/wrappers/corewrappers.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace gn::gfx {

namespace {

using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HStringReference;

namespace WUC = ABI::Windows::UI::Composition;
namespace WUCD = ABI::Windows::UI::Composition::Desktop;

constexpr int32_t kMaxSwapChainDimPx = 8192;

template <typename T>
void closeAndResetWinRt(ComPtr<T>& ptr) noexcept {
    if (!ptr) {
        return;
    }
    ComPtr<ABI::Windows::Foundation::IClosable> closable;
    if (SUCCEEDED(ptr.As(&closable)) && closable) {
        (void)closable->Close();
    }
    ptr.Reset();
}

} // namespace

struct DCompBackdrop::Impl {
    D2DDeviceHub::Impl* hub = nullptr;
    HWND hwnd = nullptr;
    int32_t widthPx = 0;
    int32_t heightPx = 0;
    float dpiScale = 1.0f;
    float cornerRadiusDip = 20.0f;
    float currentBlurDip = -1.0f;
    float currentBlurDpi = -1.0f;
    float currentSaturation = -1.0f;
    BackdropTier tier = BackdropTier::FrostedFallback;
    bool usingWinRtComposition = false;
    bool hasHostBackdrop = false;
    bool blurEffectActive = false;
    HRESULT lastBlurHr = S_OK;
    const char* lastBlurFailedStep = nullptr;

    ComPtr<IDXGISwapChain1> swapChain;
    ComPtr<ID3D11RenderTargetView> backBufferRtv;
    ComPtr<ID2D1DeviceContext> d2dContext;
    ComPtr<ID2D1Bitmap1> d2dTargetBitmap;

    ComPtr<WUC::ICompositor> compositor;
    ComPtr<WUCD::IDesktopWindowTarget> desktopTarget;
    ComPtr<WUC::IContainerVisual> rootVisual;
    ComPtr<WUC::ISpriteVisual> backdropVisual;
    ComPtr<WUC::ISpriteVisual> foregroundVisual;
    ComPtr<WUC::ICompositionBrush> hostBackdropBrush;
    ComPtr<WUC::ICompositionEffectFactory> backdropEffectFactory;
    ComPtr<WUC::ICompositionSurface> foregroundSurface;

    ComPtr<IDCompositionTarget> classicTarget;
    ComPtr<IDCompositionVisual2> classicVisual;

    HRESULT bindSwapChainTargets(std::string& error) {
        d2dTargetBitmap.Reset();
        backBufferRtv.Reset();
        if (d2dContext) {
            d2dContext->SetTarget(nullptr);
        }

        ComPtr<ID3D11Texture2D> backBuffer;
        HRESULT hr = swapChain->GetBuffer(0, IID_PPV_ARGS(backBuffer.GetAddressOf()));
        if (FAILED(hr)) {
            error = "IDXGISwapChain1::GetBuffer failed";
            return hr;
        }
        hr = hub->d3dDevice->CreateRenderTargetView(
            backBuffer.Get(), nullptr, backBufferRtv.GetAddressOf());
        if (FAILED(hr)) {
            error = "CreateRenderTargetView(swapchain) failed";
            return hr;
        }

        ComPtr<IDXGISurface> dxgiSurface;
        hr = swapChain->GetBuffer(0, IID_PPV_ARGS(dxgiSurface.GetAddressOf()));
        if (FAILED(hr)) {
            error = "IDXGISwapChain1::GetBuffer(IDXGISurface) failed";
            return hr;
        }

        const D2D1_BITMAP_PROPERTIES1 bmpProps = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f * dpiScale,
            96.0f * dpiScale);

        hr = d2dContext->CreateBitmapFromDxgiSurface(
            dxgiSurface.Get(), &bmpProps, d2dTargetBitmap.GetAddressOf());
        if (FAILED(hr)) {
            error = "CreateBitmapFromDxgiSurface failed";
            return hr;
        }
        d2dContext->SetTarget(d2dTargetBitmap.Get());
        d2dContext->SetDpi(96.0f * dpiScale, 96.0f * dpiScale);
        return S_OK;
    }

    void updateWinRtBackdropBrush(const GlassSurfaceStyle& style) noexcept {
        if (!usingWinRtComposition || !backdropVisual || !compositor) {
            return;
        }
        ComPtr<WUC::IVisual> bgVis;
        if (FAILED(backdropVisual.As(&bgVis))) {
            return;
        }
        const bool wantLiveBackdrop = (style.tier == BackdropTier::DirectComposition) && hasHostBackdrop;
        bgVis->put_IsVisible(wantLiveBackdrop ? TRUE : FALSE);
        if (!wantLiveBackdrop) {
            return;
        }
        if (std::fabs(currentBlurDip - style.backdropBlurDip) < 0.05f
            && std::fabs(currentBlurDpi - dpiScale) < 1e-3f
            && std::fabs(currentSaturation - style.backdropSaturation) < 0.01f) {
            return;
        }

        const auto effect = detail::createHostBackdropEffectBrush(
            compositor.Get(), hostBackdropBrush.Get(),
            style.backdropBlurDip, dpiScale, style.backdropSaturation);
        blurEffectActive = effect.blurActive;
        lastBlurHr = effect.failureHr;
        lastBlurFailedStep = effect.failedStep;
        if (effect.blurActive && effect.brush) {
            backdropEffectFactory = effect.factory;
            backdropVisual->put_Brush(effect.brush.Get());
            bgVis->put_IsVisible(TRUE);
            currentBlurDip = style.backdropBlurDip;
            currentBlurDpi = dpiScale;
            currentSaturation = style.backdropSaturation;
        } else {
            // Never show raw unblurred hostBrush disguised as frosted glass.
            backdropEffectFactory.Reset();
            backdropVisual->put_Brush(nullptr);
            bgVis->put_IsVisible(FALSE);
            currentBlurDip = -1.0f;
            currentBlurDpi = -1.0f;
            currentSaturation = -1.0f;
        }
    }

    void updateWinRtVisualSizesAndClip() noexcept {
        if (!usingWinRtComposition || !compositor) {
            return;
        }
        const ABI::Windows::Foundation::Numerics::Vector2 sz{
            static_cast<float>(widthPx),
            static_cast<float>(heightPx),
        };
        if (backdropVisual) {
            ComPtr<WUC::IVisual> v;
            if (SUCCEEDED(backdropVisual.As(&v))) {
                v->put_Size(sz);
            }
        }
        if (foregroundVisual) {
            ComPtr<WUC::IVisual> v;
            if (SUCCEEDED(foregroundVisual.As(&v))) {
                v->put_Size(sz);
            }
        }
        if (backdropVisual && hub && hub->d2dFactory) {
            auto clip = detail::createSquircleGeometricClip(
                compositor.Get(), hub->d2dFactory.Get(), widthPx, heightPx, dpiScale, cornerRadiusDip);
            ComPtr<WUC::IVisual> bgVis;
            if (SUCCEEDED(backdropVisual.As(&bgVis))) {
                // Reset clip to nullptr on failure rather than leaving a stale mismatched-size clip.
                bgVis->put_Clip(clip.Get());
            }
        }
    }

    bool tryInitWinRtComposition(const GlassSurfaceStyle& style) noexcept {
        if (!hub || !detail::ensureHubDispatcherQueue(*hub)) {
            return false;
        }

        // Enable Win11 DWM host backdrop sampling BEFORE creating the DesktopWindowTarget & HostBackdropBrush!
        // Without DWMWA_USE_HOSTBACKDROPBRUSH (17), Win11 DWM returns opaque black for CreateHostBackdropBrush().
        const BOOL useHostBackdrop = TRUE;
        (void)::DwmSetWindowAttribute(
            hwnd, 17u /* DWMWA_USE_HOSTBACKDROPBRUSH */, &useHostBackdrop, sizeof(useHostBackdrop));

        ComPtr<IInspectable> insp;
        if (FAILED(::RoActivateInstance(
                HStringReference(RuntimeClass_Windows_UI_Composition_Compositor).Get(),
                insp.GetAddressOf()))
            || FAILED(insp.As(&compositor))) {
            return false;
        }

        ComPtr<WUCD::ICompositorDesktopInterop> desktopInterop;
        ComPtr<WUC::ICompositionTarget> compTarget;
        ComPtr<WUC::IVisual> rootAsVisual;
        if (FAILED(compositor.As(&desktopInterop))
            || FAILED(desktopInterop->CreateDesktopWindowTarget(hwnd, FALSE, desktopTarget.GetAddressOf()))
            || FAILED(compositor->CreateContainerVisual(rootVisual.GetAddressOf()))
            || FAILED(desktopTarget.As(&compTarget))
            || FAILED(rootVisual.As(&rootAsVisual))
            || FAILED(compTarget->put_Root(rootAsVisual.Get()))) {
            return false;
        }

        ComPtr<WUC::ICompositor3> comp3;
        ComPtr<WUC::ICompositionBackdropBrush> hostBrush;
        if (SUCCEEDED(compositor.As(&comp3))
            && SUCCEEDED(comp3->CreateHostBackdropBrush(hostBrush.GetAddressOf()))
            && SUCCEEDED(hostBrush.As(&hostBackdropBrush))) {
            hasHostBackdrop = true;
        }

        ComPtr<WUC::ICompositorInterop> compInterop;
        ComPtr<WUC::ICompositionSurfaceBrush> surfaceBrush;
        ComPtr<WUC::ICompositionBrush> fgBrush;
        ComPtr<WUC::IVisualCollection> children;
        ComPtr<WUC::IVisual> bgVis;
        ComPtr<WUC::IVisual> fgVis;
        if (FAILED(compositor->CreateSpriteVisual(backdropVisual.GetAddressOf()))
            || FAILED(compositor->CreateSpriteVisual(foregroundVisual.GetAddressOf()))
            || FAILED(compositor.As(&compInterop))
            || FAILED(compInterop->CreateCompositionSurfaceForSwapChain(
                swapChain.Get(), foregroundSurface.GetAddressOf()))
            || FAILED(compositor->CreateSurfaceBrushWithSurface(
                foregroundSurface.Get(), surfaceBrush.GetAddressOf()))
            || FAILED(surfaceBrush.As(&fgBrush))
            || FAILED(foregroundVisual->put_Brush(fgBrush.Get()))
            || FAILED(rootVisual->get_Children(children.GetAddressOf()))
            || FAILED(backdropVisual.As(&bgVis))
            || FAILED(foregroundVisual.As(&fgVis))
            || FAILED(children->InsertAtBottom(bgVis.Get()))
            || FAILED(children->InsertAtTop(fgVis.Get()))) {
            return false;
        }

        usingWinRtComposition = true;
        updateWinRtVisualSizesAndClip();
        updateWinRtBackdropBrush(style);
        // Keep rootVisual at 1.0f so DWM never blends (1 - opacity) * RAW_UNBLURRED_DESKTOP
        // on top of the blurred HostBackdropBrush or opaque context menus.
        rootAsVisual->put_Opacity(1.0f);
        fgVis->put_Opacity(std::clamp(
            style.surfaceOpacity, domain::limits::kMinOpacity, domain::limits::kMaxOpacity));
        return true;
    }

    bool initClassicDCompFallback(std::string& error) {
        if (!hub || !hub->dcompDevice) {
            error = "Neither Windows.UI.Composition nor IDCompositionDesktopDevice available";
            return false;
        }
        if (FAILED(hub->dcompDevice->CreateTargetForHwnd(hwnd, FALSE, classicTarget.GetAddressOf()))
            || FAILED(hub->dcompDevice->CreateVisual(classicVisual.GetAddressOf()))
            || FAILED(classicVisual->SetContent(swapChain.Get()))
            || FAILED(classicTarget->SetRoot(classicVisual.Get()))
            || FAILED(hub->dcompDevice->Commit())) {
            error = "Classic DirectComposition initialization failed";
            return false;
        }
        return true;
    }
};

DCompBackdrop::DCompBackdrop() : impl_(std::make_unique<Impl>()) {}
DCompBackdrop::~DCompBackdrop() { shutdown(); }

bool DCompBackdrop::initialize(
    D2DDeviceHub& hub,
    HWND hwnd,
    int32_t widthPx,
    int32_t heightPx,
    float dpiScale,
    const GlassSurfaceStyle& style,
    std::string& error) {
    shutdown();
    if (!hub.isInitialized() || hwnd == nullptr || widthPx <= 0 || heightPx <= 0) {
        error = "Invalid arguments for DCompBackdrop::initialize";
        return false;
    }

    impl_->hub = hub.internalImpl();
    impl_->hwnd = hwnd;
    impl_->widthPx = std::clamp(widthPx, 1, kMaxSwapChainDimPx);
    impl_->heightPx = std::clamp(heightPx, 1, kMaxSwapChainDimPx);
    impl_->dpiScale = std::clamp(dpiScale, 0.5f, 5.0f);
    impl_->cornerRadiusDip = style.cornerRadiusDip;
    impl_->tier = style.tier;

    if (FAILED(impl_->hub->d2dDevice->CreateDeviceContext(
            D2D1_DEVICE_CONTEXT_OPTIONS_NONE, impl_->d2dContext.GetAddressOf()))) {
        error = "ID2D1Device::CreateDeviceContext failed";
        shutdown();
        return false;
    }

    DXGI_SWAP_CHAIN_DESC1 scDesc{};
    scDesc.Width = static_cast<UINT>(impl_->widthPx);
    scDesc.Height = static_cast<UINT>(impl_->heightPx);
    scDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    scDesc.SampleDesc.Count = 1;
    scDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scDesc.BufferCount = 2;
    scDesc.Scaling = DXGI_SCALING_STRETCH;
    scDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    scDesc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;

    if (FAILED(impl_->hub->dxgiFactory->CreateSwapChainForComposition(
            impl_->hub->d3dDevice.Get(), &scDesc, nullptr, impl_->swapChain.GetAddressOf()))) {
        error = "CreateSwapChainForComposition failed";
        shutdown();
        return false;
    }
    if (FAILED(impl_->bindSwapChainTargets(error))) {
        shutdown();
        return false;
    }

    if (impl_->tryInitWinRtComposition(style)) {
        // Request native Win11 hardware drop shadow on rounded glass windows (gracefully ignored on older OS).
        const DWORD cornerPref = (style.cornerRadiusDip >= 10.0f) ? 2u /* DWMWCP_ROUND */ : 3u /* DWMWCP_ROUNDSMALL */;
        (void)::DwmSetWindowAttribute(hwnd, 33u /* DWMWA_WINDOW_CORNER_PREFERENCE */, &cornerPref, sizeof(cornerPref));
        impl_->tier = (style.tier == BackdropTier::DirectComposition && impl_->hasHostBackdrop && impl_->blurEffectActive)
            ? BackdropTier::DirectComposition
            : (style.tier == BackdropTier::HighContrastSolid
                ? BackdropTier::HighContrastSolid
                : BackdropTier::FrostedFallback);
        return true;
    }

    if (impl_->desktopTarget) {
        ComPtr<WUC::ICompositionTarget> compTarget;
        if (SUCCEEDED(impl_->desktopTarget.As(&compTarget)) && compTarget) {
            (void)compTarget->put_Root(nullptr);
        }
    }
    closeAndResetWinRt(impl_->foregroundSurface);
    closeAndResetWinRt(impl_->backdropEffectFactory);
    closeAndResetWinRt(impl_->hostBackdropBrush);
    closeAndResetWinRt(impl_->foregroundVisual);
    closeAndResetWinRt(impl_->backdropVisual);
    closeAndResetWinRt(impl_->rootVisual);
    closeAndResetWinRt(impl_->desktopTarget);
    closeAndResetWinRt(impl_->compositor);
    impl_->usingWinRtComposition = false;
    impl_->hasHostBackdrop = false;

    if (!impl_->initClassicDCompFallback(error)) {
        shutdown();
        return false;
    }
    impl_->tier = (style.tier == BackdropTier::HighContrastSolid)
        ? BackdropTier::HighContrastSolid
        : BackdropTier::FrostedFallback;
    return true;
}

void DCompBackdrop::shutdown() noexcept {
    if (!impl_) {
        return;
    }
    if (impl_->d2dContext) {
        impl_->d2dContext->SetTarget(nullptr);
    }
    impl_->d2dTargetBitmap.Reset();
    impl_->backBufferRtv.Reset();
    impl_->d2dContext.Reset();
    if (impl_->classicTarget) {
        (void)impl_->classicTarget->SetRoot(nullptr);
    }
    impl_->classicVisual.Reset();
    impl_->classicTarget.Reset();
    if (impl_->desktopTarget) {
        ComPtr<WUC::ICompositionTarget> compTarget;
        if (SUCCEEDED(impl_->desktopTarget.As(&compTarget)) && compTarget) {
            (void)compTarget->put_Root(nullptr);
        }
    }
    closeAndResetWinRt(impl_->foregroundSurface);
    closeAndResetWinRt(impl_->backdropEffectFactory);
    closeAndResetWinRt(impl_->hostBackdropBrush);
    closeAndResetWinRt(impl_->foregroundVisual);
    closeAndResetWinRt(impl_->backdropVisual);
    closeAndResetWinRt(impl_->rootVisual);
    closeAndResetWinRt(impl_->desktopTarget);
    closeAndResetWinRt(impl_->compositor);
    impl_->swapChain.Reset();
    impl_->usingWinRtComposition = false;
    impl_->hasHostBackdrop = false;
    impl_->blurEffectActive = false;
    impl_->lastBlurHr = S_OK;
    impl_->lastBlurFailedStep = nullptr;
    impl_->tier = BackdropTier::HighContrastSolid;
    impl_->currentBlurDip = -1.0f;
    impl_->currentBlurDpi = -1.0f;
    impl_->currentSaturation = -1.0f;
    impl_->hub = nullptr;
    impl_->hwnd = nullptr;
}

HRESULT DCompBackdrop::resize(
    int32_t widthPx,
    int32_t heightPx,
    float dpiScale,
    float cornerRadiusDip,
    std::string& error) {
    if (!impl_ || !impl_->swapChain || widthPx <= 0 || heightPx <= 0) {
        return E_INVALIDARG;
    }
    const int32_t safeW = std::clamp(widthPx, 1, kMaxSwapChainDimPx);
    const int32_t safeH = std::clamp(heightPx, 1, kMaxSwapChainDimPx);
    const float safeDpi = std::clamp(dpiScale, 0.5f, 5.0f);

    if (safeW == impl_->widthPx && safeH == impl_->heightPx
        && std::fabs(safeDpi - impl_->dpiScale) < 1e-3f
        && std::fabs(cornerRadiusDip - impl_->cornerRadiusDip) < 1e-2f) {
        return S_OK;
    }

    impl_->widthPx = safeW;
    impl_->heightPx = safeH;
    impl_->dpiScale = safeDpi;
    impl_->cornerRadiusDip = cornerRadiusDip;

    if (impl_->d2dContext) {
        impl_->d2dContext->SetTarget(nullptr);
    }
    impl_->d2dTargetBitmap.Reset();
    impl_->backBufferRtv.Reset();

    HRESULT hr = impl_->swapChain->ResizeBuffers(
        0, static_cast<UINT>(safeW), static_cast<UINT>(safeH), DXGI_FORMAT_UNKNOWN, 0);
    if (FAILED(hr)) {
        error = "IDXGISwapChain1::ResizeBuffers failed";
        return hr;
    }
    hr = impl_->bindSwapChainTargets(error);
    if (FAILED(hr)) {
        return hr;
    }
    impl_->updateWinRtVisualSizesAndClip();
    if (impl_->classicVisual && impl_->hub && impl_->hub->dcompDevice) {
        impl_->hub->dcompDevice->Commit();
    }
    return S_OK;
}

void DCompBackdrop::updateStyle(const GlassSurfaceStyle& style, float dpiScale) noexcept {
    if (!impl_) {
        return;
    }
    const float safeDpi = std::clamp(dpiScale, 0.5f, 5.0f);
    const bool cornerOrDpiChanged = std::fabs(impl_->cornerRadiusDip - style.cornerRadiusDip) > 1e-2f
        || std::fabs(impl_->dpiScale - safeDpi) > 1e-3f;
    impl_->cornerRadiusDip = style.cornerRadiusDip;
    impl_->dpiScale = safeDpi;
    if (cornerOrDpiChanged) {
        impl_->updateWinRtVisualSizesAndClip();
        if (impl_->hwnd != nullptr && impl_->usingWinRtComposition) {
            const DWORD cornerPref = (style.cornerRadiusDip >= 10.0f) ? 2u : 3u;
            (void)::DwmSetWindowAttribute(impl_->hwnd, 33u, &cornerPref, sizeof(cornerPref));
        }
    }
    impl_->updateWinRtBackdropBrush(style);
    setOpacity(style.surfaceOpacity);
    impl_->tier = (style.tier == BackdropTier::DirectComposition && impl_->hasHostBackdrop && impl_->blurEffectActive)
        ? BackdropTier::DirectComposition
        : (style.tier == BackdropTier::HighContrastSolid
            ? BackdropTier::HighContrastSolid
            : BackdropTier::FrostedFallback);
}

void DCompBackdrop::setOpacity(float opacity) noexcept {
    if (!impl_) {
        return;
    }
    const float clamped = std::clamp(
        opacity, domain::limits::kMinOpacity, domain::limits::kMaxOpacity);
    if (impl_->usingWinRtComposition && impl_->rootVisual && impl_->foregroundVisual) {
        ComPtr<WUC::IVisual> rootAsVisual;
        if (SUCCEEDED(impl_->rootVisual.As(&rootAsVisual))) {
            rootAsVisual->put_Opacity(1.0f);
        }
        ComPtr<WUC::IVisual> fgAsVisual;
        if (SUCCEEDED(impl_->foregroundVisual.As(&fgAsVisual))) {
            fgAsVisual->put_Opacity(clamped);
        }
    }
}

BackdropTier DCompBackdrop::activeTier() const noexcept {
    return impl_ ? impl_->tier : BackdropTier::HighContrastSolid;
}
bool DCompBackdrop::isUsingHostBackdrop() const noexcept {
    return impl_ && impl_->usingWinRtComposition && impl_->hasHostBackdrop
        && impl_->blurEffectActive && impl_->tier == BackdropTier::DirectComposition;
}
bool DCompBackdrop::hasActiveBlurEffect() const noexcept {
    return impl_ && impl_->usingWinRtComposition && impl_->hasHostBackdrop && impl_->blurEffectActive;
}
std::string DCompBackdrop::backdropDiagnostic() const {
    if (!impl_) {
        return "uninitialized";
    }
    int loadStatusInt = -1;
    HRESULT extHr = S_OK;
    if (impl_->backdropEffectFactory) {
        WUC::CompositionEffectFactoryLoadStatus st = WUC::CompositionEffectFactoryLoadStatus_Other;
        (void)impl_->backdropEffectFactory->get_LoadStatus(&st);
        (void)impl_->backdropEffectFactory->get_ExtendedError(&extHr);
        loadStatusInt = static_cast<int>(st);
    }
    char buf[200]{};
    std::snprintf(
        buf,
        sizeof(buf),
        "winrt=%d host=%d blur=%d loadStatus=%d extHr=0x%08X step=%s hr=0x%08X",
        impl_->usingWinRtComposition ? 1 : 0,
        impl_->hasHostBackdrop ? 1 : 0,
        impl_->blurEffectActive ? 1 : 0,
        loadStatusInt,
        static_cast<unsigned>(extHr),
        impl_->lastBlurFailedStep != nullptr ? impl_->lastBlurFailedStep : "none",
        static_cast<unsigned>(impl_->lastBlurHr));
    return std::string(buf);
}
bool DCompBackdrop::handlesOpacityInCompositor() const noexcept {
    return impl_ && impl_->usingWinRtComposition && impl_->rootVisual != nullptr;
}
IDXGISwapChain1* DCompBackdrop::swapChain() const noexcept {
    return impl_ ? impl_->swapChain.Get() : nullptr;
}
ID3D11RenderTargetView* DCompBackdrop::backBufferRtv() const noexcept {
    return impl_ ? impl_->backBufferRtv.Get() : nullptr;
}
ID2D1DeviceContext* DCompBackdrop::d2dContext() const noexcept {
    return impl_ ? impl_->d2dContext.Get() : nullptr;
}

HRESULT DCompBackdrop::presentAndCommit() noexcept {
    if (!impl_ || !impl_->swapChain) {
        return E_FAIL;
    }
    const HRESULT hr = impl_->swapChain->Present(0, 0);
    if (SUCCEEDED(hr) && impl_->classicVisual && impl_->hub && impl_->hub->dcompDevice) {
        impl_->hub->dcompDevice->Commit();
    }
    return hr;
}

} // namespace gn::gfx
