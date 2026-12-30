#include "glass_gfx/overlay_renderer_internal.h"

#include "domain/note_types.h"
#include "glass_gfx/rich_edit_host_internal.h"

#include <algorithm>

namespace gn::gfx {

namespace {

[[nodiscard]] D2D1_COLOR_F toD2DColor(const RgbaF& c) noexcept {
    return D2D1::ColorF(
        std::clamp(c.r, 0.0f, 1.0f),
        std::clamp(c.g, 0.0f, 1.0f),
        std::clamp(c.b, 0.0f, 1.0f),
        std::clamp(c.a, 0.0f, 1.0f));
}

[[nodiscard]] D2D1_RECT_F toD2DRect(const OverlayRectF& r) noexcept {
    return D2D1::RectF(r.x, r.y, r.x + r.width, r.y + r.height);
}

} // namespace

void OverlayRenderer::resetDeviceResources() noexcept {
    roundStrokeStyle_.Reset();
}

void OverlayRenderer::draw(
    ID2D1DeviceContext* d2d,
    ID2D1Factory3* d2dFactory,
    IDWriteFactory3* dwriteFactory,
    const OverlayDrawList& list,
    float dpiScale) noexcept {
    if (d2d == nullptr || list.empty()) {
        return;
    }

    if (!roundStrokeStyle_ && d2dFactory != nullptr) {
        D2D1_STROKE_STYLE_PROPERTIES props = D2D1::StrokeStyleProperties(
            D2D1_CAP_STYLE_ROUND,
            D2D1_CAP_STYLE_ROUND,
            D2D1_CAP_STYLE_ROUND,
            D2D1_LINE_JOIN_ROUND);
        (void)d2dFactory->CreateStrokeStyle(props, nullptr, 0, roundStrokeStyle_.GetAddressOf());
    }

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(d2d->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), brush.GetAddressOf()))) {
        return;
    }

    const float safeDpi = std::clamp(dpiScale, 0.5f, 5.0f);
    const D2D1_UNIT_MODE savedUnitMode = d2d->GetUnitMode();
    D2D1_MATRIX_3X2_F savedTransform{};
    d2d->GetTransform(&savedTransform);
    // Live DCompBackdrop uses D2D1_UNIT_MODE_DIPS with 96*dpiScale; switch to PIXELS so Scale(dpi) never double-scales!
    d2d->SetUnitMode(D2D1_UNIT_MODE_PIXELS);
    d2d->SetTransform(D2D1::Matrix3x2F::Scale(safeDpi, safeDpi));

    uint32_t clipDepth = 0;
    for (const auto& cmd : list.commands) {
        switch (cmd.op) {
            case OverlayDrawOp::RoundedRect: {
                if (cmd.rect.width <= 0.0f || cmd.rect.height <= 0.0f) {
                    break;
                }
                const float r = std::min(cmd.radiusDip, std::min(cmd.rect.width, cmd.rect.height) * 0.5f);
                const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(toD2DRect(cmd.rect), r, r);
                if (cmd.fill.a > 0.001f) {
                    brush->SetColor(toD2DColor(cmd.fill));
                    d2d->FillRoundedRectangle(rr, brush.Get());
                }
                if (cmd.stroke.a > 0.001f && cmd.strokeWidthDip > 0.0f) {
                    brush->SetColor(toD2DColor(cmd.stroke));
                    d2d->DrawRoundedRectangle(rr, brush.Get(), cmd.strokeWidthDip, roundStrokeStyle_.Get());
                }
                break;
            }
            case OverlayDrawOp::Circle: {
                if (cmd.radiusDip <= 0.0f) {
                    break;
                }
                const D2D1_ELLIPSE el = D2D1::Ellipse(
                    D2D1::Point2F(cmd.p0.x, cmd.p0.y), cmd.radiusDip, cmd.radiusDip);
                if (cmd.fill.a > 0.001f) {
                    brush->SetColor(toD2DColor(cmd.fill));
                    d2d->FillEllipse(el, brush.Get());
                }
                if (cmd.stroke.a > 0.001f && cmd.strokeWidthDip > 0.0f) {
                    brush->SetColor(toD2DColor(cmd.stroke));
                    d2d->DrawEllipse(el, brush.Get(), cmd.strokeWidthDip, roundStrokeStyle_.Get());
                }
                break;
            }
            case OverlayDrawOp::Line: {
                if (cmd.stroke.a > 0.001f && cmd.strokeWidthDip > 0.0f) {
                    brush->SetColor(toD2DColor(cmd.stroke));
                    d2d->DrawLine(
                        D2D1::Point2F(cmd.p0.x, cmd.p0.y),
                        D2D1::Point2F(cmd.p1.x, cmd.p1.y),
                        brush.Get(),
                        cmd.strokeWidthDip,
                        roundStrokeStyle_.Get());
                }
                break;
            }
            case OverlayDrawOp::Text: {
                if (dwriteFactory == nullptr || cmd.text.empty() || cmd.fill.a <= 0.001f) {
                    break;
                }
                const std::string fam = cmd.fontFamily.empty()
                    ? std::string(domain::limits::kDefaultFontFamily)
                    : cmd.fontFamily;
                const std::wstring famW = detail::utf8ToWide(fam);
                const std::wstring txtW = detail::utf8ToWide(cmd.text);
                if (txtW.empty()) {
                    break;
                }
                Microsoft::WRL::ComPtr<IDWriteTextFormat> fmt;
                const HRESULT hr = dwriteFactory->CreateTextFormat(
                    famW.c_str(),
                    nullptr,
                    cmd.bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                    DWRITE_FONT_STYLE_NORMAL,
                    DWRITE_FONT_STRETCH_NORMAL,
                    std::clamp(cmd.fontSizeDip, 7.0f, 48.0f),
                    L"",
                    fmt.GetAddressOf());
                if (FAILED(hr) || !fmt) {
                    break;
                }
                switch (cmd.align) {
                    case OverlayTextAlign::Left:
                        (void)fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                        break;
                    case OverlayTextAlign::Center:
                        (void)fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                        break;
                    case OverlayTextAlign::Right:
                        (void)fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
                        break;
                }
                (void)fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                (void)fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
                // Attach DirectWrite character ellipsis trimming so single-line text never slices mid-glyph.
                Microsoft::WRL::ComPtr<IDWriteInlineObject> ellipsisSign;
                if (SUCCEEDED(dwriteFactory->CreateEllipsisTrimmingSign(fmt.Get(), ellipsisSign.GetAddressOf()))
                    && ellipsisSign) {
                    DWRITE_TRIMMING trimming{};
                    trimming.granularity = DWRITE_TRIMMING_GRANULARITY_CHARACTER;
                    (void)fmt->SetTrimming(&trimming, ellipsisSign.Get());
                }

                Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
                if (SUCCEEDED(dwriteFactory->CreateTextLayout(
                        txtW.c_str(),
                        static_cast<UINT32>(txtW.size()),
                        fmt.Get(),
                        std::max(1.0f, cmd.rect.width),
                        std::max(1.0f, cmd.rect.height),
                        layout.GetAddressOf()))
                    && layout) {
                    if (cmd.tabularNums) {
                        Microsoft::WRL::ComPtr<IDWriteTypography> typo;
                        if (SUCCEEDED(dwriteFactory->CreateTypography(typo.GetAddressOf())) && typo) {
                            const DWRITE_FONT_FEATURE tnum{DWRITE_FONT_FEATURE_TAG_TABULAR_FIGURES, 1u};
                            if (SUCCEEDED(typo->AddFontFeature(tnum))) {
                                (void)layout->SetTypography(typo.Get(), {0u, static_cast<UINT32>(txtW.size())});
                            }
                        }
                    }
                    brush->SetColor(toD2DColor(cmd.fill));
                    d2d->DrawTextLayout(
                        D2D1::Point2F(cmd.rect.x, cmd.rect.y),
                        layout.Get(),
                        brush.Get(),
                        D2D1_DRAW_TEXT_OPTIONS_CLIP | D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
                }
                break;
            }
            case OverlayDrawOp::PushClip:
                d2d->PushAxisAlignedClip(toD2DRect(cmd.rect), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                ++clipDepth;
                break;
            case OverlayDrawOp::PopClip:
                if (clipDepth > 0) {
                    d2d->PopAxisAlignedClip();
                    --clipDepth;
                }
                break;
        }
    }

    while (clipDepth > 0) {
        d2d->PopAxisAlignedClip();
        --clipDepth;
    }
    d2d->SetTransform(savedTransform);
    d2d->SetUnitMode(savedUnitMode);
}

} // namespace gn::gfx
