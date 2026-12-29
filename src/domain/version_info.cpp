#include "domain/version_info.h"

namespace gn::domain {

std::string_view appVersion() noexcept {
    return GN_VERSION_LITERAL;
}

} // namespace gn::domain
