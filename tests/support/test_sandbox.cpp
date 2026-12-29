#include "support/test_sandbox.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <system_error>

namespace gn::test {

namespace {

std::atomic<uint64_t> g_sandboxCounter{0};

#ifdef _WIN32
struct WideFreeDeleter {
    void operator()(wchar_t* ptr) const noexcept { std::free(ptr); }
};

bool getEnvValue(const wchar_t* name, std::wstring& out) {
    wchar_t* buf = nullptr;
    size_t len = 0;
    if (_wdupenv_s(&buf, &len, name) == 0 && buf != nullptr) {
        std::unique_ptr<wchar_t, WideFreeDeleter> guard(buf);
        out.assign(guard.get());
        return true;
    }
    return false;
}

void setEnvValue(const wchar_t* name, const std::wstring& value) {
    _wputenv_s(name, value.c_str());
}

void unsetEnvValue(const wchar_t* name) {
    _wputenv_s(name, L"");
}
#else
bool getEnvValue(const char* name, std::string& out) {
    if (const char* v = std::getenv(name)) {
        out.assign(v);
        return true;
    }
    return false;
}

void setEnvValue(const char* name, const std::string& value) {
    setenv(name, value.c_str(), 1);
}

void unsetEnvValue(const char* name) {
    unsetenv(name);
}
#endif

} // namespace

ScopedDataSandbox::ScopedDataSandbox(const std::string& tag) {
#ifdef _WIN32
    hadPrevEnv_ = getEnvValue(L"GLASSNOTE_DATA_DIR", prevEnvValue_);
#else
    hadPrevEnv_ = getEnvValue("GLASSNOTE_DATA_DIR", prevEnvValue_);
#endif
    const auto ticks = static_cast<uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const uint64_t seq = g_sandboxCounter.fetch_add(1, std::memory_order_relaxed);
    std::error_code ec;
    const auto base = std::filesystem::temp_directory_path(ec);
    if (ec) {
        return;
    }
    const std::string leafUtf8 = tag + "_" + std::to_string(ticks) + "_" + std::to_string(seq);
    const auto leafU8 = std::u8string(
        reinterpret_cast<const char8_t*>(leafUtf8.data()),
        reinterpret_cast<const char8_t*>(leafUtf8.data() + leafUtf8.size()));
    dir_ = base / std::filesystem::path(leafU8);
    std::filesystem::create_directories(dir_, ec);
    if (!ec) {
#ifdef _WIN32
        setEnvValue(L"GLASSNOTE_DATA_DIR", dir_.wstring());
#else
        setEnvValue("GLASSNOTE_DATA_DIR", dir_.string());
#endif
        valid_ = true;
    }
}

ScopedDataSandbox::~ScopedDataSandbox() {
#ifdef _WIN32
    if (hadPrevEnv_) {
        setEnvValue(L"GLASSNOTE_DATA_DIR", prevEnvValue_);
    } else {
        unsetEnvValue(L"GLASSNOTE_DATA_DIR");
    }
#else
    if (hadPrevEnv_) {
        setEnvValue("GLASSNOTE_DATA_DIR", prevEnvValue_);
    } else {
        unsetEnvValue("GLASSNOTE_DATA_DIR");
    }
#endif
    if (!dir_.empty()) {
        std::error_code ec;
        std::filesystem::remove_all(dir_, ec);
    }
}

} // namespace gn::test
