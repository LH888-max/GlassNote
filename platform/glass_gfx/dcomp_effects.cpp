#include "glass_gfx/dcomp_effects_internal.h"

#include <DispatcherQueue.h>
#include <d2d1effects_2.h>
#include <roapi.h>
#include <windows.foundation.h>
#include <windows.graphics.effects.interop.h>
#include <windows.graphics.interop.h>
#include <windows.ui.composition.effects.h>
#include <wrl/implements.h>
#include <wrl/wrappers/corewrappers.h>

#include <algorithm>
#include <cwchar>
#include <utility>

namespace gn::gfx::detail {

namespace {

using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Make;
using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;
using Microsoft::WRL::WinRtClassicComMix;
using Microsoft::WRL::Wrappers::HStringReference;

namespace WUC = ABI::Windows::UI::Composition;
namespace WGE = ABI::Windows::Graphics::Effects;
namespace WG = ABI::Windows::Graphics;
namespace WF = ABI::Windows::Foundation;

using CreateDispatcherQueueControllerFn = HRESULT(WINAPI*)(
    DispatcherQueueOptions,
    ABI::Windows::System::IDispatcherQueueController**);

ComPtr<WF::IPropertyValueStatics> getPropertyValueStatics() noexcept {
    ComPtr<WF::IPropertyValueStatics> statics;
    ::RoGetActivationFactory(
        HStringReference(RuntimeClass_Windows_Foundation_PropertyValue).Get(),
        IID_PPV_ARGS(statics.GetAddressOf()));
    return statics;
}

class D2DGeometrySource final
    : public RuntimeClass<
          RuntimeClassFlags<WinRtClassicComMix>,
          WG::IGeometrySource2D,
          WG::IGeometrySource2DInterop> {
public:
    explicit D2DGeometrySource(ComPtr<ID2D1Geometry> geom) noexcept
        : geometry_(std::move(geom)) {}

    IFACEMETHODIMP GetGeometry(ID2D1Geometry** value) override {
        if (value == nullptr) {
            return E_POINTER;
        }
        *value = nullptr;
        return geometry_ ? geometry_.CopyTo(value) : E_FAIL;
    }

    IFACEMETHODIMP TryGetGeometryUsingFactory(ID2D1Factory*, ID2D1Geometry** value) override {
        return GetGeometry(value);
    }

private:
    ComPtr<ID2D1Geometry> geometry_;
};

class ColorMatrixSaturationNode final
    : public RuntimeClass<
          RuntimeClassFlags<WinRtClassicComMix>,
          WGE::IGraphicsEffect,
          WGE::IGraphicsEffectSource,
          WGE::IGraphicsEffectD2D1Interop> {
public:
    ColorMatrixSaturationNode(ComPtr<WGE::IGraphicsEffectSource> source, float saturation) noexcept
        : source_(std::move(source)), saturation_(std::clamp(saturation, 0.0f, 2.0f)) {}

    IFACEMETHODIMP get_Name(HSTRING* name) override {
        return HStringReference(L"GlassColorMatrix").CopyTo(name);
    }
    IFACEMETHODIMP put_Name(HSTRING) override { return S_OK; }

    IFACEMETHODIMP GetEffectId(GUID* id) override {
        if (id == nullptr) {
            return E_POINTER;
        }
        *id = CLSID_D2D1ColorMatrix;
        return S_OK;
    }

    IFACEMETHODIMP GetNamedPropertyMapping(
        LPCWSTR, UINT*, WGE::GRAPHICS_EFFECT_PROPERTY_MAPPING*) override {
        return E_INVALIDARG;
    }

    IFACEMETHODIMP GetPropertyCount(UINT* count) override {
        if (count == nullptr) {
            return E_POINTER;
        }
        *count = 3;
        return S_OK;
    }

    IFACEMETHODIMP GetProperty(UINT index, WF::IPropertyValue** value) override {
        if (value == nullptr) {
            return E_POINTER;
        }
        *value = nullptr;
        auto statics = getPropertyValueStatics();
        if (!statics) {
            return E_FAIL;
        }
        ComPtr<IInspectable> insp;
        HRESULT hr = E_INVALIDARG;
        if (index == D2D1_COLORMATRIX_PROP_COLOR_MATRIX) {
            const float s = saturation_;
            const float t = 1.0f - s;
            constexpr float kRw = 0.2126f;
            constexpr float kGw = 0.7152f;
            constexpr float kBw = 0.0722f;
            float m[20] = {
                t * kRw + s, t * kRw,     t * kRw,     0.0f,
                t * kGw,     t * kGw + s, t * kGw,     0.0f,
                t * kBw,     t * kBw,     t * kBw + s, 0.0f,
                0.0f,        0.0f,        0.0f,        1.0f,
                0.0f,        0.0f,        0.0f,        0.0f,
            };
            hr = statics->CreateSingleArray(20u, m, insp.GetAddressOf());
        } else if (index == D2D1_COLORMATRIX_PROP_ALPHA_MODE) {
            hr = statics->CreateUInt32(D2D1_COLORMATRIX_ALPHA_MODE_PREMULTIPLIED, insp.GetAddressOf());
        } else if (index == D2D1_COLORMATRIX_PROP_CLAMP_OUTPUT) {
            hr = statics->CreateBoolean(TRUE, insp.GetAddressOf());
        }
        return SUCCEEDED(hr) ? insp.CopyTo(value) : hr;
    }

    IFACEMETHODIMP GetSourceCount(UINT* count) override {
        if (count == nullptr) {
            return E_POINTER;
        }
        *count = 1;
        return S_OK;
    }

    IFACEMETHODIMP GetSource(UINT index, WGE::IGraphicsEffectSource** source) override {
        if (source == nullptr) {
            return E_POINTER;
        }
        *source = nullptr;
        return (index == 0 && source_) ? source_.CopyTo(source) : E_INVALIDARG;
    }

private:
    ComPtr<WGE::IGraphicsEffectSource> source_;
    float saturation_ = 1.35f;
};

class GaussianBlurEffectNode final
    : public RuntimeClass<
          RuntimeClassFlags<WinRtClassicComMix>,
          WGE::IGraphicsEffect,
          WGE::IGraphicsEffectSource,
          WGE::IGraphicsEffectD2D1Interop> {
public:
    GaussianBlurEffectNode(ComPtr<WGE::IGraphicsEffectSource> source, float blurStdDev) noexcept
        : source_(std::move(source)), blurStdDev_(blurStdDev) {}

    IFACEMETHODIMP get_Name(HSTRING* name) override {
        return HStringReference(L"GlassBlur").CopyTo(name);
    }
    IFACEMETHODIMP put_Name(HSTRING) override { return S_OK; }

    IFACEMETHODIMP GetEffectId(GUID* id) override {
        if (id == nullptr) {
            return E_POINTER;
        }
        *id = CLSID_D2D1GaussianBlur;
        return S_OK;
    }

    IFACEMETHODIMP GetNamedPropertyMapping(
        LPCWSTR name, UINT* index, WGE::GRAPHICS_EFFECT_PROPERTY_MAPPING* mapping) override {
        if (index == nullptr || mapping == nullptr) {
            return E_POINTER;
        }
        if (name != nullptr && std::wcscmp(name, L"BlurAmount") == 0) {
            *index = D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION;
            *mapping = WGE::GRAPHICS_EFFECT_PROPERTY_MAPPING_DIRECT;
            return S_OK;
        }
        return E_INVALIDARG;
    }

    IFACEMETHODIMP GetPropertyCount(UINT* count) override {
        if (count == nullptr) {
            return E_POINTER;
        }
        *count = 3;
        return S_OK;
    }

    IFACEMETHODIMP GetProperty(UINT index, WF::IPropertyValue** value) override {
        if (value == nullptr) {
            return E_POINTER;
        }
        *value = nullptr;
        auto statics = getPropertyValueStatics();
        if (!statics) {
            return E_FAIL;
        }
        ComPtr<IInspectable> insp;
        HRESULT hr = E_INVALIDARG;
        if (index == D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION) {
            hr = statics->CreateSingle(blurStdDev_, insp.GetAddressOf());
        } else if (index == D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION) {
            hr = statics->CreateUInt32(D2D1_GAUSSIANBLUR_OPTIMIZATION_BALANCED, insp.GetAddressOf());
        } else if (index == D2D1_GAUSSIANBLUR_PROP_BORDER_MODE) {
            hr = statics->CreateUInt32(D2D1_BORDER_MODE_HARD, insp.GetAddressOf());
        }
        return SUCCEEDED(hr) ? insp.CopyTo(value) : hr;
    }

    IFACEMETHODIMP GetSourceCount(UINT* count) override {
        if (count == nullptr) {
            return E_POINTER;
        }
        *count = 1;
        return S_OK;
    }

    IFACEMETHODIMP GetSource(UINT index, WGE::IGraphicsEffectSource** source) override {
        if (source == nullptr) {
            return E_POINTER;
        }
        *source = nullptr;
        return (index == 0 && source_) ? source_.CopyTo(source) : E_INVALIDARG;
    }

private:
    ComPtr<WGE::IGraphicsEffectSource> source_;
    float blurStdDev_ = 9.0f;
};

ComPtr<ID2D1PathGeometry> buildSquirclePathPx(
    ID2D1Factory3* factory,
    int32_t widthPx,
    int32_t heightPx,
    float dpiScale,
    float cornerRadiusDip) noexcept {
    if (factory == nullptr || widthPx <= 0 || heightPx <= 0) {
        return nullptr;
    }
    const float safeDpi = std::clamp(dpiScale, 0.5f, 5.0f);
    const auto pts = sampleSquirclePerimeterDip(
        static_cast<float>(widthPx) / safeDpi,
        static_cast<float>(heightPx) / safeDpi,
        cornerRadiusDip,
        16);
    if (pts.size() < 3) {
        return nullptr;
    }

    ComPtr<ID2D1PathGeometry> path;
    if (FAILED(factory->CreatePathGeometry(path.GetAddressOf()))) {
        return nullptr;
    }
    ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(path->Open(sink.GetAddressOf()))) {
        return nullptr;
    }

    sink->BeginFigure(
        D2D1::Point2F(pts[0].x * safeDpi, pts[0].y * safeDpi),
        D2D1_FIGURE_BEGIN_FILLED);
    for (size_t i = 1; i < pts.size(); ++i) {
        sink->AddLine(D2D1::Point2F(pts[i].x * safeDpi, pts[i].y * safeDpi));
    }
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    return SUCCEEDED(sink->Close()) ? path : nullptr;
}

} // namespace

bool ensureHubDispatcherQueue(D2DDeviceHub::Impl& hub) noexcept {
    if (!hub.roInitialized) {
        const HRESULT roHr = ::RoInitialize(RO_INIT_SINGLETHREADED);
        if (SUCCEEDED(roHr)) {
            hub.roInitialized = true;
        } else if (roHr != RPC_E_CHANGED_MODE) {
            return false;
        }
    }
    if (hub.dispatcherQueueController) {
        return true;
    }
    static const CreateDispatcherQueueControllerFn fn = []() noexcept -> CreateDispatcherQueueControllerFn {
        HMODULE mod = ::LoadLibraryW(L"CoreMessaging.dll");
        if (mod == nullptr) {
            return nullptr;
        }
        return reinterpret_cast<CreateDispatcherQueueControllerFn>(
            ::GetProcAddress(mod, "CreateDispatcherQueueController"));
    }();
    if (fn == nullptr) {
        return false;
    }

    DispatcherQueueOptions opts{};
    opts.dwSize = sizeof(opts);
    opts.threadType = DQTYPE_THREAD_CURRENT;
    opts.apartmentType = DQTAT_COM_NONE;
    const HRESULT hr = fn(opts, hub.dispatcherQueueController.GetAddressOf());
    return SUCCEEDED(hr) || hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);
}

HostBackdropEffectResult createHostBackdropEffectBrush(
    WUC::ICompositor* compositor,
    WUC::ICompositionBrush* hostBrush,
    float blurDip,
    float dpiScale,
    float saturation) noexcept {
    HostBackdropEffectResult out{};
    if (compositor == nullptr || hostBrush == nullptr) {
        out.failureHr = E_INVALIDARG;
        out.failedStep = "null_args";
        return out;
    }

    ComPtr<WUC::ICompositionEffectSourceParameterFactory> srcParamFactory;
    HRESULT hr = ::RoGetActivationFactory(
        HStringReference(RuntimeClass_Windows_UI_Composition_CompositionEffectSourceParameter).Get(),
        IID_PPV_ARGS(srcParamFactory.GetAddressOf()));
    if (FAILED(hr)) {
        out.failureHr = hr;
        out.failedStep = "RoGetActivationFactory(SourceParameter)";
        return out;
    }

    ComPtr<WUC::ICompositionEffectSourceParameter> srcParam;
    ComPtr<WGE::IGraphicsEffectSource> paramAsSource;
    hr = srcParamFactory->Create(HStringReference(L"backdrop").Get(), srcParam.GetAddressOf());
    if (FAILED(hr) || FAILED(hr = srcParam.As(&paramAsSource))) {
        out.failureHr = hr;
        out.failedStep = "CreateSourceParameter";
        return out;
    }

    auto tryBuildEffect = [&](WGE::IGraphicsEffect* rootEffect, const char* label) -> HostBackdropEffectResult {
        HostBackdropEffectResult attempt{};
        ComPtr<WUC::ICompositionEffectFactory> effectFactory;
        ComPtr<WUC::ICompositionEffectBrush> effectBrush;
        HRESULT hr = compositor->CreateEffectFactory(rootEffect, effectFactory.GetAddressOf());
        if (FAILED(hr) || !effectFactory) {
            attempt.failureHr = FAILED(hr) ? hr : E_FAIL;
            attempt.failedStep = label;
            return attempt;
        }
        WUC::CompositionEffectFactoryLoadStatus loadStatus =
            WUC::CompositionEffectFactoryLoadStatus_Other;
        HRESULT extHr = S_OK;
        (void)effectFactory->get_LoadStatus(&loadStatus);
        (void)effectFactory->get_ExtendedError(&extHr);
        // CreateEffectFactory compiles shaders asynchronously on DWM, so Pending + S_OK is valid;
        // any non-Success/non-Pending status or failed ExtendedError must be rejected.
        const bool statusOk = (loadStatus == WUC::CompositionEffectFactoryLoadStatus_Success
            || loadStatus == WUC::CompositionEffectFactoryLoadStatus_Pending);
        if (!statusOk || FAILED(extHr)) {
            attempt.failureHr = FAILED(extHr) ? extHr : E_FAIL;
            attempt.failedStep = label;
            return attempt;
        }
        hr = effectFactory->CreateBrush(effectBrush.GetAddressOf());
        if (FAILED(hr) || !effectBrush) {
            attempt.failureHr = FAILED(hr) ? hr : E_FAIL;
            attempt.failedStep = "CreateBrush";
            return attempt;
        }
        hr = effectBrush->SetSourceParameter(HStringReference(L"backdrop").Get(), hostBrush);
        if (FAILED(hr)) {
            attempt.failureHr = hr;
            attempt.failedStep = "SetSourceParameter";
            return attempt;
        }
        hr = effectBrush.As(&attempt.brush);
        if (FAILED(hr) || !attempt.brush) {
            attempt.failureHr = FAILED(hr) ? hr : E_FAIL;
            attempt.failedStep = "QI(ICompositionBrush)";
            return attempt;
        }
        attempt.factory = effectFactory;
        attempt.blurActive = true;
        return attempt;
    };

    // Scale blur sigma by DPI so perceived glass frost matches across 100%/150%/200% displays.
    const float safeDpi = std::clamp(dpiScale, 0.5f, 5.0f);
    const float blurSigma = std::clamp(blurDip * safeDpi * 0.45f, 2.0f, 48.0f);

    // Primary graph: HostBackdrop -> ColorMatrix (vibrancy boost > 1.0) -> GaussianBlur.
    auto satNode = Make<ColorMatrixSaturationNode>(paramAsSource, saturation);
    ComPtr<WGE::IGraphicsEffectSource> satAsSource;
    if (satNode && SUCCEEDED(satNode.As(&satAsSource))) {
        auto blurNode = Make<GaussianBlurEffectNode>(satAsSource, blurSigma);
        ComPtr<WGE::IGraphicsEffect> blurAsEffect;
        if (blurNode && SUCCEEDED(blurNode.As(&blurAsEffect))) {
            auto primary = tryBuildEffect(blurAsEffect.Get(), "EffectFactory(ColorMatrix+Blur)");
            if (primary.blurActive) {
                return primary;
            }
            out = std::move(primary);
        }
    }

    // Fallback graph: HostBackdrop -> GaussianBlur directly (still guarantees real blur!).
    auto blurOnly = Make<GaussianBlurEffectNode>(paramAsSource, blurSigma);
    ComPtr<WGE::IGraphicsEffect> blurOnlyEffect;
    if (blurOnly && SUCCEEDED(blurOnly.As(&blurOnlyEffect))) {
        auto fallback = tryBuildEffect(blurOnlyEffect.Get(), "EffectFactory(BlurOnly)");
        if (fallback.blurActive) {
            return fallback;
        }
        return fallback;
    }
    return out;
}

ComPtr<WUC::ICompositionClip> createSquircleGeometricClip(
    WUC::ICompositor* compositor,
    ID2D1Factory3* d2dFactory,
    int32_t widthPx,
    int32_t heightPx,
    float dpiScale,
    float cornerRadiusDip) noexcept {
    if (compositor == nullptr || d2dFactory == nullptr) {
        return nullptr;
    }
    auto path = buildSquirclePathPx(d2dFactory, widthPx, heightPx, dpiScale, cornerRadiusDip);
    ComPtr<ID2D1Geometry> geom;
    if (!path || FAILED(path.As(&geom))) {
        return nullptr;
    }

    auto geomSource = Make<D2DGeometrySource>(std::move(geom));
    ComPtr<WG::IGeometrySource2D> source2d;
    ComPtr<WUC::ICompositionPathFactory> pathFactory;
    ComPtr<WUC::ICompositor5> comp5;
    ComPtr<WUC::ICompositor6> comp6;
    ComPtr<WUC::ICompositionPath> compPath;
    ComPtr<WUC::ICompositionPathGeometry> pathGeom;
    ComPtr<WUC::ICompositionGeometry> baseGeom;
    ComPtr<WUC::ICompositionGeometricClip> geoClip;
    ComPtr<WUC::ICompositionClip> baseClip;

    if (geomSource
        && SUCCEEDED(geomSource.As(&source2d))
        && SUCCEEDED(::RoGetActivationFactory(
            HStringReference(RuntimeClass_Windows_UI_Composition_CompositionPath).Get(),
            IID_PPV_ARGS(pathFactory.GetAddressOf())))
        && SUCCEEDED(compositor->QueryInterface(IID_PPV_ARGS(comp5.GetAddressOf())))
        && SUCCEEDED(compositor->QueryInterface(IID_PPV_ARGS(comp6.GetAddressOf())))
        && SUCCEEDED(pathFactory->Create(source2d.Get(), compPath.GetAddressOf()))
        && SUCCEEDED(comp5->CreatePathGeometryWithPath(compPath.Get(), pathGeom.GetAddressOf()))
        && SUCCEEDED(pathGeom.As(&baseGeom))
        && SUCCEEDED(comp6->CreateGeometricClipWithGeometry(baseGeom.Get(), geoClip.GetAddressOf()))
        && SUCCEEDED(geoClip.As(&baseClip))) {
        return baseClip;
    }
    return nullptr;
}

} // namespace gn::gfx::detail
