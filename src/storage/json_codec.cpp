#include "storage/json_codec.h"

#include "third_party/yyjson/yyjson.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <memory>
#include <unordered_set>

namespace gn::storage {

namespace {

struct DocDeleter {
    void operator()(yyjson_doc* doc) const noexcept {
        if (doc != nullptr) {
            yyjson_doc_free(doc);
        }
    }
};

struct MutDocDeleter {
    void operator()(yyjson_mut_doc* doc) const noexcept {
        if (doc != nullptr) {
            yyjson_mut_doc_free(doc);
        }
    }
};

struct CFreeDeleter {
    void operator()(char* ptr) const noexcept {
        std::free(ptr);
    }
};

using ScopedDoc = std::unique_ptr<yyjson_doc, DocDeleter>;
using ScopedMutDoc = std::unique_ptr<yyjson_mut_doc, MutDocDeleter>;
using ScopedCString = std::unique_ptr<char, CFreeDeleter>;

void addStr(yyjson_mut_doc* doc, yyjson_mut_val* obj, const char* key, std::string_view value) {
    yyjson_mut_val* k = yyjson_mut_str(doc, key);
    yyjson_mut_val* v = yyjson_mut_strn(doc, value.empty() ? "" : value.data(), value.size());
    yyjson_mut_obj_add(obj, k, v);
}

[[nodiscard]] double finiteOrFallback(float value, float fallback) noexcept {
    return static_cast<double>(std::isfinite(value) ? value : fallback);
}

[[nodiscard]] std::string getStr(yyjson_val* obj, const char* key, std::string_view fallback = {}) {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (v != nullptr && yyjson_is_str(v)) {
        return std::string(yyjson_get_str(v), yyjson_get_len(v));
    }
    return std::string(fallback);
}

[[nodiscard]] int32_t getI32(yyjson_val* obj, const char* key, int32_t fallback) noexcept {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (v == nullptr) {
        return fallback;
    }
    if (yyjson_is_sint(v)) {
        const int64_t val = yyjson_get_sint(v);
        return static_cast<int32_t>(std::clamp<int64_t>(
            val, std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max()));
    }
    if (yyjson_is_uint(v)) {
        const uint64_t val = yyjson_get_uint(v);
        const uint64_t maxI32 = static_cast<uint64_t>(std::numeric_limits<int32_t>::max());
        return static_cast<int32_t>(std::min<uint64_t>(val, maxI32));
    }
    return fallback;
}

[[nodiscard]] uint32_t getU32(yyjson_val* obj, const char* key, uint32_t fallback) noexcept {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (v == nullptr) {
        return fallback;
    }
    if (yyjson_is_uint(v)) {
        const uint64_t val = yyjson_get_uint(v);
        const uint64_t maxU32 = static_cast<uint64_t>(std::numeric_limits<uint32_t>::max());
        return static_cast<uint32_t>(std::min<uint64_t>(val, maxU32));
    }
    if (yyjson_is_sint(v)) {
        const int64_t val = yyjson_get_sint(v);
        if (val < 0) {
            return 0u;
        }
        const int64_t maxU32 = static_cast<int64_t>(std::numeric_limits<uint32_t>::max());
        return static_cast<uint32_t>(std::min<int64_t>(val, maxU32));
    }
    return fallback;
}

[[nodiscard]] int64_t getI64(yyjson_val* obj, const char* key, int64_t fallback) noexcept {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (v == nullptr) {
        return fallback;
    }
    if (yyjson_is_sint(v)) {
        return yyjson_get_sint(v);
    }
    if (yyjson_is_uint(v)) {
        const uint64_t val = yyjson_get_uint(v);
        const uint64_t maxI64 = static_cast<uint64_t>(std::numeric_limits<int64_t>::max());
        return static_cast<int64_t>(std::min<uint64_t>(val, maxI64));
    }
    return fallback;
}

[[nodiscard]] uint64_t getU64(yyjson_val* obj, const char* key, uint64_t fallback) noexcept {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (v == nullptr) {
        return fallback;
    }
    if (yyjson_is_uint(v)) {
        return yyjson_get_uint(v);
    }
    if (yyjson_is_sint(v)) {
        const int64_t val = yyjson_get_sint(v);
        return val < 0 ? 0u : static_cast<uint64_t>(val);
    }
    return fallback;
}

[[nodiscard]] float getFloat(yyjson_val* obj, const char* key, float fallback) noexcept {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (v != nullptr && yyjson_is_num(v)) {
        return static_cast<float>(yyjson_get_num(v));
    }
    return fallback;
}

[[nodiscard]] bool getBool(yyjson_val* obj, const char* key, bool fallback) noexcept {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (v != nullptr && yyjson_is_bool(v)) {
        return yyjson_get_bool(v);
    }
    return fallback;
}

[[nodiscard]] std::string writeMutDoc(yyjson_mut_doc* doc, bool pretty) {
    const yyjson_write_flag flags = pretty ? YYJSON_WRITE_PRETTY_TWO_SPACES : YYJSON_WRITE_NOFLAG;
    size_t len = 0;
    ScopedCString out(yyjson_mut_write(doc, flags, &len));
    if (!out) {
        return {};
    }
    return std::string(out.get(), len);
}

void writeFontObj(yyjson_mut_doc* doc, yyjson_mut_val* parent, const char* key, const domain::FontSpec& font) {
    yyjson_mut_val* obj = yyjson_mut_obj(doc);
    addStr(doc, obj, "family", font.family);
    yyjson_mut_obj_add_real(
        doc, obj, "sizePt", finiteOrFallback(font.sizePt, domain::limits::kDefaultFontSizePt));
    yyjson_mut_obj_add_val(doc, parent, key, obj);
}

[[nodiscard]] domain::FontSpec readFontObj(yyjson_val* obj, const domain::FontSpec& fallback) {
    domain::FontSpec font = fallback;
    if (obj != nullptr && yyjson_is_obj(obj)) {
        font.family = getStr(obj, "family", fallback.family);
        font.sizePt = getFloat(obj, "sizePt", fallback.sizePt);
    }
    domain::sanitize(font, fallback.family);
    return font;
}

} // namespace

std::string serializeNotesJson(
    const std::vector<domain::NoteModel>& notes, bool pretty) {
    ScopedMutDoc doc(yyjson_mut_doc_new(nullptr));
    yyjson_mut_val* root = yyjson_mut_obj(doc.get());
    yyjson_mut_doc_set_root(doc.get(), root);

    yyjson_mut_obj_add_int(doc.get(), root, "schemaVersion", domain::limits::kCurrentSchemaVersion);
    yyjson_mut_val* arr = yyjson_mut_arr(doc.get());
    yyjson_mut_obj_add_val(doc.get(), root, "notes", arr);

    for (const auto& note : notes) {
        yyjson_mut_val* obj = yyjson_mut_obj(doc.get());
        addStr(doc.get(), obj, "id", note.id);
        addStr(doc.get(), obj, "title", note.title);
        addStr(doc.get(), obj, "content", note.content);
        addStr(doc.get(), obj, "tint", domain::toKey(note.tint));

        yyjson_mut_val* bounds = yyjson_mut_obj(doc.get());
        yyjson_mut_obj_add_int(doc.get(), bounds, "x", note.bounds.x);
        yyjson_mut_obj_add_int(doc.get(), bounds, "y", note.bounds.y);
        yyjson_mut_obj_add_int(doc.get(), bounds, "width", note.bounds.width);
        yyjson_mut_obj_add_int(doc.get(), bounds, "height", note.bounds.height);
        yyjson_mut_obj_add_val(doc.get(), obj, "bounds", bounds);

        yyjson_mut_obj_add_bool(doc.get(), obj, "alwaysOnTop", note.alwaysOnTop);
        addStr(doc.get(), obj, "dockEdge", domain::toKey(note.dockEdge));
        yyjson_mut_obj_add_bool(doc.get(), obj, "dockCollapsed", note.dockCollapsed);
        yyjson_mut_obj_add_int(doc.get(), obj, "dockOffsetDip", note.dockOffsetDip);

        if (note.customFont.has_value()) {
            writeFontObj(doc.get(), obj, "customFont", *note.customFont);
        }
        if (note.activeOpacityOverride.has_value()) {
            yyjson_mut_obj_add_real(
                doc.get(), obj, "activeOpacityOverride",
                finiteOrFallback(*note.activeOpacityOverride, domain::limits::kDefaultActiveOpacity));
        }
        if (note.inactiveOpacityOverride.has_value()) {
            yyjson_mut_obj_add_real(
                doc.get(), obj, "inactiveOpacityOverride",
                finiteOrFallback(*note.inactiveOpacityOverride, domain::limits::kDefaultInactiveOpacity));
        }

        yyjson_mut_obj_add_bool(doc.get(), obj, "archived", note.archived);
        yyjson_mut_obj_add_int(doc.get(), obj, "createdAtMs", note.createdAtMs);
        yyjson_mut_obj_add_int(doc.get(), obj, "updatedAtMs", note.updatedAtMs);
        yyjson_mut_obj_add_int(doc.get(), obj, "archivedAtMs", note.archivedAtMs);
        yyjson_mut_obj_add_uint(doc.get(), obj, "revision", note.revision);

        yyjson_mut_arr_append(arr, obj);
    }

    return writeMutDoc(doc.get(), pretty);
}

bool deserializeNotesJson(
    std::string_view json,
    std::vector<domain::NoteModel>& outNotes,
    std::string& error) {
    outNotes.clear();
    error.clear();

    yyjson_read_err readErr{};
    ScopedDoc doc(yyjson_read_opts(
        const_cast<char*>(json.data()), json.size(), YYJSON_READ_NOFLAG, nullptr, &readErr));
    if (!doc) {
        error = std::string("JSON parse error: ") + (readErr.msg ? readErr.msg : "invalid JSON");
        return false;
    }

    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (root == nullptr || !yyjson_is_obj(root)) {
        error = "Root JSON value must be an object";
        return false;
    }

    yyjson_val* schemaVal = yyjson_obj_get(root, "schemaVersion");
    if (schemaVal == nullptr || !yyjson_is_int(schemaVal)) {
        error = "Missing or invalid schemaVersion";
        return false;
    }
    const int64_t schemaVer = getI64(root, "schemaVersion", 0);
    if (schemaVer < 1 || schemaVer > domain::limits::kCurrentSchemaVersion) {
        error = "Unsupported schemaVersion";
        return false;
    }

    yyjson_val* arr = yyjson_obj_get(root, "notes");
    if (arr == nullptr || !yyjson_is_arr(arr)) {
        error = "Missing or invalid 'notes' array";
        return false;
    }

    std::vector<domain::NoteModel> parsed;
    parsed.reserve(yyjson_arr_size(arr));
    std::unordered_set<std::string> seenIds;

    size_t idx = 0;
    size_t max = 0;
    yyjson_val* item = nullptr;
    yyjson_arr_foreach(arr, idx, max, item) {
        if (!yyjson_is_obj(item)) {
            error = "Note entry is not an object";
            return false;
        }
        domain::NoteModel note;
        note.id = getStr(item, "id");
        if (note.id.empty()) {
            error = "Note entry has empty id";
            return false;
        }
        if (!seenIds.insert(note.id).second) {
            continue;
        }

        note.title = getStr(item, "title");
        note.content = getStr(item, "content");
        if (const auto tint = domain::noteTintFromKey(getStr(item, "tint", "frost"));
            tint.has_value()) {
            note.tint = *tint;
        }

        if (yyjson_val* bounds = yyjson_obj_get(item, "bounds");
            bounds != nullptr && yyjson_is_obj(bounds)) {
            note.bounds.x = getI32(bounds, "x", note.bounds.x);
            note.bounds.y = getI32(bounds, "y", note.bounds.y);
            note.bounds.width = getI32(bounds, "width", note.bounds.width);
            note.bounds.height = getI32(bounds, "height", note.bounds.height);
        }

        note.alwaysOnTop = getBool(item, "alwaysOnTop", false);
        if (const auto edge = domain::dockEdgeFromKey(getStr(item, "dockEdge", "none"));
            edge.has_value()) {
            note.dockEdge = *edge;
        }
        note.dockCollapsed = getBool(item, "dockCollapsed", false);
        note.dockOffsetDip = getI32(item, "dockOffsetDip", 0);

        if (yyjson_val* cf = yyjson_obj_get(item, "customFont");
            cf != nullptr && yyjson_is_obj(cf)) {
            note.customFont = readFontObj(cf, domain::FontSpec{});
        }
        if (yyjson_val* ao = yyjson_obj_get(item, "activeOpacityOverride");
            ao != nullptr && yyjson_is_num(ao)) {
            note.activeOpacityOverride = static_cast<float>(yyjson_get_num(ao));
        }
        if (yyjson_val* io = yyjson_obj_get(item, "inactiveOpacityOverride");
            io != nullptr && yyjson_is_num(io)) {
            note.inactiveOpacityOverride = static_cast<float>(yyjson_get_num(io));
        }

        note.archived = getBool(item, "archived", false);
        note.createdAtMs = getI64(item, "createdAtMs", 0);
        note.updatedAtMs = getI64(item, "updatedAtMs", 0);
        note.archivedAtMs = getI64(item, "archivedAtMs", 0);
        note.revision = getU64(item, "revision", 0);

        domain::sanitize(note);
        parsed.push_back(std::move(note));
    }

    outNotes = std::move(parsed);
    return true;
}

std::string serializeSettingsJson(
    const domain::AppSettings& settings, bool pretty) {
    ScopedMutDoc doc(yyjson_mut_doc_new(nullptr));
    yyjson_mut_val* root = yyjson_mut_obj(doc.get());
    yyjson_mut_doc_set_root(doc.get(), root);

    yyjson_mut_obj_add_int(doc.get(), root, "schemaVersion", domain::limits::kCurrentSchemaVersion);
    yyjson_mut_val* obj = yyjson_mut_obj(doc.get());
    yyjson_mut_obj_add_val(doc.get(), root, "settings", obj);

    addStr(doc.get(), obj, "themeMode", domain::toKey(settings.themeMode));
    addStr(doc.get(), obj, "defaultTint", domain::toKey(settings.defaultTint));
    writeFontObj(doc.get(), obj, "defaultFont", settings.defaultFont);
    addStr(doc.get(), obj, "monoFontFamily", settings.monoFontFamily);

    yyjson_mut_obj_add_real(
        doc.get(), obj, "activeOpacity",
        finiteOrFallback(settings.activeOpacity, domain::limits::kDefaultActiveOpacity));
    yyjson_mut_obj_add_real(
        doc.get(), obj, "inactiveOpacity",
        finiteOrFallback(settings.inactiveOpacity, domain::limits::kDefaultInactiveOpacity));
    yyjson_mut_obj_add_bool(doc.get(), obj, "fadeWhenInactive", settings.fadeWhenInactive);

    yyjson_mut_obj_add_bool(doc.get(), obj, "dockEnabled", settings.dockEnabled);
    yyjson_mut_obj_add_int(doc.get(), obj, "dockSnapThresholdDip", settings.dockSnapThresholdDip);
    yyjson_mut_obj_add_uint(doc.get(), obj, "dockHoverDelayMs", settings.dockHoverDelayMs);
    yyjson_mut_obj_add_uint(doc.get(), obj, "dockCollapseDelayMs", settings.dockCollapseDelayMs);

    yyjson_mut_obj_add_uint(doc.get(), obj, "toolbarRevealDelayMs", settings.toolbarRevealDelayMs);
    yyjson_mut_obj_add_uint(doc.get(), obj, "saveDebounceMs", settings.saveDebounceMs);
    yyjson_mut_obj_add_bool(doc.get(), obj, "launchAtStartup", settings.launchAtStartup);
    yyjson_mut_obj_add_bool(doc.get(), obj, "reduceMotionOverride", settings.reduceMotionOverride);
    yyjson_mut_obj_add_bool(doc.get(), obj, "reduceTransparencyOverride", settings.reduceTransparencyOverride);

    addStr(doc.get(), obj, "hotkeyNewNote", settings.hotkeyNewNote);
    addStr(doc.get(), obj, "hotkeyToggleShow", settings.hotkeyToggleShow);

    return writeMutDoc(doc.get(), pretty);
}

bool deserializeSettingsJson(
    std::string_view json,
    domain::AppSettings& outSettings,
    std::string& error) {
    error.clear();
    yyjson_read_err readErr{};
    ScopedDoc doc(yyjson_read_opts(
        const_cast<char*>(json.data()), json.size(), YYJSON_READ_NOFLAG, nullptr, &readErr));
    if (!doc) {
        error = std::string("JSON parse error: ") + (readErr.msg ? readErr.msg : "invalid JSON");
        return false;
    }

    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (root == nullptr || !yyjson_is_obj(root)) {
        error = "Root JSON value must be an object";
        return false;
    }

    yyjson_val* schemaVal = yyjson_obj_get(root, "schemaVersion");
    if (schemaVal == nullptr || !yyjson_is_int(schemaVal)) {
        error = "Missing or invalid schemaVersion";
        return false;
    }
    const int64_t schemaVer = getI64(root, "schemaVersion", 0);
    if (schemaVer < 1 || schemaVer > domain::limits::kCurrentSchemaVersion) {
        error = "Unsupported schemaVersion";
        return false;
    }

    yyjson_val* obj = yyjson_obj_get(root, "settings");
    if (obj == nullptr || !yyjson_is_obj(obj)) {
        error = "Missing or invalid 'settings' object";
        return false;
    }

    domain::AppSettings s;
    if (const auto theme = domain::themeModeFromKey(getStr(obj, "themeMode", "system"));
        theme.has_value()) {
        s.themeMode = *theme;
    }
    if (const auto tint = domain::noteTintFromKey(getStr(obj, "defaultTint", "frost"));
        tint.has_value()) {
        s.defaultTint = *tint;
    }
    s.defaultFont = readFontObj(yyjson_obj_get(obj, "defaultFont"), s.defaultFont);
    s.monoFontFamily = getStr(obj, "monoFontFamily", s.monoFontFamily);

    s.activeOpacity = getFloat(obj, "activeOpacity", s.activeOpacity);
    s.inactiveOpacity = getFloat(obj, "inactiveOpacity", s.inactiveOpacity);
    s.fadeWhenInactive = getBool(obj, "fadeWhenInactive", s.fadeWhenInactive);

    s.dockEnabled = getBool(obj, "dockEnabled", s.dockEnabled);
    s.dockSnapThresholdDip = getI32(obj, "dockSnapThresholdDip", s.dockSnapThresholdDip);
    s.dockHoverDelayMs = getU32(obj, "dockHoverDelayMs", s.dockHoverDelayMs);
    s.dockCollapseDelayMs = getU32(obj, "dockCollapseDelayMs", s.dockCollapseDelayMs);

    s.toolbarRevealDelayMs = getU32(obj, "toolbarRevealDelayMs", s.toolbarRevealDelayMs);
    s.saveDebounceMs = getU32(obj, "saveDebounceMs", s.saveDebounceMs);
    s.launchAtStartup = getBool(obj, "launchAtStartup", s.launchAtStartup);
    s.reduceMotionOverride = getBool(obj, "reduceMotionOverride", s.reduceMotionOverride);
    s.reduceTransparencyOverride = getBool(obj, "reduceTransparencyOverride", s.reduceTransparencyOverride);

    s.hotkeyNewNote = getStr(obj, "hotkeyNewNote", s.hotkeyNewNote);
    s.hotkeyToggleShow = getStr(obj, "hotkeyToggleShow", s.hotkeyToggleShow);

    domain::sanitize(s);
    outSettings = std::move(s);
    return true;
}

} // namespace gn::storage
