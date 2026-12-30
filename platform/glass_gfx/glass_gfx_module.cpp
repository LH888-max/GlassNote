#include "glass_gfx/glass_gfx_module.h"
#include "glass_gfx/glass_window.h"

#include <windows.h>

namespace gn::gfx {

BackdropTier preferredBackdropTier() noexcept {
    return BackdropTier::DirectComposition;
}

int GlassEventLoop::run(std::function<void()> onAfterDispatch) {
    MSG msg{};
    while (::GetMessageW(&msg, nullptr, 0, 0) > 0) {
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
        if (onAfterDispatch) {
            onAfterDispatch();
        }
    }
    return static_cast<int>(msg.wParam);
}

void GlassEventLoop::pumpPendingMessages(uint32_t maxMessages) {
    MSG msg{};
    for (uint32_t i = 0; i < maxMessages; ++i) {
        if (!::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            break;
        }
        if (msg.message == WM_QUIT) {
            ::PostQuitMessage(static_cast<int>(msg.wParam));
            break;
        }
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }
}

void GlassEventLoop::postQuit(int exitCode) noexcept {
    ::PostQuitMessage(exitCode);
}

} // namespace gn::gfx
