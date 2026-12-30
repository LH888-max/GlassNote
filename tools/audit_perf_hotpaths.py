#!/usr/bin/env python3
"""Static architecture, doc-budget, hygiene, and hot-path anti-pattern auditor for GlassNote."""

from __future__ import annotations

import argparse
import pathlib
import re
import sys
from dataclasses import dataclass

ROOT = pathlib.Path(__file__).resolve().parent.parent

# Canonical documentation whitelist and hard byte ceilings (prevents bloat & context truncation)
DOC_BUDGETS: dict[str, int] = {
    "AGENTS.md": 6 * 1024,
    "ITERATION_PLAN.md": 6 * 1024,
    "README.md": 4 * 1024,
    "CHANGELOG.md": 12 * 1024,
    "docs/CODE_MAP.md": 4 * 1024,
    "docs/ARCHITECTURE.md": 6 * 1024,
    "docs/DESIGN_SYSTEM.md": 6 * 1024,
    "docs/PERFORMANCE_AND_UX_CONTRACT.md": 8 * 1024,
}

RULES: dict[str, tuple[re.Pattern[str], str]] = {
    "STALE_QT_REFERENCE": (
        re.compile(r"(#include\s*<(?:Q[A-Z]\w*|Qt\w+)|find_package\s*\(\s*Qt6|Qt6::)"),
        "Remove stale Qt reference; GlassNote uses pure C++20 + Win32 + DComp + Direct2D.",
    ),
    "WIN32_HEADER_LEAK": (
        re.compile(
            r"#include\s*<(?:windows|d2d1[^>]*|d3d11[^>]*|dcomp|dxgi[^>]*|dwrite[^>]*|textserv|dwmapi|windows\.ui\.composition[^>]*)\.h>",
            re.IGNORECASE,
        ),
        "Confine Win32/Direct2D/DComp/RichEdit headers strictly to platform/.",
    ),
    "RAW_NEW_DELETE": (
        re.compile(r"(?:^|[^A-Za-z0-9_])delete(?:\s*\[\])?\s+[A-Za-z_]"),
        "Replace raw delete with std::unique_ptr, ComPtr, or RAII wrapper.",
    ),
    "SYNC_FILE_IO_IN_UI": (
        re.compile(r"\b(?:std::ofstream|std::ifstream|CreateFileW|WriteFile)\b"),
        "Route file I/O through gn_app -> gn_storage (no sync file I/O in ui/).",
    ),
    "HARDCODED_COLOR_IN_UI": (
        re.compile(r"(?:#[0-9A-Fa-f]{6}\b|ColorF\s*\(\s*0x[0-9A-Fa-f]+)"),
        "Move color literals into ui/kit/theme_tokens.h single source of truth.",
    ),
    "UNBOUNDED_POLLING_TIMER": (
        re.compile(r"\bSetTimer\s*\("),
        "Keep timer scheduling inside platform/ or ui/kit/ with deterministic KillTimer.",
    ),
    "LOCAL_PATH_LEAK": (
        re.compile(
            r"(?<![A-Za-z])[A-Za-z]:(?:\\\\|\\|/)(?:Users|software|Projects|Workspace|Program Files|Windows Kits|AppData)",
            re.IGNORECASE,
        ),
        "Remove hardcoded local drive/system path; use relative paths, KnownFolder API, or dynamic discovery.",
    ),
    "NO_SLEEP_IN_UNIT_TESTS": (
        re.compile(r"\b(?:Sleep|sleep_for|sleep_until)\s*\("),
        "Use FakeClock instead of real Sleep()/sleep_for() in T1/T2 tests for speed and zero flakiness.",
    ),
}


@dataclass(frozen=True)
class Finding:
    rule: str
    path: str
    line: int
    hint: str


def iter_files(subdir: str, exts: tuple[str, ...]) -> list[pathlib.Path]:
    base = ROOT / subdir
    if not base.exists():
        return []
    out: list[pathlib.Path] = []
    for p in base.rglob("*"):
        if not p.is_file() or p.suffix.lower() not in exts:
            continue
        rel = p.relative_to(ROOT).as_posix()
        if rel.startswith(("src/third_party/", "_build/", "build/", "_install/", "Final_Releases/")):
            continue
        out.append(p)
    return sorted(out)


def scan_file(path: pathlib.Path, rule_ids: list[str], findings: list[Finding]) -> None:
    rel = path.relative_to(ROOT).as_posix()
    text = path.read_text(encoding="utf-8", errors="replace")
    lines = text.splitlines()
    for rule_id in rule_ids:
        pat, hint = RULES[rule_id]
        for idx, line in enumerate(lines, start=1):
            if pat.search(line):
                findings.append(Finding(rule_id, rel, idx, hint))


def audit_docs(findings: list[Finding]) -> int:
    total_doc_bytes = 0
    for p in sorted(ROOT.rglob("*.md")):
        rel = p.relative_to(ROOT).as_posix()
        if rel.startswith(("src/third_party/", "_build/", "build/", "_install/", "Final_Releases/", ".git/")):
            continue
        if rel not in DOC_BUDGETS:
            findings.append(
                Finding(
                    "STRAY_DOC_FILE",
                    rel,
                    1,
                    "Only the 8 canonical markdown docs are allowed; merge content or delete draft.",
                )
            )
            continue
        size = p.stat().st_size
        total_doc_bytes += size
        limit = DOC_BUDGETS[rel]
        if size > limit:
            findings.append(
                Finding(
                    "DOC_SIZE_EXCEEDED",
                    rel,
                    1,
                    f"{rel} is {size} B (hard ceiling {limit} B); tighten prose to prevent bloat/truncation.",
                )
            )
    for req_rel in DOC_BUDGETS:
        if not (ROOT / req_rel).exists():
            findings.append(Finding("MISSING_CANONICAL_DOC", req_rel, 1, f"Missing canonical doc: {req_rel}"))
    return total_doc_bytes


def run_audit() -> tuple[list[Finding], int]:
    findings: list[Finding] = []
    total_doc_bytes = audit_docs(findings)

    cpp_exts = (".h", ".hpp", ".cpp", ".c", ".hlsl")
    src_files = iter_files("src", cpp_exts)
    platform_files = iter_files("platform", cpp_exts)
    ui_files = iter_files("ui", cpp_exts)
    ui_feature_files = [
        p
        for p in ui_files
        if p.relative_to(ROOT).as_posix().startswith(("ui/note/", "ui/dock/", "ui/tray/", "ui/panels/"))
    ]
    ui_non_kit_files = [
        p for p in ui_files if not p.relative_to(ROOT).as_posix().startswith("ui/kit/")
    ]
    test_files = iter_files("tests", cpp_exts)

    for p in src_files + ui_files:
        scan_file(p, ["WIN32_HEADER_LEAK", "STALE_QT_REFERENCE", "RAW_NEW_DELETE", "LOCAL_PATH_LEAK"], findings)
    for p in platform_files:
        scan_file(p, ["STALE_QT_REFERENCE", "RAW_NEW_DELETE", "LOCAL_PATH_LEAK"], findings)
    for p in ui_files:
        scan_file(p, ["SYNC_FILE_IO_IN_UI"], findings)
    for p in ui_feature_files:
        scan_file(p, ["HARDCODED_COLOR_IN_UI"], findings)
    for p in src_files + ui_non_kit_files:
        scan_file(p, ["UNBOUNDED_POLLING_TIMER"], findings)
    for p in test_files:
        scan_file(p, ["STALE_QT_REFERENCE", "LOCAL_PATH_LEAK"], findings)
        rel = p.relative_to(ROOT).as_posix()
        if rel.startswith(("tests/t1_core/", "tests/t2_ui/")):
            scan_file(p, ["NO_SLEEP_IN_UNIT_TESTS"], findings)

    cmake_files = [ROOT / "CMakeLists.txt"] + iter_files("cmake", (".cmake",))
    for p in cmake_files:
        if p.exists():
            scan_file(p, ["STALE_QT_REFERENCE", "LOCAL_PATH_LEAK"], findings)

    script_files = iter_files("tools", (".ps1", ".psm1", ".py"))
    for p in script_files:
        if p.name == "audit_perf_hotpaths.py":
            continue
        scan_file(p, ["LOCAL_PATH_LEAK"], findings)

    return findings, total_doc_bytes


def run_self_test() -> int:
    samples = {
        "STALE_QT_REFERENCE": "#include <QWidget>",
        "WIN32_HEADER_LEAK": "#include <windows.h>",
        "RAW_NEW_DELETE": "delete ptr;",
        "SYNC_FILE_IO_IN_UI": "std::ofstream out(p);",
        "HARDCODED_COLOR_IN_UI": "const char* c = \"#007AFF\";",
        "UNBOUNDED_POLLING_TIMER": "SetTimer(hwnd, 1, 16, nullptr);",
        "LOCAL_PATH_LEAK": "const char* p = \"C:\\\\Users\\\\demo\\\\file\";",
        "NO_SLEEP_IN_UNIT_TESTS": "std::this_thread::sleep_for(std::chrono::milliseconds(180));",
    }
    failures = 0
    for rule_id, sample in samples.items():
        pat, _ = RULES[rule_id]
        if not pat.search(sample):
            print(f"SELF-TEST FAIL: {rule_id} did not match sample", file=sys.stderr)
            failures += 1
    if failures == 0:
        print(f"audit_perf_hotpaths self-test OK ({len(samples)}/{len(samples)} rules + {len(DOC_BUDGETS)} doc ceilings)")
    return 1 if failures else 0


def main() -> int:
    parser = argparse.ArgumentParser(description="GlassNote static hotpath, doc-budget & hygiene auditor")
    parser.add_argument("--self-test", action="store_true", help="Verify all regex rules match known-bad samples")
    args = parser.parse_args()

    if args.self_test:
        return run_self_test()

    findings, total_doc_bytes = run_audit()
    if findings:
        for f in findings:
            print(f"[{f.rule}] {f.path}:{f.line} -> {f.hint}", file=sys.stderr)
        print(f"AUDIT FAILED: {len(findings)} violation(s)", file=sys.stderr)
        return 1

    agents_bytes = (ROOT / "AGENTS.md").stat().st_size
    print(
        f"audit_perf_hotpaths OK: 0 violations "
        f"(AGENTS.md={agents_bytes}/{DOC_BUDGETS['AGENTS.md']} B, 8 docs total={total_doc_bytes} B)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
