#pragma once

#include "storage/file_ops.h"

#include <cstdint>
#include <string>

namespace gn::test {

// Fault-injecting wrapper around LocalFileOps for deterministic crash/corruption T1 tests.
class FaultInjectingFileOps final : public storage::IFileOps {
public:
    bool failNextWrite = false;
    bool writePartialBeforeFail = false;
    bool failNextReplace = false;
    uint64_t failWriteOnCall = 0;   // 1-based writeCalls trigger when > 0
    uint64_t failReplaceOnCall = 0; // 1-based replaceCalls trigger when > 0
    std::string failWriteExactFilename;
    std::string failReplaceExactFilename;

    uint64_t writeCalls = 0;
    uint64_t replaceCalls = 0;
    uint64_t readCalls = 0;

    [[nodiscard]] bool ensureDirectory(
        const std::filesystem::path& dir, std::string& error) override {
        return inner_.ensureDirectory(dir, error);
    }

    [[nodiscard]] bool writeAndFlush(
        const std::filesystem::path& path, std::string_view bytes, std::string& error) override {
        ++writeCalls;
        const std::string leaf = path.filename().string();
        const bool matchExact = !failWriteExactFilename.empty() && leaf == failWriteExactFilename;
        const bool matchNth = failWriteOnCall > 0 && writeCalls == failWriteOnCall;
        if (failNextWrite || matchExact || matchNth) {
            failNextWrite = false;
            if (matchNth) {
                failWriteOnCall = 0;
            }
            if (writePartialBeforeFail && !bytes.empty()) {
                std::string ignoreErr;
                const size_t half = bytes.size() / 2;
                (void)inner_.writeAndFlush(path, bytes.substr(0, half > 0 ? half : 1), ignoreErr);
            }
            error = "Injected writeAndFlush failure";
            return false;
        }
        return inner_.writeAndFlush(path, bytes, error);
    }

    [[nodiscard]] bool atomicReplace(
        const std::filesystem::path& src,
        const std::filesystem::path& dst,
        std::string& error) override {
        ++replaceCalls;
        const std::string dstLeaf = dst.filename().string();
        const bool matchExact = !failReplaceExactFilename.empty() && dstLeaf == failReplaceExactFilename;
        const bool matchNth = failReplaceOnCall > 0 && replaceCalls == failReplaceOnCall;
        if (failNextReplace || matchExact || matchNth) {
            failNextReplace = false;
            if (matchNth) {
                failReplaceOnCall = 0;
            }
            error = "Injected atomicReplace failure";
            return false;
        }
        return inner_.atomicReplace(src, dst, error);
    }

    [[nodiscard]] bool readAll(
        const std::filesystem::path& path,
        std::string& outBytes,
        std::string& error) const override {
        ++const_cast<FaultInjectingFileOps*>(this)->readCalls;
        return inner_.readAll(path, outBytes, error);
    }

    [[nodiscard]] bool exists(const std::filesystem::path& path) const noexcept override {
        return inner_.exists(path);
    }

    bool removeFile(const std::filesystem::path& path) noexcept override {
        return inner_.removeFile(path);
    }

    void resetFaults() noexcept {
        failNextWrite = false;
        writePartialBeforeFail = false;
        failNextReplace = false;
        failWriteOnCall = 0;
        failReplaceOnCall = 0;
        failWriteExactFilename.clear();
        failReplaceExactFilename.clear();
    }

    void resetCounters() noexcept {
        writeCalls = 0;
        replaceCalls = 0;
        readCalls = 0;
    }

private:
    storage::LocalFileOps inner_;
};

} // namespace gn::test
