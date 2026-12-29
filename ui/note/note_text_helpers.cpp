#include "note/note_text_helpers.h"

#include <algorithm>

namespace gn::ui::note {

namespace {

constexpr std::string_view kUncheckedPrefix = "- [ ] ";
constexpr std::string_view kCheckedPrefix = "- [x] ";
constexpr std::string_view kCheckedUpperPrefix = "- [X] ";

[[nodiscard]] std::string_view detectLineEnding(std::string_view text) noexcept {
    if (text.find("\r\n") != std::string_view::npos) {
        return "\r\n";
    }
    return "\n";
}

[[nodiscard]] bool startsWith(std::string_view s, std::string_view prefix) noexcept {
    return s.size() >= prefix.size() && s.substr(0, prefix.size()) == prefix;
}

} // namespace

std::string toggleChecklistLine(std::string_view utf8, size_t cursorByteOffset) {
    if (utf8.empty()) {
        return std::string(kUncheckedPrefix);
    }

    const size_t pos = (cursorByteOffset == std::string_view::npos)
        ? utf8.size()
        : std::min(cursorByteOffset, utf8.size());

    // Find start of line containing pos.
    size_t lineStart = 0;
    if (pos > 0) {
        const size_t prevNl = utf8.rfind('\n', pos - 1);
        if (prevNl != std::string_view::npos) {
            lineStart = prevNl + 1;
        }
    }

    size_t lineEnd = utf8.find('\n', lineStart);
    if (lineEnd == std::string_view::npos) {
        lineEnd = utf8.size();
    } else if (lineEnd > lineStart && utf8[lineEnd - 1] == '\r') {
        --lineEnd;
    }

    const std::string_view line = utf8.substr(lineStart, lineEnd - lineStart);
    std::string out;
    out.reserve(utf8.size() + 8);
    out.append(utf8.substr(0, lineStart));

    if (startsWith(line, kUncheckedPrefix)) {
        out.append(kCheckedPrefix);
        out.append(line.substr(kUncheckedPrefix.size()));
    } else if (startsWith(line, kCheckedPrefix) || startsWith(line, kCheckedUpperPrefix)) {
        out.append(line.substr(kCheckedPrefix.size()));
    } else {
        out.append(kUncheckedPrefix);
        out.append(line);
    }

    out.append(utf8.substr(lineEnd));
    return out;
}

bool hasChecklistPrefix(std::string_view utf8) noexcept {
    if (utf8.empty()) {
        return false;
    }
    const size_t lastNl = utf8.rfind('\n');
    const size_t lineStart = (lastNl == std::string_view::npos) ? 0u : (lastNl + 1u);
    const std::string_view line = utf8.substr(lineStart);
    return startsWith(line, kUncheckedPrefix)
        || startsWith(line, kCheckedPrefix)
        || startsWith(line, kCheckedUpperPrefix);
}

bool isMonospaceBlock(std::string_view utf8) noexcept {
    if (utf8.size() < 6) {
        return false;
    }
    const bool startsFence = startsWith(utf8, "```\n") || startsWith(utf8, "```\r\n");
    const bool endsFence = (utf8.size() >= 4 && utf8.substr(utf8.size() - 4) == "\n```")
        || (utf8.size() >= 5 && utf8.substr(utf8.size() - 5) == "\r\n```");
    return startsFence && endsFence;
}

std::string toggleMonospaceBlock(std::string_view utf8) {
    const std::string_view eol = detectLineEnding(utf8);
    if (isMonospaceBlock(utf8)) {
        const size_t bodyStart = startsWith(utf8, "```\r\n") ? 5u : 4u;
        const size_t tailLen = (utf8.size() >= 5 && utf8.substr(utf8.size() - 5) == "\r\n```") ? 5u : 4u;
        if (bodyStart + tailLen <= utf8.size()) {
            return std::string(utf8.substr(bodyStart, utf8.size() - bodyStart - tailLen));
        }
        return {};
    }
    std::string out;
    out.reserve(utf8.size() + 12);
    out.append("```");
    out.append(eol);
    out.append(utf8);
    out.append(eol);
    out.append("```");
    return out;
}

} // namespace gn::ui::note
