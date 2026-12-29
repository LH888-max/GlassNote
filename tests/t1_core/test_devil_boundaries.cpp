#include "catch_amalgamated.hpp"

#include "app/note_manager.h"
#include "storage/archive_store.h"
#include "storage/cached_preferences.h"
#include "storage/note_repository.h"
#include "support/fake_clock.h"
#include "support/fault_file_ops.h"
#include "support/test_sandbox.h"

#include <filesystem>
#include <string>
#include <vector>

using namespace gn::app;
using namespace gn::domain;
using namespace gn::storage;
using namespace gn::test;

TEST_CASE("Devil boundary: 500 notes roundtrip across multi-monitor negative coords", "[devil]") {
    ScopedDataSandbox sandbox("gn_devil_500");
    LocalFileOps fileOps;
    FakeClock clock(10000);

    JsonNoteRepository repo(sandbox.path() / "notes.json", fileOps);
    JsonArchiveStore archive(sandbox.path() / "archive.json", fileOps);
    CachedPreferences prefs(sandbox.path() / "settings.json", fileOps);
    REQUIRE(prefs.load().status == LoadStatus::NotFound);

    NoteManager writer(repo, archive, prefs, clock);
    REQUIRE(writer.load().notesOutcome.status == LoadStatus::NotFound);

    for (int i = 0; i < 500; ++i) {
        const auto& created = writer.createNote(
            "便签 #" + std::to_string(i),
            "正文行1\r\nEmoji 🎯 索引=" + std::to_string(i));
        const std::string id = created.id;
        const auto tint = static_cast<NoteTint>(i % kNoteTintCount);
        REQUIRE(writer.updateTint(id, tint));
        REQUIRE(writer.updateBounds(id, RectI{-1920 + (i % 40) * 80, (i % 20) * 40, 320, 260}));
        if (i % 5 == 0) {
            REQUIRE(writer.updateCustomFont(id, FontSpec{"Cascadia Mono", 13.0f}));
        }
        clock.advanceMs(1);
    }
    REQUIRE(writer.flushNow());
    REQUIRE(writer.activeNotes().size() == 500);

    // Reload into a fresh manager and verify 100% fidelity.
    JsonNoteRepository repo2(sandbox.path() / "notes.json", fileOps);
    JsonArchiveStore archive2(sandbox.path() / "archive.json", fileOps);
    NoteManager reader(repo2, archive2, prefs, clock);
    const LoadReport report = reader.load();
    REQUIRE(report.notesOutcome.status == LoadStatus::Ok);
    REQUIRE(reader.activeNotes().size() == 500);
    for (size_t i = 0; i < 500; ++i) {
        REQUIRE(reader.activeNotes()[i] == writer.activeNotes()[i]);
    }
}

TEST_CASE("Devil boundary: 1 MiB UTF-8/Emoji/CRLF single note exact byte roundtrip", "[devil]") {
    ScopedDataSandbox sandbox("gn_devil_1mb");
    LocalFileOps fileOps;
    FakeClock clock(20000);

    JsonNoteRepository repo(sandbox.path() / "notes.json", fileOps);
    JsonArchiveStore archive(sandbox.path() / "archive.json", fileOps);
    CachedPreferences prefs(sandbox.path() / "settings.json", fileOps);
    REQUIRE(prefs.load().status == LoadStatus::NotFound);

    const std::string chunk =
        "GlassNote 液态玻璃压测片段 🚀✨ \"quoted\" \\\\ backslash\r\n"
        "- [ ] Check UTF-8 & CRLF integrity 1234567890\n";
    std::string megabyteBody;
    megabyteBody.reserve(1024 * 1024 + chunk.size());
    while (megabyteBody.size() < 1024 * 1024) {
        megabyteBody += chunk;
    }
    REQUIRE(megabyteBody.size() >= 1024 * 1024);

    NoteManager mgr(repo, archive, prefs, clock);
    const std::string id = mgr.createNote("1MiB-Note", megabyteBody).id;
    REQUIRE(mgr.flushNow());

    std::vector<NoteModel> reloaded;
    REQUIRE(repo.loadAll(reloaded).status == LoadStatus::Ok);
    REQUIRE(reloaded.size() == 1);
    REQUIRE(reloaded[0].id == id);
    REQUIRE(reloaded[0].content.size() == megabyteBody.size());
    REQUIRE(reloaded[0].content == megabyteBody);
}

TEST_CASE("Devil boundary: 100 rounds create/archive/restore/delete with zero leaks or orphan tmp", "[devil]") {
    ScopedDataSandbox sandbox("gn_devil_100");
    FaultInjectingFileOps fileOps;
    FakeClock clock(30000);

    JsonNoteRepository repo(sandbox.path() / "notes.json", fileOps);
    JsonArchiveStore archive(sandbox.path() / "archive.json", fileOps);
    CachedPreferences prefs(sandbox.path() / "settings.json", fileOps);
    REQUIRE(prefs.load().status == LoadStatus::NotFound);

    NoteManager mgr(repo, archive, prefs, clock);
    std::string err;

    for (int round = 0; round < 100; ++round) {
        const std::string id = mgr.createNote(
            "Round-" + std::to_string(round),
            "Body-" + std::to_string(round)).id;
        REQUIRE(mgr.updateContent(id, "Edited-" + std::to_string(round)));
        REQUIRE(mgr.flushNow());

        REQUIRE(mgr.archiveNote(id, err));
        REQUIRE(mgr.findActive(id) == nullptr);
        REQUIRE(mgr.findArchived(id).has_value());

        REQUIRE(mgr.restoreNote(id, err));
        REQUIRE(mgr.findActive(id) != nullptr);
        REQUIRE_FALSE(mgr.findArchived(id).has_value());

        REQUIRE(mgr.archiveNote(id, err));
        REQUIRE(mgr.permanentlyDeleteArchived(id, true, err));
        clock.advanceMs(10);
    }

    REQUIRE(mgr.activeNotes().empty());
    REQUIRE(mgr.archivedNotes().empty());

    // Assert zero orphan .tmp files remain in sandbox.
    for (const auto& entry : std::filesystem::directory_iterator(sandbox.path())) {
        REQUIRE(entry.path().extension() != ".tmp");
    }
}
