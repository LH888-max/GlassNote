#pragma once

// Internal Win32/MSFTEDIT windowless RichEdit host implementing ITextSurface + TxDrawD2D.
// Public callers outside platform/ interact strictly through ITextSurface.
#include "glass_gfx/text_surface.h"

#include <windows.h>
#include <d2d1_3.h>

#include <cstdint>
#include <memory>
#include <string>

namespace gn::gfx {

class WindowlessRichEdit final : public ITextSurface {
public:
    WindowlessRichEdit();
    ~WindowlessRichEdit() override;

    WindowlessRichEdit(const WindowlessRichEdit&) = delete;
    WindowlessRichEdit& operator=(const WindowlessRichEdit&) = delete;

    // hostHwnd may be nullptr for headless T2 WARP offscreen tests.
    [[nodiscard]] bool initialize(HWND hostHwnd, std::string& error);
    void shutdown() noexcept;
    [[nodiscard]] bool isInitialized() const noexcept;

    // ITextSurface
    void setTextUtf8(std::string_view utf8) override;
    [[nodiscard]] std::string getTextUtf8() const override;
    void setFont(const domain::FontSpec& font) override;
    void setTextColor(RgbaF color) override;
    void setMutedTextColor(RgbaF color) override;
    void setLayoutRectDip(
        float xDip, float yDip, float widthDip, float heightDip, float dpiScale) override;

    void undo() override;
    void redo() override;
    [[nodiscard]] bool canUndo() const override;
    [[nodiscard]] bool canRedo() const override;

    void cut() override;
    void copy() override;
    void paste() override;
    void selectAll() override;

    void toggleChecklistOnSelection() override;
    void toggleMonospaceOnSelection() override;
    [[nodiscard]] bool isSelectionInChecklist() const override;
    [[nodiscard]] bool isSelectionInMonospace() const override;

    [[nodiscard]] bool isImeComposing() const noexcept override;
    void setTextChangedCallback(std::function<void(std::string_view utf8)> callback) override;
    void setInvalidateCallback(std::function<void()> callback) override;

    // Win32 message forwarding & Direct2D TxDrawD2D rendering
    bool handleWindowMessage(UINT msg, WPARAM wparam, LPARAM lparam, LRESULT& outResult);
    void onFocusChanged(bool focused);
    bool drawD2D(ID2D1DeviceContext* d2dContext, RgbaF caretAccentColor, bool emphasizeScrollbar = false);
    void invalidateDeviceResources() noexcept;

    [[nodiscard]] bool hasVerticalOverflow() const noexcept;
    [[nodiscard]] int32_t verticalScrollPos() const noexcept;
    [[nodiscard]] size_t checklistHitCount() const noexcept;
    [[nodiscard]] bool checklistHitCenterPx(size_t index, int32_t& outX, int32_t& outY) const noexcept;

    // Exposes exact active OS timer count (must be 0 when unfocused/idle!).
    [[nodiscard]] uint32_t activeTimerCount() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace gn::gfx
