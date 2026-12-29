#pragma once

#include <filesystem>
#include <string>

namespace gn::test {

// Redirects GLASSNOTE_DATA_DIR to a unique temporary directory per test run.
// Guarantees zero host pollution and safe parallel CTest execution.
class ScopedDataSandbox final {
public:
    explicit ScopedDataSandbox(const std::string& tag = "gn_test");
    ~ScopedDataSandbox();

    ScopedDataSandbox(const ScopedDataSandbox&) = delete;
    ScopedDataSandbox& operator=(const ScopedDataSandbox&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return dir_; }
    [[nodiscard]] bool isValid() const noexcept { return valid_; }

private:
    std::filesystem::path dir_;
#ifdef _WIN32
    std::wstring prevEnvValue_;
#else
    std::string prevEnvValue_;
#endif
    bool hadPrevEnv_ = false;
    bool valid_ = false;
};

} // namespace gn::test
