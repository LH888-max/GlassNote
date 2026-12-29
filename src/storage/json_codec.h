#pragma once

#include "domain/app_settings.h"
#include "domain/note_model.h"

#include <string>
#include <string_view>
#include <vector>

namespace gn::storage {

[[nodiscard]] std::string serializeNotesJson(
    const std::vector<domain::NoteModel>& notes, bool pretty = false);

[[nodiscard]] bool deserializeNotesJson(
    std::string_view json,
    std::vector<domain::NoteModel>& outNotes,
    std::string& error);

[[nodiscard]] std::string serializeSettingsJson(
    const domain::AppSettings& settings, bool pretty = true);

[[nodiscard]] bool deserializeSettingsJson(
    std::string_view json,
    domain::AppSettings& outSettings,
    std::string& error);

} // namespace gn::storage
