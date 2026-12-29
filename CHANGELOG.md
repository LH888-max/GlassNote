# Changelog

All notable changes to GlassNote will be documented in this file.

## [0.1.0] - 2026-12-29
### Added
- 定稿纯原生 **C++20 + Win32 + `Windows.UI.Composition` + Direct2D 1.3 (HLSL) + DirectWrite + `MSFTEDIT` (`TxDrawD2D`)** 架构（零 Qt / WebView2 / Electron / .NET 依赖）。
- 落地 8 份零冗余、防截断字节硬控规范文档与 Git 提交/推送纪律。
- 搭建 11 模块物理隔离 `CMakeLists.txt`、`CMakePresets.json`（`dev`/`real-window`/`asan`）、`cmake/arch_guards.cmake`（含自检）、`cmake/GlassNote.manifest.in`、`tools/audit_perf_hotpaths.py`、`tools/lint_diff.ps1`、`tools/pre_commit_hook.ps1`、`tools/dev.ps1`、`tools/gate.ps1` 与首条 T1 冒烟测试。
