#include "support/test_sandbox.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <system_error>

namespace gn::test {

namespace {

std::atomic<uint64_t> g_sandboxCounter{0};

bool getEnvValue(const char* name, std::string& out) {
#ifdef _MSC_VER
    char* buf = nullptr;
    size_t len = 0;
    if (_dupenv_s(&buf, &len, name) == 0 && buf != nullptr) {
        out.assign(buf);
        std::free(buf);
        return true;
    }
    return false;
#else
    if (const char* v = std::getenv(name)) {
        out.assign(v);
        return true;
    }
    return false;
#endif
}

void setEnvValue(const char* name, const std::string& value) {
#ifdef _MSC_VER
    _putenv_s(name, value.c_str());
#else
    setenv(name, value.c_str(), 1);
#endif
}

void unsetEnvValue(const char* name) {
#ifdef _MSC_VER
    _putenv_s(name, "");
#else
    unsetenv(name);
#endif
}

} // namespace

ScopedDataSandbox::ScopedDataSandbox(const std::string& tag) {
    hadPrevEnv_ = getEnvValue("GLASSNOTE_DATA_DIR", prevEnvValue_);
    const auto ticks = static_cast<uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const uint64_t seq = g_sandboxCounter.fetch_add(1, std::memory_order_relaxed);
    std::error_code ec;
    const auto base = std::filesystem::temp_directory_path(ec);
    if (ec) {
        return;
    }
    dir_ = base / (tag + "_" + std::to_string(ticks) + "_" + std::to_string(seq));
    std::filesystem::create_directories(dir_, ec);
    if (!ec) {
        setEnvValue("GLASSNOTE_DATA_DIR", dir_.string());
        valid_ = true;
    }
}

ScopedDataSandbox::~ScopedDataSandbox() {
    if (hadPrevEnv_) {
        setEnvValue("GLASSNOTE_DATA_DIR", prevEnvValue_);
    } else {
        unsetEnvValue("GLASSNOTE_DATA_DIR");
    }
    if (!dir_.empty()) {
        std::error_code ec;
        std::filesystem::remove_all(dir_, ec);
    }
}

} // namespace gn::test
