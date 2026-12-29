#pragma once

#include <string_view>

namespace gn::domain {

[[nodiscard]] std::string_view appVersion() noexcept;

} // namespace gn::domain
