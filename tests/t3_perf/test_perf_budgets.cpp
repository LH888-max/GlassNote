#include "catch_amalgamated.hpp"

#include "domain/app_settings.h"
#include "domain/note_model.h"
#include "glass_gfx/d2d_device_hub.h"
#include "glass_gfx/glass_window.h"
#include "kit/theme_tokens.h"
#include "note/note_chrome_controller.h"
#include "shell/glass_style_adapter.h"
#include "support/fake_clock.h"
#include "support/test_sandbox.h"
#include "win32/process_metrics.h"
#include "win32/win_handle.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace gn;

struct ChildProcessResult {
    bool started = false;
    bool timedOut = false;
    uint32_t exitCode = 999u;
    std::string stdoutText;
    std::string error;
};

[[nodiscard]] std::filesystem::path locateGlassNoteExe() {
    wchar_t envBuf[1024]{};
    const DWORD envLen = ::GetEnvironmentVariableW(L"GN_TEST_APP_EXE", envBuf, 1024u);
    if (envLen > 0u && envLen < 1024u) {
        std::filesystem::path p(envBuf);
        if (std::filesystem::exists(p)) {
            return p;
        }
    }
    wchar_t selfBuf[1024]{};
    const DWORD selfLen = ::GetModuleFileNameW(nullptr, selfBuf, 1024u);
    if (selfLen > 0u && selfLen < 1024u) {
        std::filesystem::path sibling = std::filesystem::path(selfBuf).parent_path() / L"GlassNote.exe";
        if (std::filesystem::exists(sibling)) {
            return sibling;
        }
    }
    return {};
}

class ScopedEnvVar final {
public:
    ScopedEnvVar(const wchar_t* name, const std::wstring& value) : name_(name) {
        const DWORD needed = ::GetEnvironmentVariableW(name_, nullptr, 0u);
        if (needed > 0u) {
            std::wstring prev(needed, L'\0');
            const DWORD written = ::GetEnvironmentVariableW(name_, prev.data(), needed);
            if (written > 0u && written < needed) {
                prev.resize(written);
                prevValue_ = std::move(prev);
            }
        }
        (void)::SetEnvironmentVariableW(name_, value.c_str());
    }

    ~ScopedEnvVar() {
        if (prevValue_.has_value()) {
            (void)::SetEnvironmentVariableW(name_, prevValue_->c_str());
        } else {
            (void)::SetEnvironmentVariableW(name_, nullptr);
        }
    }

    ScopedEnvVar(const ScopedEnvVar&) = delete;
    ScopedEnvVar& operator=(const ScopedEnvVar&) = delete;

private:
    const wchar_t* name_ = nullptr;
    std::optional<std::wstring> prevValue_;
};

void drainAvailablePipe(HANDLE readPipe, std::string& out) {
    char buf[1024]{};
    DWORD avail = 0;
    while (::PeekNamedPipe(readPipe, nullptr, 0u, nullptr, &avail, nullptr) && avail > 0u) {
        DWORD toRead = std::min<DWORD>(avail, static_cast<DWORD>(sizeof(buf)));
        DWORD got = 0;
        if (!::ReadFile(readPipe, buf, toRead, &got, nullptr) || got == 0u) {
            break;
        }
        out.append(buf, got);
    }
}

[[nodiscard]] ChildProcessResult runGlassNoteWithArgs(
    const std::filesystem::path& exePath,
    const std::wstring& args,
    const std::filesystem::path& sandboxDir,
    uint32_t timeoutMs = 15000u) {
    ChildProcessResult res{};
    if (sandboxDir.empty()) {
        res.error = "Refusing to launch GlassNote.exe with empty sandboxDir";
        return res;
    }

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE rawRead = nullptr;
    HANDLE rawWrite = nullptr;
    if (!::CreatePipe(&rawRead, &rawWrite, &sa, 0)) {
        res.error = "CreatePipe failed";
        return res;
    }
    platform::win32::UniqueHandle readPipe(rawRead);
    platform::win32::UniqueHandle writePipe(rawWrite);
    (void)::SetHandleInformation(readPipe.get(), HANDLE_FLAG_INHERIT, 0);

    std::wstring cmdLine = L"\"" + exePath.wstring() + L"\" " + args;
    std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
    mutableCmd.push_back(L'\0');

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = writePipe.get();
    si.hStdError = writePipe.get();
    si.hStdInput = ::GetStdHandle(STD_INPUT_HANDLE);

    PROCESS_INFORMATION pi{};
    BOOL ok = FALSE;
    {
        // RAII-scoped override prevents host %LOCALAPPDATA% pollution even on unwind.
        ScopedEnvVar scopedDataDir(L"GLASSNOTE_DATA_DIR", sandboxDir.wstring());
        ok = ::CreateProcessW(
            exePath.c_str(),
            mutableCmd.data(),
            nullptr,
            nullptr,
            TRUE,
            CREATE_NO_WINDOW,
            nullptr,
            exePath.parent_path().c_str(),
            &si,
            &pi);
    }

    if (!ok) {
        res.error = "CreateProcessW failed with err=" + std::to_string(::GetLastError());
        return res;
    }
    res.started = true;
    platform::win32::UniqueHandle hProc(pi.hProcess);
    platform::win32::UniqueHandle hThread(pi.hThread);
    // Close our copy of writePipe so ReadFile sees EOF as soon as child exits.
    writePipe.reset();

    // Incrementally drain stdout/stderr while waiting so >4 KiB output can never deadlock the pipe.
    const ULONGLONG deadline = ::GetTickCount64() + static_cast<ULONGLONG>(timeoutMs);
    for (;;) {
        drainAvailablePipe(readPipe.get(), res.stdoutText);
        const DWORD waitRes = ::WaitForSingleObject(hProc.get(), 10u);
        if (waitRes == WAIT_OBJECT_0) {
            break;
        }
        if (::GetTickCount64() >= deadline) {
            res.timedOut = true;
            (void)::TerminateProcess(hProc.get(), 124u);
            (void)::WaitForSingleObject(hProc.get(), 2000u);
            break;
        }
    }

    DWORD code = 999u;
    if (::GetExitCodeProcess(hProc.get(), &code)) {
        res.exitCode = static_cast<uint32_t>(code);
    }

    char buf[1024]{};
    DWORD bytesRead = 0;
    while (::ReadFile(readPipe.get(), buf, sizeof(buf), &bytesRead, nullptr) && bytesRead > 0u) {
        res.stdoutText.append(buf, bytesRead);
    }
    return res;
}

[[nodiscard]] std::optional<double> parseDoubleMetric(std::string_view text, std::string_view key) {
    const size_t pos = text.find(key);
    if (pos == std::string_view::npos) {
        return std::nullopt;
    }
    const char* start = text.data() + pos + key.size();
    char* endPtr = nullptr;
    const double val = std::strtod(start, &endPtr);
    if (endPtr == start) {
        return std::nullopt;
    }
    return val;
}

[[nodiscard]] std::optional<std::string> parseTokenMetric(std::string_view text, std::string_view key) {
    const size_t pos = text.find(key);
    if (pos == std::string_view::npos) {
        return std::nullopt;
    }
    size_t i = pos + key.size();
    size_t j = i;
    while (j < text.size() && text[j] != ' ' && text[j] != '\r' && text[j] != '\n') {
        ++j;
    }
    if (j == i) {
        return std::nullopt;
    }
    return std::string(text.substr(i, j - i));
}

[[nodiscard]] double percentileMs(std::vector<double> samples, double p) {
    if (samples.empty()) {
        return 0.0;
    }
    std::sort(samples.begin(), samples.end());
    const size_t idx = std::min(
        samples.size() - 1u,
        static_cast<size_t>(static_cast<double>(samples.size() - 1u) * p));
    return samples[idx];
}

[[nodiscard]] gfx::OverlayDrawList buildRichNoteOverlay(
    const domain::NoteModel& note,
    const domain::AppSettings& settings,
    const ui::kit::ThemeTokens& tokens,
    ui::kit::SizeF viewportDip,
    bool openPopover) {
    test::FakeClock fakeClock;
    ui::note::NoteChromeController chrome(fakeClock);
    chrome.onHoverChanged(true, note, settings);
    fakeClock.advanceMs(tokens.toolbarRevealDelayMs + 20u);
    (void)chrome.tick(note, settings);
    for (int i = 0; i < 60; ++i) {
        if (!chrome.advanceAnimations(1.0f / 60.0f)) {
            break;
        }
    }
    if (openPopover) {
        chrome.openPopover(ui::note::NotePopoverKind::Appearance, note, settings);
    }
    ui::kit::UiDrawList uiList;
    chrome.buildDrawList(viewportDip, tokens, note, settings, uiList, nullptr);
    return shell::toOverlayDrawList(uiList);
}

} // namespace

TEST_CASE("T3 cold start, 1-window private memory, binary size, and 0 idle timers", "[t3_perf][cold_start]") {
    const auto exePath = locateGlassNoteExe();
    INFO("Located GlassNote.exe: " << exePath.string());
    REQUIRE(!exePath.empty());
    REQUIRE(std::filesystem::exists(exePath));

    const uint64_t exeBytes = std::filesystem::file_size(exePath);
    const double exeKiB = static_cast<double>(exeBytes) / 1024.0;
    const double exeMiB = exeKiB / 1024.0;
    std::printf("[T3-PERF] binary_size=%.1f KiB (%.3f MiB)\n", exeKiB, exeMiB);
    CHECK(exeBytes > 64u * 1024u);
    CHECK(exeMiB < 5.0);

    // 1. Default Liquid Glass (Tier 1 HostBackdropBrush) cold start
    {
        test::ScopedDataSandbox sandbox("t3_cold_start_tier1");
        REQUIRE(sandbox.isValid());
        const auto run = runGlassNoteWithArgs(
            exePath, L"--profile-startup --exit-after-first-frame", sandbox.path());
        INFO("stdout: " << run.stdoutText << " err: " << run.error);
        REQUIRE(run.started);
        REQUIRE_FALSE(run.timedOut);
        REQUIRE(run.exitCode == 0u);

        const auto startupMs = parseDoubleMetric(run.stdoutText, "startup_total_ms=");
        const auto privateMiB = parseDoubleMetric(run.stdoutText, "private_mib=");
        const auto frameMs = parseDoubleMetric(run.stdoutText, "frame_ms=");
        const auto timers = parseDoubleMetric(run.stdoutText, "timers=");
        const auto windows = parseDoubleMetric(run.stdoutText, "windows=");
        const auto gdi = parseDoubleMetric(run.stdoutText, "gdi=");
        const auto user = parseDoubleMetric(run.stdoutText, "user=");
        const auto handles = parseDoubleMetric(run.stdoutText, "handles=");
        const auto hostBackdrop = parseDoubleMetric(run.stdoutText, "host_backdrop=");
        const auto blurActive = parseDoubleMetric(run.stdoutText, "blur_active=");
        const auto tier = parseTokenMetric(run.stdoutText, "tier=");

        REQUIRE(startupMs.has_value());
        REQUIRE(privateMiB.has_value());
        REQUIRE(frameMs.has_value());
        REQUIRE(timers.has_value());
        REQUIRE(windows.has_value());
        REQUIRE(gdi.has_value());
        REQUIRE(user.has_value());
        REQUIRE(handles.has_value());
        REQUIRE(blurActive.has_value());
        REQUIRE(tier.has_value());

        std::printf(
            "[T3-PERF] cold_start: total=%.0f ms, 1win_private=%.2f MiB, cold_frame=%.3f ms, "
            "timers=%.0f, gdi=%.0f, user=%.0f, handles=%.0f, tier=%s, host_backdrop=%.0f, blur_active=%.0f\n",
            *startupMs, *privateMiB, *frameMs, *timers,
            *gdi, *user, *handles,
            tier->c_str(), hostBackdrop.value_or(-1.0), *blurActive);
        std::fflush(stdout);

        CHECK(*startupMs > 0.0);
        CHECK(*startupMs < 150.0);
        CHECK(*privateMiB > 0.0);
        CHECK(*privateMiB < 15.0);
        CHECK(*frameMs > 0.0);
        CHECK(*timers == 0.0);
        CHECK(*windows == 1.0);
        CHECK(*gdi > 0.0);
        CHECK(*user > 0.0);
        CHECK(*handles > 0.0);
        CHECK(*tier != "Unknown");
        if (hostBackdrop.value_or(0.0) > 0.5) {
            CHECK(*blurActive == 1.0);
        }
    }

    // 2. Tier 3 HighContrastSolid (--solid) fallback cold start verification
    {
        test::ScopedDataSandbox sandbox("t3_cold_start_tier3");
        REQUIRE(sandbox.isValid());
        const auto run = runGlassNoteWithArgs(
            exePath, L"--solid --profile-startup --exit-after-first-frame", sandbox.path());
        INFO("Tier 3 stdout: " << run.stdoutText << " err: " << run.error);
        REQUIRE(run.started);
        REQUIRE_FALSE(run.timedOut);
        REQUIRE(run.exitCode == 0u);

        const auto privateMiB = parseDoubleMetric(run.stdoutText, "private_mib=");
        const auto timers = parseDoubleMetric(run.stdoutText, "timers=");
        const auto tier = parseTokenMetric(run.stdoutText, "tier=");
        REQUIRE(privateMiB.has_value());
        REQUIRE(timers.has_value());
        REQUIRE(tier.has_value());
        CHECK(*tier == "HighContrastSolid");
        CHECK(*timers == 0.0);
        CHECK(*privateMiB < 15.0);
    }
}

TEST_CASE("T3 200% DPI steady-state frame duration budget (< 4.0 ms)", "[t3_perf][frame_time]") {
    gfx::D2DDeviceHub hub;
    std::string err;
    REQUIRE(hub.initialize({false, false}, err));

    domain::AppSettings settings{};
    domain::NoteModel note{};
    note.id = "t3_frame_note";
    note.tint = domain::NoteTint::Mist;
    note.content = "GlassNote 200% DPI 稳态帧率测试\r\n- [ ] 菲涅尔高光\r\n- [x] Direct2D 覆盖层";

    const auto tokens = ui::kit::defaultThemeTokens(true);
    const auto style = shell::makeGlassSurfaceStyle(
        tokens, note.tint, gfx::BackdropTier::DirectComposition,
        domain::effectiveActiveOpacity(note, settings));
    const ui::kit::SizeF logicalDip{300.0f, 280.0f};
    const auto overlay = buildRichNoteOverlay(note, settings, tokens, logicalDip, true);
    REQUIRE(!overlay.empty());

    // 1. Offscreen 200% DPI (600x560 px) Glass + Full Chrome Popover Overlay steady-state
    gfx::GlassFrameInput frame{};
    frame.widthPx = 600;
    frame.heightPx = 560;
    frame.dpiScale = 2.0f;
    frame.cursorHovering = true;
    frame.cursorDipX = 148.0f;
    frame.cursorDipY = 64.0f;
    frame.focused = true;
    frame.showTopDragHint = true;
    frame.applyOpacityInShader = true;
    frame.style = style;

    for (int i = 0; i < 5; ++i) {
        const auto warm = hub.renderOffscreenGlassWithOverlay(frame, overlay);
        REQUIRE(warm.ok);
    }

    std::vector<double> offscreenSamples;
    offscreenSamples.reserve(60);
    for (int i = 0; i < 60; ++i) {
        frame.cursorDipX = 80.0f + static_cast<float>((i * 7) % 160);
        const auto res = hub.renderOffscreenGlassWithOverlay(frame, overlay);
        REQUIRE(res.ok);
        offscreenSamples.push_back(res.renderDurationMs);
    }
    const double offMedian = percentileMs(offscreenSamples, 0.50);
    const double offP95 = percentileMs(offscreenSamples, 0.95);

    // 2. Live real GlassNoteWindow at 600x560 physical pixels (200% DPI pixel workload)
    gfx::GlassWindowConfig cfg{};
    cfg.windowTitle = "GlassNote T3 Frame";
    cfg.initialPhysicalBounds = {120, 120, 600, 560};
    cfg.enableRichEdit = true;
    cfg.showInTaskbar = false;

    gfx::GlassNoteWindow win;
    REQUIRE(win.create(hub, cfg, style, {}, err));
    const float hostDpi = win.dpiScale();
    const ui::kit::SizeF liveLogicalDip{600.0f / hostDpi, 560.0f / hostDpi};
    const auto liveOverlay = buildRichNoteOverlay(note, settings, tokens, liveLogicalDip, true);
    REQUIRE(!liveOverlay.empty());
    if (auto* txt = win.textSurface()) {
        txt->setTextUtf8(note.content);
        txt->setFont(domain::effectiveFont(note, settings));
    }
    win.setOverlayDrawList(liveOverlay, false);
    win.show(false);
    gfx::GlassEventLoop::pumpPendingMessages();

    for (int i = 0; i < 5; ++i) {
        const uint64_t beforeCount = win.renderedFrameCount();
        win.paintNow();
        REQUIRE(win.renderedFrameCount() == beforeCount + 1u);
    }
    std::vector<double> liveSamples;
    liveSamples.reserve(40);
    for (int i = 0; i < 40; ++i) {
        const uint64_t beforeCount = win.renderedFrameCount();
        win.paintNow();
        REQUIRE(win.renderedFrameCount() == beforeCount + 1u);
        liveSamples.push_back(win.lastFrameDurationMs());
    }
    const double liveMedian = percentileMs(liveSamples, 0.50);
    const double liveP95 = percentileMs(liveSamples, 0.95);
    const uint32_t idleTimers = win.activeTimerCount();

    win.destroy();
    gfx::GlassEventLoop::pumpPendingMessages();
    hub.shutdown();

    std::printf(
        "[T3-PERF] frame_time_200dpi: offscreen_200pct_p50=%.3f ms offscreen_200pct_p95=%.3f ms | "
        "live_600x560_dpi=%.2f_p50=%.3f ms p95=%.3f ms | idle_timers=%u\n",
        offMedian, offP95, hostDpi, liveMedian, liveP95, idleTimers);
    std::fflush(stdout);

    CHECK(offMedian > 0.0);
    CHECK(offMedian < 4.0);
    CHECK(offP95 < 6.0);
    CHECK(liveMedian > 0.0);
    CHECK(liveMedian < 4.0);
    CHECK(liveP95 < 8.0);
    CHECK(idleTimers == 0u);
}

TEST_CASE("T3 50-round open/close zero GDI/USER/Handle leak", "[t3_perf][zero_leak]") {
    gfx::D2DDeviceHub hub;
    std::string err;
    REQUIRE(hub.initialize({false, false}, err));

    domain::AppSettings settings{};
    domain::NoteModel note{};
    note.id = "t3_leak_note";
    note.tint = domain::NoteTint::Sage;
    note.content = "50 轮开合零泄漏测试：确保 GDI / USER / 内核句柄严格归零回收。";
    const auto tokens = ui::kit::defaultThemeTokens(false);
    const auto style = shell::makeGlassSurfaceStyle(
        tokens, note.tint, gfx::BackdropTier::DirectComposition,
        domain::effectiveActiveOpacity(note, settings));
    const auto overlay = buildRichNoteOverlay(note, settings, tokens, {300.0f, 260.0f}, false);
    REQUIRE(!overlay.empty());

    auto runOneCycle = [&](bool withRichEdit, int idx) {
        gfx::GlassWindowConfig cfg{};
        cfg.windowTitle = "GlassNote Leak Cycle";
        cfg.initialPhysicalBounds = {140 + (idx % 5) * 12, 140 + (idx % 5) * 12, 360, 300};
        cfg.enableRichEdit = withRichEdit;
        cfg.showInTaskbar = false;

        gfx::GlassNoteWindow win;
        REQUIRE(win.create(hub, cfg, style, {}, err));
        if (withRichEdit && win.textSurface() != nullptr) {
            win.textSurface()->setTextUtf8(note.content);
        }
        win.setOverlayDrawList(overlay, false);
        win.show(false);
        win.paintNow();
        REQUIRE(win.renderedFrameCount() >= 1u);
        CHECK(win.activeTimerCount() == 0u);
        win.destroy();
        gfx::GlassEventLoop::pumpPendingMessages();
    };

    // Warm up 4 cycles (2 RichEdit + 2 Panel) so OS/DWrite/MSFTEDIT process caches stabilize.
    for (int i = 0; i < 4; ++i) {
        runOneCycle((i % 2) == 0, i);
    }
    ::Sleep(30);
    gfx::GlassEventLoop::pumpPendingMessages();

    const auto before = platform::queryCurrentProcessMetrics();
    REQUIRE(before.gdiObjects > 0u);
    REQUIRE(before.userObjects > 0u);
    REQUIRE(before.handleCount > 0u);
    REQUIRE(before.privateBytes > 0u);

    constexpr int kRounds = 50;
    for (int i = 0; i < kRounds; ++i) {
        runOneCycle((i % 2) == 0, i);
    }
    ::Sleep(50);
    gfx::GlassEventLoop::pumpPendingMessages();

    const auto after = platform::queryCurrentProcessMetrics();
    const int64_t deltaGdi = static_cast<int64_t>(after.gdiObjects) - static_cast<int64_t>(before.gdiObjects);
    const int64_t deltaUser = static_cast<int64_t>(after.userObjects) - static_cast<int64_t>(before.userObjects);
    const int64_t deltaHandles = static_cast<int64_t>(after.handleCount) - static_cast<int64_t>(before.handleCount);
    const double deltaPrivateMiB = after.privateMiB() - before.privateMiB();

    hub.shutdown();

    std::printf(
        "[T3-PERF] zero_leak_50_rounds: before(gdi=%u user=%u handles=%u priv=%.2f MiB) -> "
        "after(gdi=%u user=%u handles=%u priv=%.2f MiB) | delta(gdi=%lld user=%lld handles=%lld priv=%+.2f MiB)\n",
        before.gdiObjects, before.userObjects, before.handleCount, before.privateMiB(),
        after.gdiObjects, after.userObjects, after.handleCount, after.privateMiB(),
        static_cast<long long>(deltaGdi),
        static_cast<long long>(deltaUser),
        static_cast<long long>(deltaHandles),
        deltaPrivateMiB);
    std::fflush(stdout);

    CHECK(deltaGdi <= 2);
    CHECK(deltaUser <= 2);
    CHECK(deltaHandles <= 4);
    CHECK(deltaPrivateMiB < 3.0);
}

TEST_CASE("T3 10-window shared-device private memory budget (< 25 MiB)", "[t3_perf][ten_windows]") {
    gfx::D2DDeviceHub hub;
    std::string err;
    REQUIRE(hub.initialize({false, false}, err));

    constexpr std::array<domain::NoteTint, 6> kTints = {
        domain::NoteTint::Frost,
        domain::NoteTint::Sunbeam,
        domain::NoteTint::Mist,
        domain::NoteTint::Sage,
        domain::NoteTint::Blush,
        domain::NoteTint::Lavender,
    };

    domain::AppSettings settings{};
    std::vector<std::unique_ptr<gfx::GlassNoteWindow>> windows;
    windows.reserve(10);

    for (size_t i = 0; i < 10u; ++i) {
        domain::NoteModel note{};
        note.id = "t3_win_" + std::to_string(i);
        note.tint = kTints[i % kTints.size()];
        note.content = "便签 #" + std::to_string(i + 1u)
            + " · Liquid Glass 多窗共享单设备池内存压测\r\n- [ ] 检查透明质感与可读性";

        const bool dark = (i % 2u) == 1u;
        const auto tokens = ui::kit::defaultThemeTokens(dark);
        const auto style = shell::makeGlassSurfaceStyle(
            tokens, note.tint, gfx::BackdropTier::DirectComposition,
            domain::effectiveActiveOpacity(note, settings));
        const auto overlay = buildRichNoteOverlay(note, settings, tokens, {300.0f, 260.0f}, false);
        REQUIRE(!overlay.empty());

        gfx::GlassWindowConfig cfg{};
        cfg.windowTitle = "GlassNote #" + std::to_string(i + 1u);
        cfg.initialPhysicalBounds = {
            80 + static_cast<int32_t>((i % 5u) * 44u),
            80 + static_cast<int32_t>((i / 5u) * 48u),
            360,
            300,
        };
        cfg.enableRichEdit = true;
        cfg.showInTaskbar = false;

        auto win = std::make_unique<gfx::GlassNoteWindow>();
        REQUIRE(win->create(hub, cfg, style, {}, err));
        if (auto* txt = win->textSurface()) {
            txt->setTextUtf8(note.content);
            txt->setFont(domain::effectiveFont(note, settings));
        }
        win->setOverlayDrawList(overlay, false);
        win->show(false);
        win->paintNow();
        windows.push_back(std::move(win));
    }

    gfx::GlassEventLoop::pumpPendingMessages();

    uint32_t totalActiveTimers = 0u;
    uint32_t hostBackdropCount = 0u;
    for (const auto& w : windows) {
        REQUIRE(w->isCreated());
        REQUIRE(w->renderedFrameCount() >= 1u);
        totalActiveTimers += w->activeTimerCount();
        if (w->isUsingHostBackdrop()) {
            ++hostBackdropCount;
        }
    }

    const auto metrics = platform::queryCurrentProcessMetrics();
    std::printf(
        "[T3-PERF] ten_windows: count=%zu private=%.2f MiB working_set=%.2f MiB "
        "gdi=%u user=%u handles=%u timers=%u host_backdrop=%u/10\n",
        windows.size(), metrics.privateMiB(), metrics.workingSetMiB(),
        metrics.gdiObjects, metrics.userObjects, metrics.handleCount,
        totalActiveTimers, hostBackdropCount);
    std::fflush(stdout);

    CHECK(totalActiveTimers == 0u);
    CHECK(metrics.privateMiB() > 0.0);
    CHECK(metrics.privateMiB() < 25.0);

    for (auto& w : windows) {
        w->destroy();
    }
    windows.clear();
    gfx::GlassEventLoop::pumpPendingMessages();
    hub.shutdown();
}

namespace {

LRESULT CALLBACK checkerBgWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC hdc = ::BeginPaint(hwnd, &ps);
        RECT rc{};
        ::GetClientRect(hwnd, &rc);
        HBRUSH whiteBr = static_cast<HBRUSH>(::GetStockObject(WHITE_BRUSH));
        HBRUSH blackBr = static_cast<HBRUSH>(::GetStockObject(BLACK_BRUSH));
        for (int y = 0; y < rc.bottom; y += 8) {
            for (int x = 0; x < rc.right; x += 8) {
                RECT cell{x, y, x + 8, y + 8};
                ::FillRect(hdc, &cell, (((x / 8) + (y / 8)) % 2 == 0) ? whiteBr : blackBr);
            }
        }
        ::EndPaint(hwnd, &ps);
        return 0;
    }
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

struct ScreenRectStats {
    double edgeMeanAbsDiff = -1.0;
    double meanLuma = -1.0;
};

[[nodiscard]] ScreenRectStats measureScreenRectStats(int x, int y, int w, int h) {
    HDC screenDc = ::GetDC(nullptr);
    if (screenDc == nullptr) return {};
    HDC memDc = ::CreateCompatibleDC(screenDc);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP dib = ::CreateDIBSection(memDc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ oldObj = ::SelectObject(memDc, dib);
    ::BitBlt(memDc, 0, 0, w, h, screenDc, x, y, SRCCOPY | CAPTUREBLT);

    double sumDiff = 0.0;
    double sumLuma = 0.0;
    size_t diffCount = 0;
    size_t lumaCount = 0;
    const auto* px = static_cast<const uint8_t*>(bits);
    if (px != nullptr) {
        for (int r = 0; r < h; ++r) {
            for (int c = 0; c < w; ++c) {
                const size_t i = (static_cast<size_t>(r) * static_cast<size_t>(w) + static_cast<size_t>(c)) * 4u;
                const double l = 0.114 * px[i] + 0.587 * px[i + 1] + 0.299 * px[i + 2];
                sumLuma += l;
                ++lumaCount;
                if (c > 0) {
                    const size_t ip = i - 4u;
                    const double lp = 0.114 * px[ip] + 0.587 * px[ip + 1] + 0.299 * px[ip + 2];
                    sumDiff += std::abs(l - lp);
                    ++diffCount;
                }
            }
        }
    }
    ::SelectObject(memDc, oldObj);
    ::DeleteObject(dib);
    ::DeleteDC(memDc);
    ::ReleaseDC(nullptr, screenDc);
    return {
        diffCount > 0 ? (sumDiff / static_cast<double>(diffCount)) : -1.0,
        lumaCount > 0 ? (sumLuma / static_cast<double>(lumaCount)) : -1.0,
    };
}

} // namespace

TEST_CASE("T3 live desktop blur variance confirms real HostBackdropBrush blur", "[t3_perf][live_blur]") {
    (void)::SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    static const bool bgRegistered = []() {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = &checkerBgWndProc;
        wc.hInstance = ::GetModuleHandleW(nullptr);
        wc.lpszClassName = L"GlassNoteT3CheckerBg";
        return ::RegisterClassExW(&wc) != 0 || ::GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
    }();
    REQUIRE(bgRegistered);

    const int originX = 160;
    const int originY = 160;
    HWND bgHwnd = ::CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        L"GlassNoteT3CheckerBg", L"CheckerBg",
        WS_POPUP | WS_VISIBLE,
        originX, originY, 440, 320,
        nullptr, nullptr, ::GetModuleHandleW(nullptr), nullptr);
    REQUIRE(bgHwnd != nullptr);
    ::ShowWindow(bgHwnd, SW_SHOWNOACTIVATE);
    ::UpdateWindow(bgHwnd);

    gfx::D2DDeviceHub hub;
    std::string err;
    REQUIRE(hub.initialize({false, false}, err));

    const auto tokens = ui::kit::defaultThemeTokens(true);
    auto style = shell::makeGlassSurfaceStyle(
        tokens, domain::NoteTint::Frost, gfx::BackdropTier::DirectComposition, 0.94f);

    gfx::GlassWindowConfig cfg{};
    cfg.windowTitle = "GlassNote Blur Verify";
    cfg.initialPhysicalBounds = {originX + 40, originY + 40, 300, 220};
    cfg.alwaysOnTop = true;
    cfg.enableRichEdit = true;
    cfg.showInTaskbar = false;

    gfx::GlassNoteWindow win;
    REQUIRE(win.create(hub, cfg, style, {}, err));
    win.show(false);
    win.paintNow();
    ::Sleep(250);
    gfx::GlassEventLoop::pumpPendingMessages();
    win.paintNow();
    ::Sleep(150);
    gfx::GlassEventLoop::pumpPendingMessages();

    // Test at inactive opacity (0.72) too: rootVisual MUST stay 1.0f so ZERO raw unblurred desktop leaks!
    win.setOpacity(0.72f);
    win.paintNow();
    ::Sleep(150);
    gfx::GlassEventLoop::pumpPendingMessages();

    // Sample exposed checkerboard strip on right edge vs interior of GlassNote window
    const auto rawStats = measureScreenRectStats(originX + 356, originY + 60, 64, 140);
    const auto glassStats = measureScreenRectStats(originX + 100, originY + 90, 140, 120);
    const double rawEdge = rawStats.edgeMeanAbsDiff;
    const double glassEdge = glassStats.edgeMeanAbsDiff;
    const double ratio = (rawEdge > 1e-3) ? (glassEdge / rawEdge) : 1.0;

    std::printf(
        "[T3-BLUR] host_backdrop=%d blur_active=%d diag=%s | raw_edge=%.2f glass_edge=%.2f ratio=%.3f luma=%.1f\n",
        win.isUsingHostBackdrop() ? 1 : 0,
        win.hasActiveBlurEffect() ? 1 : 0,
        win.backdropDiagnostic().c_str(),
        rawEdge, glassEdge, ratio, glassStats.meanLuma);
    std::fflush(stdout);

    win.destroy();
    ::DestroyWindow(bgHwnd);
    gfx::GlassEventLoop::pumpPendingMessages();
    hub.shutdown();

    CHECK(rawEdge > 15.0);
    CHECK(glassEdge < rawEdge * 0.12); // Strict zero-ghosting even at 0.72 inactive opacity
    CHECK(glassStats.meanLuma > 38.0); // Proves real desktop luminance transmits through blur (not black fallback)
}
