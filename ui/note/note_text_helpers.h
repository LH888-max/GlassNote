#pragma once

#include <string>
#include <string_view>

namespace gn::ui::note {

// Toggles markdown checklist prefix on the active line (plain -> "- [ ] " -> "- [x] " -> plain).
// Preserves existing LF vs CRLF line endings cleanly.
[[nodiscard]] std::string toggleChecklistLine(
    std::string_view utf8, size_t cursorByteOffset = std::string_view::npos);

// Wraps or unwraps a triple-backtick monospace fenced block around the text (or active paragraph).
[[nodiscard]] std::string toggleMonospaceBlock(std::string_view utf8);

[[nodiscard]] bool hasChecklistPrefix(std::string_view utf8) noexcept;
[[nodiscard]] bool isMonospaceBlock(std::string_view utf8) noexcept;

} // namespace gn::ui::note
