#pragma once

#include <string_view>

namespace gn::app {

[[nodiscard]] std::string_view runtimeVersion() noexcept;

} // namespace gn::app
