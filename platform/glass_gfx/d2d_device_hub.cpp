#include "glass_gfx/d2d_device_hub_internal.h"
#include "glass_gfx/overlay_renderer_internal.h"

#include "liquid_glass_ps.h"
#include "liquid_glass_vs.h"

#include <DispatcherQueue.h>
#include <roapi.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <utility>

namespace gn::gfx {

namespace {

struct alignas(16) GlassShaderConstants {
    float sizeAndDpi[4];
    float cursorAndFlags[4];
    float tintFill[4];
    float safetyVeil[4];
    float fresnelTopLeft[4];
    float fresnelBottomRight[4];
    float outerHairline[4];
    float cursorSheen[4];
    float dragHandlePill[4];
    float extra[4];
};
static_assert(sizeof(GlassShaderConstants) % 16 == 0, "HLSL cbuffer must be 16-byte aligned");

void copyRgba(float dst[4], const RgbaF& src) noexcept {
    dst[0] = src.r;
    dst[1] = src.g;
    dst[2] = src.b;
    dst[3] = src.a;
}

[[nodiscard]] std::string hrMessage(const char* step, HRESULT hr) {
    char buf[64]{};
    std::snprintf(buf, sizeof(buf), "%s failed (HRESULT=0x%08X)", step, static_cast<unsigned>(hr));
    return std::string(buf);
}

[[nodiscard]] bool probeHostBackdropSupport() noexcept {
    HMODULE coreMsg = ::GetModuleHandleW(L"CoreMessaging.dll");
    bool loadedHere = false;
    if (coreMsg == nullptr) {
        coreMsg = ::LoadLibraryW(L"CoreMessaging.dll");
        loadedHere = (coreMsg != nullptr);
    }
    const bool hasDispatcher = coreMsg != nullptr
        && ::GetProcAddress(coreMsg, "CreateDispatcherQueueController") != nullptr;
    if (loadedHere && coreMsg != nullptr) {
        ::FreeLibrary(coreMsg);
    }
    return hasDispatcher;
}

} // namespace

uint64_t D2DDeviceHub::Impl::registerDeviceLostListener(
    std::function<void()> onBeforeReset,
    std::function<void()> onAfterReset) {
    const uint64_t id = nextListenerId++;
    deviceLostListeners.push_back({id, std::move(onBeforeReset), std::move(onAfterReset)});
    return id;
}

void D2DDeviceHub::Impl::unregisterDeviceLostListener(uint64_t id) noexcept {
    std::erase_if(deviceLostListeners, [id](const auto& entry) { return entry.id == id; });
}

void D2DDeviceHub::Impl::releaseGpuDevicesOnly() noexcept {
    initialized = false;
    caps = {};
    noCullRasterState.Reset();
    replaceBlendState.Reset();
    glassConstantBuffer.Reset();
    glassPs.Reset();
    glassVs.Reset();
    dcompDevice.Reset();
    dwriteFactory.Reset();
    d2dDevice.Reset();
    d2dFactory.Reset();
    dxgiFactory.Reset();
    dxgiDevice.Reset();
    d3dContext.Reset();
    d3dDevice.Reset();
}

bool D2DDeviceHub::Impl::createGpuDevices(std::string& error) {
    releaseGpuDevicesOnly();

    constexpr UINT createFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    constexpr D3D_FEATURE_LEVEL featureLevels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0,
    };

    HRESULT hr = E_FAIL;
    bool usedWarp = false;
    if (options.preferHardwareD3D) {
        hr = ::D3D11CreateDevice(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, createFlags,
            featureLevels, static_cast<UINT>(std::size(featureLevels)),
            D3D11_SDK_VERSION, d3dDevice.GetAddressOf(), nullptr, d3dContext.GetAddressOf());
    }
    if (FAILED(hr)) {
        usedWarp = true;
        hr = ::D3D11CreateDevice(
            nullptr, D3D_DRIVER_TYPE_WARP, nullptr, createFlags,
            featureLevels, static_cast<UINT>(std::size(featureLevels)),
            D3D11_SDK_VERSION, d3dDevice.GetAddressOf(), nullptr, d3dContext.GetAddressOf());
    }
    if (FAILED(hr)) {
        error = hrMessage("D3D11CreateDevice", hr);
        releaseGpuDevicesOnly();
        return false;
    }

    if (FAILED(hr = d3dDevice.As(&dxgiDevice))) {
        error = hrMessage("QueryInterface(IDXGIDevice)", hr);
        releaseGpuDevicesOnly();
        return false;
    }

    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    hr = dxgiDevice->GetAdapter(adapter.GetAddressOf());
    if (SUCCEEDED(hr) && adapter) {
        hr = adapter->GetParent(IID_PPV_ARGS(dxgiFactory.GetAddressOf()));
    }
    if (FAILED(hr)) {
        error = hrMessage("GetParent(IDXGIFactory2)", hr);
        releaseGpuDevicesOnly();
        return false;
    }

    D2D1_FACTORY_OPTIONS d2dOpts{};
    hr = ::D2D1CreateFactory(
        D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory3), &d2dOpts,
        reinterpret_cast<void**>(d2dFactory.GetAddressOf()));
    if (FAILED(hr)) {
        error = hrMessage("D2D1CreateFactory", hr);
        releaseGpuDevicesOnly();
        return false;
    }

    Microsoft::WRL::ComPtr<ID2D1Device> baseD2DDevice;
    hr = d2dFactory->CreateDevice(dxgiDevice.Get(), baseD2DDevice.GetAddressOf());
    if (FAILED(hr) || FAILED(hr = baseD2DDevice.As(&d2dDevice))) {
        error = hrMessage("CreateDevice(ID2D1Device2)", hr);
        releaseGpuDevicesOnly();
        return false;
    }

    hr = ::DWriteCreateFactory(
        DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory3),
        reinterpret_cast<IUnknown**>(dwriteFactory.GetAddressOf()));
    if (FAILED(hr)) {
        error = hrMessage("DWriteCreateFactory", hr);
        releaseGpuDevicesOnly();
        return false;
    }

    if (FAILED(hr = d3dDevice->CreateVertexShader(
            kLiquidGlassVsBytecode, sizeof(kLiquidGlassVsBytecode), nullptr, glassVs.GetAddressOf()))
        || FAILED(hr = d3dDevice->CreatePixelShader(
            kLiquidGlassPsBytecode, sizeof(kLiquidGlassPsBytecode), nullptr, glassPs.GetAddressOf()))) {
        error = hrMessage("CreateShader(liquid_glass)", hr);
        releaseGpuDevicesOnly();
        return false;
    }

    D3D11_BUFFER_DESC cbDesc{};
    cbDesc.ByteWidth = sizeof(GlassShaderConstants);
    cbDesc.Usage = D3D11_USAGE_DYNAMIC;
    cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(hr = d3dDevice->CreateBuffer(&cbDesc, nullptr, glassConstantBuffer.GetAddressOf()))) {
        error = hrMessage("CreateBuffer(GlassShaderConstants)", hr);
        releaseGpuDevicesOnly();
        return false;
    }

    D3D11_BLEND_DESC blendDesc{};
    blendDesc.RenderTarget[0].BlendEnable = FALSE;
    blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    D3D11_RASTERIZER_DESC rastDesc{};
    rastDesc.FillMode = D3D11_FILL_SOLID;
    rastDesc.CullMode = D3D11_CULL_NONE;
    rastDesc.DepthClipEnable = FALSE;
    if (FAILED(hr = d3dDevice->CreateBlendState(&blendDesc, replaceBlendState.GetAddressOf()))
        || FAILED(hr = d3dDevice->CreateRasterizerState(&rastDesc, noCullRasterState.GetAddressOf()))) {
        error = hrMessage("CreatePipelineState", hr);
        releaseGpuDevicesOnly();
        return false;
    }

    bool dcompOk = false;
    if (!options.offscreenOnly) {
        hr = ::DCompositionCreateDevice3(dxgiDevice.Get(), IID_PPV_ARGS(dcompDevice.GetAddressOf()));
        dcompOk = SUCCEEDED(hr);
    }

    caps.d3dHardware = !usedWarp;
    caps.warpMode = usedWarp;
    caps.directComposition = dcompOk;
    caps.hostBackdropBrush = !options.offscreenOnly && probeHostBackdropSupport();
    initialized = true;
    error.clear();
    return true;
}

bool D2DDeviceHub::Impl::drawGlassSurface(
    ID3D11RenderTargetView* targetRtv,
    const GlassFrameInput& frame) const noexcept {
    if (!initialized || targetRtv == nullptr || frame.widthPx <= 0 || frame.heightPx <= 0) {
        return false;
    }

    GlassShaderConstants cb{};
    cb.sizeAndDpi[0] = static_cast<float>(frame.widthPx);
    cb.sizeAndDpi[1] = static_cast<float>(frame.heightPx);
    cb.sizeAndDpi[2] = std::clamp(frame.dpiScale, 0.5f, 5.0f);
    cb.sizeAndDpi[3] = std::max(0.0f, frame.style.cornerRadiusDip);

    cb.cursorAndFlags[0] = frame.cursorDipX;
    cb.cursorAndFlags[1] = frame.cursorDipY;
    cb.cursorAndFlags[2] = std::max(1.0f, frame.style.cursorSheenRadiusDip);
    cb.cursorAndFlags[3] = frame.cursorHovering ? 1.0f : 0.0f;

    copyRgba(cb.tintFill, frame.style.tintFill);
    copyRgba(cb.safetyVeil, frame.style.safetyVeil);
    copyRgba(cb.fresnelTopLeft, frame.style.fresnelTopLeft);
    copyRgba(cb.fresnelBottomRight, frame.style.fresnelBottomRight);
    copyRgba(cb.outerHairline, frame.style.outerHairline);
    copyRgba(cb.cursorSheen, frame.style.cursorSheen);
    copyRgba(cb.dragHandlePill, frame.style.dragHandlePill);

    cb.extra[0] = frame.applyOpacityInShader ? std::clamp(frame.style.surfaceOpacity, 0.0f, 1.0f) : 1.0f;
    cb.extra[1] = (frame.style.tier == BackdropTier::HighContrastSolid) ? 1.0f : 0.0f;
    cb.extra[2] = frame.showTopDragHint ? 1.0f : 0.0f;
    cb.extra[3] = frame.style.dark ? 1.0f : 0.0f;

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(d3dContext->Map(glassConstantBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        return false;
    }
    std::memcpy(mapped.pData, &cb, sizeof(cb));
    d3dContext->Unmap(glassConstantBuffer.Get(), 0);

    const float clearColor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    d3dContext->ClearRenderTargetView(targetRtv, clearColor);

    D3D11_VIEWPORT vp{
        0.0f, 0.0f, static_cast<float>(frame.widthPx), static_cast<float>(frame.heightPx), 0.0f, 1.0f,
    };
    ID3D11RenderTargetView* rtvs[1] = {targetRtv};
    ID3D11Buffer* cbs[1] = {glassConstantBuffer.Get()};
    const float blendFactor[4] = {0.0f, 0.0f, 0.0f, 0.0f};

    d3dContext->OMSetRenderTargets(1, rtvs, nullptr);
    d3dContext->OMSetBlendState(replaceBlendState.Get(), blendFactor, 0xFFFFFFFFu);
    d3dContext->RSSetState(noCullRasterState.Get());
    d3dContext->RSSetViewports(1, &vp);
    d3dContext->IASetInputLayout(nullptr);
    d3dContext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    d3dContext->VSSetShader(glassVs.Get(), nullptr, 0);
    d3dContext->PSSetShader(glassPs.Get(), nullptr, 0);
    d3dContext->PSSetConstantBuffers(0, 1, cbs);
    d3dContext->Draw(3, 0);

    ID3D11RenderTargetView* nullRtv[1] = {nullptr};
    d3dContext->OMSetRenderTargets(1, nullRtv, nullptr);
    return true;
}

D2DDeviceHub::D2DDeviceHub() : impl_(std::make_unique<Impl>()) {}
D2DDeviceHub::~D2DDeviceHub() { shutdown(); }

bool D2DDeviceHub::initialize(const DeviceHubOptions& options, std::string& error) {
    shutdown();
    impl_->options = options;
    impl_->oleInit = std::make_unique<platform::win32::ScopedOleInit>();
    return impl_->createGpuDevices(error);
}

void D2DDeviceHub::shutdown() noexcept {
    if (!impl_) {
        return;
    }
    // Notify any still-attached listeners to release GPU/WinRT resources before teardown.
    const auto listeners = impl_->deviceLostListeners;
    for (const auto& entry : listeners) {
        if (entry.onBeforeReset) {
            entry.onBeforeReset();
        }
    }
    impl_->deviceLostListeners.clear();
    impl_->releaseGpuDevicesOnly();

    if (impl_->dispatcherQueueController) {
        Microsoft::WRL::ComPtr<ABI::Windows::Foundation::IAsyncAction> shutdownAction;
        (void)impl_->dispatcherQueueController->ShutdownQueueAsync(shutdownAction.GetAddressOf());
        impl_->dispatcherQueueController.Reset();
    }
    if (impl_->roInitialized) {
        ::RoUninitialize();
        impl_->roInitialized = false;
    }
    impl_->oleInit.reset();
}

bool D2DDeviceHub::isInitialized() const noexcept { return impl_ && impl_->initialized; }
BackdropCapabilities D2DDeviceHub::capabilities() const noexcept {
    return impl_ ? impl_->caps : BackdropCapabilities{};
}
bool D2DDeviceHub::isWarp() const noexcept { return impl_ && impl_->caps.warpMode; }

bool D2DDeviceHub::handleDeviceLost(std::string& error) {
    if (!impl_ || impl_->handlingDeviceLost) {
        return false;
    }
    impl_->handlingDeviceLost = true;

    // 1. Release all attached windows' SwapChains/DComp visuals BEFORE rebuilding shared devices.
    //    Keep OLE, WinRT RoInitialize, and DispatcherQueueController alive across the reset!
    const auto beforeSnapshot = impl_->deviceLostListeners;
    for (const auto& entry : beforeSnapshot) {
        if (entry.onBeforeReset) {
            entry.onBeforeReset();
        }
    }

    // 2. Rebuild D3D11 / D2D1 / DWrite / DComp devices cleanly.
    const bool ok = impl_->createGpuDevices(error);

    // 3. Re-bind all still-registered windows to the rebuilt shared device hub.
    if (ok) {
        const auto afterSnapshot = impl_->deviceLostListeners;
        for (const auto& entry : afterSnapshot) {
            if (entry.onAfterReset) {
                entry.onAfterReset();
            }
        }
    }

    impl_->handlingDeviceLost = false;
    return ok;
}

OffscreenRenderResult D2DDeviceHub::renderOffscreenGlass(const GlassFrameInput& frame) const {
    return renderOffscreenGlassWithOverlay(frame, {});
}

OffscreenRenderResult D2DDeviceHub::renderOffscreenGlassWithOverlay(
    const GlassFrameInput& frame,
    const OverlayDrawList& overlay) const {
    OffscreenRenderResult res{};
    if (!isInitialized()) {
        res.error = "D2DDeviceHub not initialized";
        return res;
    }
    if (frame.widthPx <= 0 || frame.heightPx <= 0 || frame.widthPx > 8192 || frame.heightPx > 8192) {
        res.error = "Invalid offscreen frame dimensions";
        return res;
    }

    D3D11_TEXTURE2D_DESC texDesc{};
    texDesc.Width = static_cast<UINT>(frame.widthPx);
    texDesc.Height = static_cast<UINT>(frame.heightPx);
    texDesc.MipLevels = 1;
    texDesc.ArraySize = 1;
    texDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    texDesc.SampleDesc.Count = 1;
    texDesc.Usage = D3D11_USAGE_DEFAULT;
    texDesc.BindFlags = D3D11_BIND_RENDER_TARGET;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> renderTex;
    HRESULT hr = impl_->d3dDevice->CreateTexture2D(&texDesc, nullptr, renderTex.GetAddressOf());
    if (FAILED(hr)) {
        res.error = hrMessage("CreateTexture2D(offscreen)", hr);
        return res;
    }
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv;
    hr = impl_->d3dDevice->CreateRenderTargetView(renderTex.Get(), nullptr, rtv.GetAddressOf());
    if (FAILED(hr)) {
        res.error = hrMessage("CreateRenderTargetView(offscreen)", hr);
        return res;
    }

    const auto t0 = std::chrono::steady_clock::now();
    if (!impl_->drawGlassSurface(rtv.Get(), frame)) {
        res.error = "drawGlassSurface failed";
        return res;
    }

    if (!overlay.empty()) {
        Microsoft::WRL::ComPtr<IDXGISurface> dxgiSurface;
        Microsoft::WRL::ComPtr<ID2D1DeviceContext> d2dCtx;
        Microsoft::WRL::ComPtr<ID2D1Bitmap1> targetBmp;
        if (FAILED(hr = renderTex.As(&dxgiSurface))
            || FAILED(hr = impl_->d2dDevice->CreateDeviceContext(
                D2D1_DEVICE_CONTEXT_OPTIONS_NONE, d2dCtx.GetAddressOf()))) {
            res.error = hrMessage("CreateOverlayD2DContext", hr);
            return res;
        }
        const D2D1_BITMAP_PROPERTIES1 bmpProps = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        if (FAILED(hr = d2dCtx->CreateBitmapFromDxgiSurface(dxgiSurface.Get(), &bmpProps, targetBmp.GetAddressOf()))) {
            res.error = hrMessage("CreateBitmapFromDxgiSurface", hr);
            return res;
        }
        d2dCtx->SetTarget(targetBmp.Get());
        d2dCtx->SetUnitMode(D2D1_UNIT_MODE_PIXELS);
        d2dCtx->BeginDraw();
        OverlayRenderer overlayRenderer;
        overlayRenderer.draw(
            d2dCtx.Get(), impl_->d2dFactory.Get(), impl_->dwriteFactory.Get(), overlay, frame.dpiScale);
        if (FAILED(hr = d2dCtx->EndDraw())) {
            res.error = hrMessage("OverlayD2D::EndDraw", hr);
            return res;
        }
    }

    impl_->d3dContext->Flush();
    const auto t1 = std::chrono::steady_clock::now();
    res.renderDurationMs = std::chrono::duration<double, std::milli>(t1 - t0).count();

    D3D11_TEXTURE2D_DESC stagingDesc = texDesc;
    stagingDesc.Usage = D3D11_USAGE_STAGING;
    stagingDesc.BindFlags = 0;
    stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> stagingTex;
    hr = impl_->d3dDevice->CreateTexture2D(&stagingDesc, nullptr, stagingTex.GetAddressOf());
    if (FAILED(hr)) {
        res.error = hrMessage("CreateTexture2D(staging)", hr);
        return res;
    }
    impl_->d3dContext->CopyResource(stagingTex.Get(), renderTex.Get());

    D3D11_MAPPED_SUBRESOURCE mapped{};
    hr = impl_->d3dContext->Map(stagingTex.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr)) {
        res.error = hrMessage("Map(staging)", hr);
        return res;
    }

    const size_t rowBytes = static_cast<size_t>(frame.widthPx) * 4u;
    res.bgraPixels.resize(rowBytes * static_cast<size_t>(frame.heightPx));
    const auto* srcBytes = static_cast<const uint8_t*>(mapped.pData);
    for (int32_t y = 0; y < frame.heightPx; ++y) {
        std::memcpy(
            res.bgraPixels.data() + static_cast<size_t>(y) * rowBytes,
            srcBytes + static_cast<size_t>(y) * mapped.RowPitch,
            rowBytes);
    }
    impl_->d3dContext->Unmap(stagingTex.Get(), 0);

    res.widthPx = frame.widthPx;
    res.heightPx = frame.heightPx;
    res.ok = true;
    return res;
}

} // namespace gn::gfx
