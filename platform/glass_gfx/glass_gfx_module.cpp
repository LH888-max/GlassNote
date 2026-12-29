#include "glass_gfx/glass_gfx_module.h"

namespace gn::gfx {

BackdropTier preferredBackdropTier() noexcept {
    return BackdropTier::DirectComposition;
}

} // namespace gn::gfx
