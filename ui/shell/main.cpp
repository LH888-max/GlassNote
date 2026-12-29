#include "app/app_module.h"
#include "dock/dock_module.h"
#include "glass_gfx/glass_gfx_module.h"
#include "note/note_module.h"
#include "panels/panels_module.h"
#include "tray/tray_module.h"
#include "win32/platform_module.h"

int main() {
    const bool ready = !gn::app::runtimeVersion().empty()
        && gn::platform::isPlatformSupported()
        && gn::gfx::preferredBackdropTier() == gn::gfx::BackdropTier::DirectComposition
        && gn::ui::note::isNoteModuleLinked()
        && gn::ui::dock::isDockModuleLinked()
        && gn::ui::tray::isTrayModuleLinked()
        && gn::ui::panels::isPanelsModuleLinked();
    return ready ? 0 : 1;
}
