# Changelog

All notable changes to GlassNote will be documented in this file.

## [0.2.0] - 2026-12-29
### Added
- **`gn_domain`**：实现 `NoteModel`、6 款莫兰迪 `NoteTint`、`DockEdge`、`ThemeMode`、`FontSpec`（全局默认 + 单便签独立覆盖）、`AppSettings`（含细粒度 `diffSettings`）、`IClock` 时间接缝与 `DisplayLayout`（64 位安全负坐标多屏/混 DPI/拔屏钳制）。
- **`gn_storage`**：静态源码引入 MIT `yyjson` v0.10.0；实现宽字符 Unicode `DataPaths`、64 MiB 分块有界读取 `LocalFileOps`（`_commit` 落盘 + 原子替换）、防 `.bak` 污染的 `AtomicJsonWriter`、严格整数饱和 `json_codec`、`JsonNoteRepository`、`JsonArchiveStore`、`DebouncedSaver`（300ms 防抖 + `maxDelayMs` + `flushNow()`）与零冗余写盘 `CachedPreferences`。
- **`gn_app`**：实现事务性归档/恢复与强制确认永久删除的 `NoteManager`、外边缘吸附/过边穿透兼容/防误触悬停与焦点保护的 `DockStateMachine`、UAF 安全的细粒度 `PreferencesBus` 与 `StartupProfiler`。
- **T1 自动化测试与守卫加固**：静态源码引入 `Catch2` v3.7.1，落地快链测试体 `gn_tests_t1_core`（`test_domain`/`test_storage`/`test_app`/`test_devil_boundaries`，共 18 用例 / 3,055 断言），覆盖断流写盘、坏 JSON 自动回退 `.bak`、Unicode 目录、负坐标多屏、500 便签与 1 MiB 正文字节往返；`dev` 与 `asan` 预设 100% 绿灯，独立对抗审查 `0 P0 / 0 P1`。

## [0.1.0] - 2026-12-29
### Added
- 定稿纯原生 **C++20 + Win32 + `Windows.UI.Composition` + Direct2D 1.3 (HLSL) + DirectWrite + `MSFTEDIT` (`TxDrawD2D`)** 架构（零 Qt / WebView2 / Electron / .NET 依赖）。
- 落地 8 份零冗余、防截断字节硬控规范文档与 Git 提交/推送纪律。
- 搭建 11 模块物理隔离 `CMakeLists.txt`、`CMakePresets.json`（`dev`/`real-window`/`asan`）、`cmake/arch_guards.cmake`（含自检）、`cmake/GlassNote.manifest.in`、`tools/audit_perf_hotpaths.py`、`tools/lint_diff.ps1`、`tools/pre_commit_hook.ps1`、`tools/dev.ps1`、`tools/gate.ps1` 与首条 T1 冒烟测试。
