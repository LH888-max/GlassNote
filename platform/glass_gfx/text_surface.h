#pragma once

#include "domain/note_types.h"
#include "glass_gfx/glass_types.h"

#include <functional>
#include <string>
#include <string_view>

namespace gn::gfx {

// Pure C++20 windowless text editing contract (isolates MSFTEDIT COM / macOS NSTextView / Linux Pango).
class ITextSurface {
public:
    virtual ~ITextSurface() = default;

    virtual void setTextUtf8(std::string_view utf8) = 0;
    [[nodiscard]] virtual std::string getTextUtf8() const = 0;

    virtual void setFont(const domain::FontSpec& font) = 0;
    virtual void setTextColor(RgbaF color) = 0;
    virtual void setMutedTextColor(RgbaF color) = 0;
    virtual void setLayoutRectDip(
        float xDip, float yDip, float widthDip, float heightDip, float dpiScale) = 0;

    virtual void undo() = 0;
    virtual void redo() = 0;
    [[nodiscard]] virtual bool canUndo() const = 0;
    [[nodiscard]] virtual bool canRedo() const = 0;

    virtual void cut() = 0;
    virtual void copy() = 0;
    virtual void paste() = 0;
    virtual void selectAll() = 0;

    // Interactive checklist & code formatting on active selection/paragraph (undo-friendly).
    virtual void toggleChecklistOnSelection() = 0;
    virtual void toggleMonospaceOnSelection() = 0;
    [[nodiscard]] virtual bool isSelectionInChecklist() const = 0;
    [[nodiscard]] virtual bool isSelectionInMonospace() const = 0;

    // True during active IME composition (e.g., Chinese Pinyin); blocks single-key shortcuts.
    [[nodiscard]] virtual bool isImeComposing() const noexcept = 0;

    virtual void setTextChangedCallback(std::function<void(std::string_view utf8)> callback) = 0;
    virtual void setInvalidateCallback(std::function<void()> callback) = 0;
};

} // namespace gn::gfx
