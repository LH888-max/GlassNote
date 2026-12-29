#include "catch_amalgamated.hpp"

#include "storage/archive_store.h"
#include "storage/atomic_json_writer.h"
#include "storage/cached_preferences.h"
#include "storage/data_paths.h"
#include "storage/debounced_saver.h"
#include "storage/json_codec.h"
#include "storage/note_repository.h"
#include "support/fake_clock.h"
#include "support/fault_file_ops.h"
#include "support/test_sandbox.h"

#include <filesystem>
#include <string>
#include <vector>

using namespace gn::domain;
using namespace gn::storage;
using namespace gn::test;

namespace {

NoteModel makeSampleNote(std::string id, std::string content, NoteTint tint = NoteTint::Mist) {
    NoteModel n;
    n.id = std::move(id);
    n.title = "标题-" + n.id;
    n.content = std::move(content);
    n.tint = tint;
    n.bounds = {-1200, 80, 340, 290};
    n.alwaysOnTop = true;
    n.dockEdge = DockEdge::Left;
    n.dockCollapsed = true;
    n.dockOffsetDip = 240;
    n.customFont = FontSpec{"Microsoft YaHei UI", 16.0f};
    n.activeOpacityOverride = 0.90f;
    n.inactiveOpacityOverride = 0.65f;
    n.createdAtMs = 1700000001000LL;
    n.updatedAtMs = 1700000002000LL;
    n.revision = 4;
    return n;
}

} // namespace

TEST_CASE("DataPaths respects GLASSNOTE_DATA_DIR sandbox including Unicode paths", "[storage]") {
    ScopedDataSandbox sandbox("gn_路径_测试");
    REQUIRE(sandbox.isValid());

    const DataPaths paths = resolveDataPaths();
    REQUIRE(paths.rootDir == sandbox.path());
    REQUIRE(paths.notesFile == sandbox.path() / "notes.json");
    REQUIRE(paths.archiveFile == sandbox.path() / "archive.json");
    REQUIRE(paths.settingsFile == sandbox.path() / "settings.json");

    // Verify full roundtrip write & read inside non-ASCII Unicode directory on Windows.
    LocalFileOps fileOps;
    JsonNoteRepository repo(paths.notesFile, fileOps);
    std::string err;
    REQUIRE(repo.saveAll({makeSampleNote("u1", "中文路径写入校验")}, err));
    std::vector<NoteModel> loaded;
    REQUIRE(repo.loadAll(loaded).status == LoadStatus::Ok);
    REQUIRE(loaded.size() == 1);
    REQUIRE(loaded[0].content == "中文路径写入校验");
}

TEST_CASE("AtomicJsonWriter enforces atomic replace, .bak rotation, and zero orphan .tmp on faults", "[storage]") {
    ScopedDataSandbox sandbox("gn_atomic");
    FaultInjectingFileOps fileOps;
    AtomicJsonWriter writer(fileOps);

    const auto target = sandbox.path() / "notes.json";
    const auto tmp = AtomicJsonWriter::tempPathFor(target);
    const auto bak = AtomicJsonWriter::backupPathFor(target);

    const std::string v1 = R"({"schemaVersion":1,"notes":[{"id":"n1","content":"first"}]})";
    const std::string v2 = R"({"schemaVersion":1,"notes":[{"id":"n1","content":"second"}]})";
    const std::string v3 = R"({"schemaVersion":1,"notes":[{"id":"n1","content":"third"}]})";

    std::string err;
    REQUIRE(writer.writeAtomic(target, v1, err));
    REQUIRE(fileOps.exists(target));
    REQUIRE_FALSE(fileOps.exists(tmp));
    REQUIRE_FALSE(fileOps.exists(bak));

    // Second write rotates v1 into .bak.
    REQUIRE(writer.writeAtomic(target, v2, err));
    REQUIRE(fileOps.exists(bak));
    REQUIRE_FALSE(fileOps.exists(tmp));

    std::string bakContent;
    REQUIRE(fileOps.readAll(bak, bakContent, err));
    REQUIRE(bakContent == v1);

    // Fault 1: truncated write + crash before flush -> target stays v2, ZERO orphan .tmp.
    fileOps.failNextWrite = true;
    fileOps.writePartialBeforeFail = true;
    REQUIRE_FALSE(writer.writeAtomic(target, v3, err));
    REQUIRE_FALSE(fileOps.exists(tmp));

    std::string intactTarget;
    REQUIRE(fileOps.readAll(target, intactTarget, err));
    REQUIRE(intactTarget == v2);

    // Fault 2: atomicReplace fails on an EXISTING target -> target stays v2, .bak stays rotated v2/valid, ZERO orphan .tmp.
    fileOps.resetFaults();
    fileOps.failReplaceExactFilename = "notes.json";
    REQUIRE_FALSE(writer.writeAtomic(target, v3, err));
    fileOps.resetFaults();
    REQUIRE_FALSE(fileOps.exists(tmp));
    REQUIRE_FALSE(fileOps.exists(sandbox.path() / "notes.json.bak.tmp"));
    REQUIRE(fileOps.readAll(target, intactTarget, err));
    REQUIRE(intactTarget == v2);

    // Fault 3: .bak.tmp -> .bak replace fails -> primary write still succeeds cleanly and zero .bak.tmp orphan remains.
    fileOps.failReplaceExactFilename = "notes.json.bak";
    REQUIRE(writer.writeAtomic(target, v3, err));
    fileOps.resetFaults();
    REQUIRE_FALSE(fileOps.exists(sandbox.path() / "notes.json.bak.tmp"));
    REQUIRE(fileOps.readAll(target, intactTarget, err));
    REQUIRE(intactTarget == v3);
}

TEST_CASE("JsonNoteRepository recovers automatically from truncated, 0-byte, and corrupt JSON via .bak", "[storage]") {
    ScopedDataSandbox sandbox("gn_recovery");
    LocalFileOps fileOps;
    const auto notesPath = sandbox.path() / "notes.json";
    const auto bakPath = AtomicJsonWriter::backupPathFor(notesPath);
    JsonNoteRepository repo(notesPath, fileOps);

    std::string err;
    const std::vector<NoteModel> v1 = {makeSampleNote("n1", "版本一 🚀\r\n保留换行")};
    const std::vector<NoteModel> v2 = {makeSampleNote("n1", "版本二 ✨\r\n最新正文")};
    REQUIRE(repo.saveAll(v1, err));
    REQUIRE(repo.saveAll(v2, err));

    // Case 1: Truncated primary JSON -> auto-recovers v1 from .bak.
    REQUIRE(fileOps.writeAndFlush(notesPath, R"({"schemaVersion":1,"notes":[{"id":)", err));
    std::vector<NoteModel> loaded;
    LoadOutcome outcome = repo.loadAll(loaded);
    REQUIRE(outcome.status == LoadStatus::RecoveredFromBackup);
    REQUIRE(loaded.size() == 1);
    REQUIRE(loaded[0] == v1[0]);

    // Case 2: 0-byte primary JSON -> auto-recovers v1 from .bak.
    REQUIRE(fileOps.writeAndFlush(notesPath, "", err));
    outcome = repo.loadAll(loaded);
    REQUIRE(outcome.status == LoadStatus::RecoveredFromBackup);
    REQUIRE(loaded.size() == 1);
    REQUIRE(loaded[0].content == v1[0].content);

    // Anti-.bak-poisoning: saving v2 while primary is 0-byte corrupt must NOT overwrite good .bak with 0 bytes!
    REQUIRE(repo.saveAll(v2, err));
    std::string bakBytes;
    REQUIRE(fileOps.readAll(bakPath, bakBytes, err));
    REQUIRE_FALSE(bakBytes.empty());
    std::vector<NoteModel> parsedBak;
    REQUIRE(deserializeNotesJson(bakBytes, parsedBak, err));
    REQUIRE(parsedBak.size() == 1);
    REQUIRE(parsedBak[0].content == v1[0].content);

    // Case 3: Wrong schema primary JSON -> recovers from .bak AND saving does NOT poison good .bak! (P0-1 regression)
    REQUIRE(fileOps.writeAndFlush(notesPath, R"({"hello":"world"})", err));
    outcome = repo.loadAll(loaded);
    REQUIRE(outcome.status == LoadStatus::RecoveredFromBackup);
    REQUIRE(loaded.size() == 1);

    // Save v2 while primary contains syntactically valid but wrong-schema JSON:
    // good .bak (containing v1) MUST NOT be overwritten by {"hello":"world"}!
    REQUIRE(repo.saveAll(v2, err));
    REQUIRE(fileOps.readAll(bakPath, bakBytes, err));
    REQUIRE(deserializeNotesJson(bakBytes, parsedBak, err));
    REQUIRE(parsedBak.size() == 1);
    REQUIRE(parsedBak[0].content == v1[0].content);

    // Case 4: Future unsupported schemaVersion -> rejected and falls back to .bak.
    REQUIRE(fileOps.writeAndFlush(notesPath, R"({"schemaVersion":999,"notes":[]})", err));
    outcome = repo.loadAll(loaded);
    REQUIRE(outcome.status == LoadStatus::RecoveredFromBackup);
    REQUIRE(loaded.size() == 1);

    // Case 5: Both primary and .bak corrupted -> LoadStatus::Corrupted, zero crash, empty vector.
    REQUIRE(fileOps.writeAndFlush(notesPath, "{corrupt", err));
    REQUIRE(fileOps.writeAndFlush(bakPath, "<<<broken>>>", err));
    outcome = repo.loadAll(loaded);
    REQUIRE(outcome.status == LoadStatus::Corrupted);
    REQUIRE(loaded.empty());
}

TEST_CASE("JsonCodec handles 64-bit overflow integers, NaN floats, and embedded NUL bytes", "[storage]") {
    // P1-3 regression: 4294967296 must saturate to INT32_MAX/UINT32_MAX (not wrap to 0).
    const std::string extremeNoteJson =
        R"({"schemaVersion":1,"notes":[{"id":"big","bounds":{"x":2147483648,"y":-9999999999,"width":4294967296,"height":4294967296},"createdAtMs":18446744073709551615}]})";
    std::vector<NoteModel> notes;
    std::string err;
    REQUIRE(deserializeNotesJson(extremeNoteJson, notes, err));
    REQUIRE(notes.size() == 1);
    REQUIRE(notes[0].bounds.x == std::numeric_limits<int32_t>::max());
    REQUIRE(notes[0].bounds.y == std::numeric_limits<int32_t>::min());
    REQUIRE(notes[0].bounds.width == limits::kMaxNoteWidthDip);
    REQUIRE(notes[0].bounds.height == limits::kMaxNoteHeightDip);
    REQUIRE(notes[0].createdAtMs == std::numeric_limits<int64_t>::max());

    const std::string extremeSettingsJson =
        R"({"schemaVersion":1,"settings":{"saveDebounceMs":4294967296,"dockHoverDelayMs":-50}})";
    AppSettings s;
    REQUIRE(deserializeSettingsJson(extremeSettingsJson, s, err));
    REQUIRE(s.saveDebounceMs == limits::kMaxSaveDebounceMs);
    REQUIRE(s.dockHoverDelayMs == limits::kMinDockHoverDelayMs);

    // P2-4 regression: NaN/Inf floats and embedded NUL bytes serialize and roundtrip safely.
    NoteModel special;
    special.id = "nul-nan";
    special.content = std::string("before\0after", 12);
    special.activeOpacityOverride = std::numeric_limits<float>::quiet_NaN();
    const std::string serialized = serializeNotesJson({special});
    REQUIRE_FALSE(serialized.empty());
    std::vector<NoteModel> roundtripped;
    REQUIRE(deserializeNotesJson(serialized, roundtripped, err));
    REQUIRE(roundtripped.size() == 1);
    REQUIRE(roundtripped[0].content.size() == 12);
    REQUIRE(roundtripped[0].content == special.content);
}

TEST_CASE("DebouncedSaver coalesces 100 rapid writes to <= 2 saves and supports flushNow", "[storage]") {
    FakeClock clock(1000);
    uint64_t invoked = 0;
    bool shouldFail = false;

    DebouncedSaver saver(
        clock,
        [&]() -> bool {
            ++invoked;
            return !shouldFail;
        },
        300);

    REQUIRE_FALSE(saver.isDirty());
    REQUIRE_FALSE(saver.nextDueInMs().has_value());

    // 100 rapid keystrokes spaced 5ms apart (495ms total).
    for (int i = 0; i < 100; ++i) {
        saver.markDirty();
        (void)saver.tick();
        if (i < 99) {
            clock.advanceMs(5);
        }
    }
    REQUIRE(invoked == 0);
    REQUIRE(saver.isDirty());
    REQUIRE(saver.nextDueInMs().value() == 300);

    clock.advanceMs(299);
    REQUIRE_FALSE(saver.tick());
    REQUIRE(invoked == 0);

    clock.advanceMs(1);
    REQUIRE(saver.tick());
    REQUIRE(invoked == 1);
    REQUIRE(saver.saveCount() == 1);
    REQUIRE_FALSE(saver.isDirty());
    REQUIRE_FALSE(saver.nextDueInMs().has_value());

    // Failure keeps dirty flag set so unsaved changes are retried and never silently lost.
    shouldFail = true;
    saver.markDirty();
    REQUIRE_FALSE(saver.flushNow());
    REQUIRE(saver.isDirty());
    REQUIRE(saver.failedSaveCount() == 1);

    shouldFail = false;
    REQUIRE(saver.flushNow());
    REQUIRE_FALSE(saver.isDirty());
    REQUIRE(saver.saveCount() == 2);

    // P2-1 regression: maxDelayMs ceiling flushes during marathon typing,
    // setDebounceMs shrinks active deadline, and re-entrant markDirty() inside saveFn is preserved.
    uint64_t marathonSaves = 0;
    bool triggerReentrant = false;
    DebouncedSaver marathon(
        clock,
        [&]() -> bool {
            ++marathonSaves;
            if (triggerReentrant) {
                triggerReentrant = false;
                marathon.markDirty();
            }
            return true;
        },
        300,
        600);

    for (int i = 0; i < 6; ++i) {
        marathon.markDirty();
        clock.advanceMs(100);
        (void)marathon.tick();
    }
    REQUIRE(marathonSaves == 1);
    REQUIRE_FALSE(marathon.isDirty());

    // Lowering debounceMs while dirty shrinks remaining deadline immediately.
    marathon.setDebounceMs(1000);
    marathon.markDirty();
    REQUIRE(marathon.nextDueInMs().value() == 600);
    marathon.setDebounceMs(100);
    REQUIRE(marathon.nextDueInMs().value() == 100);

    // Re-entrant markDirty() during saveFn keeps dirty flag set.
    triggerReentrant = true;
    REQUIRE(marathon.flushNow());
    REQUIRE(marathon.isDirty());
    REQUIRE(marathon.flushNow());
    REQUIRE_FALSE(marathon.isDirty());
}

TEST_CASE("ArchiveStore and CachedPreferences persist atomically and skip no-op writes", "[storage]") {
    ScopedDataSandbox sandbox("gn_arch_prefs");
    FaultInjectingFileOps fileOps;

    JsonArchiveStore archive(sandbox.path() / "archive.json", fileOps);
    REQUIRE(archive.load().status == LoadStatus::NotFound);

    archive.upsert(makeSampleNote("a1", "Meeting notes about Liquid Glass", NoteTint::Sunbeam));
    archive.upsert(makeSampleNote("a2", "周末采购清单：牛奶、鸡蛋", NoteTint::Sage));

    REQUIRE(archive.items().size() == 2);
    REQUIRE(archive.items()[0].id == "a2"); // Newest first.
    REQUIRE(archive.search("liquid").size() == 1);
    REQUIRE(archive.search("牛奶").size() == 1);
    REQUIRE(archive.search("").size() == 2);

    std::string err;
    REQUIRE(archive.save(err));

    JsonArchiveStore reloadedArchive(sandbox.path() / "archive.json", fileOps);
    REQUIRE(reloadedArchive.load().status == LoadStatus::Ok);
    REQUIRE(reloadedArchive.items().size() == 2);
    REQUIRE(reloadedArchive.findById("a1").has_value());
    REQUIRE(reloadedArchive.findById("a1")->archived);

    // CachedPreferences skips redundant writes on identical settings.
    CachedPreferences prefs(sandbox.path() / "settings.json", fileOps);
    REQUIRE(prefs.load().status == LoadStatus::NotFound);
    fileOps.resetCounters();

    bool changed = true;
    REQUIRE(prefs.update(prefs.get(), err, &changed));
    REQUIRE_FALSE(changed);
    REQUIRE(fileOps.writeCalls == 0);

    AppSettings updated = prefs.get();
    updated.themeMode = ThemeMode::Dark;
    updated.dockHoverDelayMs = 240;
    REQUIRE(prefs.update(updated, err, &changed));
    REQUIRE(changed);
    REQUIRE(fileOps.writeCalls == 1);

    CachedPreferences reloadedPrefs(sandbox.path() / "settings.json", fileOps);
    REQUIRE(reloadedPrefs.load().status == LoadStatus::Ok);
    REQUIRE(reloadedPrefs.get().themeMode == ThemeMode::Dark);
    REQUIRE(reloadedPrefs.get().dockHoverDelayMs == 240);
}
