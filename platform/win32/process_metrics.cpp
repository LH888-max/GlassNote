#include "win32/process_metrics.h"

#include <windows.h>
#include <psapi.h>

namespace gn::platform {

ProcessMetricsSnapshot queryCurrentProcessMetrics() noexcept {
    ProcessMetricsSnapshot snap{};
    const HANDLE proc = ::GetCurrentProcess();

    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    if (::GetProcessMemoryInfo(proc, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc))) {
        snap.privateBytes = static_cast<uint64_t>(pmc.PrivateUsage);
        snap.workingSetBytes = static_cast<uint64_t>(pmc.WorkingSetSize);
    }

    snap.gdiObjects = static_cast<uint32_t>(::GetGuiResources(proc, GR_GDIOBJECTS));
    snap.userObjects = static_cast<uint32_t>(::GetGuiResources(proc, GR_USEROBJECTS));

    DWORD handles = 0;
    if (::GetProcessHandleCount(proc, &handles)) {
        snap.handleCount = static_cast<uint32_t>(handles);
    }
    return snap;
}

} // namespace gn::platform
