#include "app/app_module.h"
#include "support/fake_clock.h"
#include "support/test_sandbox.h"

#include <filesystem>
#include <iostream>

int main() {
    const auto version = gn::app::runtimeVersion();
    if (version.empty()) {
        std::cerr << "FAIL: runtimeVersion() returned empty string\n";
        return 1;
    }

    gn::test::FakeClock clock(100);
    clock.advanceMs(180);
    if (clock.nowMs() != 280) {
        std::cerr << "FAIL: FakeClock deterministic advance failed\n";
        return 1;
    }

    std::filesystem::path createdDir;
    {
        gn::test::ScopedDataSandbox sandbox("gn_smoke");
        if (!sandbox.isValid() || !std::filesystem::exists(sandbox.path())) {
            std::cerr << "FAIL: ScopedDataSandbox did not create temp directory\n";
            return 1;
        }
        createdDir = sandbox.path();
    }
    if (std::filesystem::exists(createdDir)) {
        std::cerr << "FAIL: ScopedDataSandbox leaked temp directory after destruction\n";
        return 1;
    }

    std::cout << "PASS: GlassNote T1 smoke version=" << version << "\n";
    return 0;
}
