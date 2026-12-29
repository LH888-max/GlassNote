#include "app/app_module.h"

#include "domain/version_info.h"
#include "storage/storage_module.h"

namespace gn::app {

std::string_view runtimeVersion() noexcept {
    return storage::isStorageReady() ? domain::appVersion() : std::string_view{};
}

} // namespace gn::app
