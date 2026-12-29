# Changelog

All notable changes to GlassNote will be documented in this file.

## [0.3.0] - 2026-12-30
### Added
- **`gn_platform`**：实现 `WinHandle` RAII（含 `ScopedOleInit`）、`ScreenBounds`（`PerMonitorV2` 负坐标/混 DPI/拔屏钳制与 `clampNoteBoundsToDisplay`）、`SystemPrefsObserver`（暗色/减透明/减动效/高对比度无轮询事件响应）与 `ProcessMetricsSnapshot`。
- **`gn_glass_gfx`**：实现全局共享单设备 `D2DDeviceHub`（混合引擎：DWM 硬件 GPU `Windows.UI.Composition` `HostBackdropBrush` 实时背景模糊 + 轻量化 WARP 前景层，附 `--hw-d3d` 选项与设备丢失全窗安全重建）；编译期 `fxc` HLSL `liquid_glass.hlsl`（解析 G2 超椭圆 `k=4.4`、6 色莫兰迪染色与安全幕、1px 物理定向菲涅尔内高光、零空转光标微光泽与三级降级）；`DCompBackdrop`（`SaturationEffect` → DPI 缩放 `GaussianBlurEffect` + G2 超椭圆 `CompositionGeometricClip`，失焦不发灰）。
- **无窗口富文本与首张可编辑浮窗**：实现基于原生无窗口 `MSFTEDIT` (`TxDrawD2D`) 的 `WindowlessRichEdit`（纯 C++20 `ITextSurface` 契约，支持中文拼音 IME、Emoji、LF/CRLF 行尾保真、撤销/重做与剪贴板，空闲 0 定时器）；实现 `GlassNoteWindow`（原生无边框 `HTCAPTION` 零抖动拖动、双击置顶、`WM_QUERYENDSESSION` 同步强刷与 `+16ms` 重试防抖保存）与 `ui/kit/theme_tokens` 全 6 色浅深色光学令牌。
- **实测基线与全绿验收**：Release `GlassNote.exe` **`383 KiB`**；Win11 150% DPI 冷启动至首帧 **`33 ms`**；单窗私有内存 **`6.64 MiB`**（`--solid` `5.96 MiB`）；空闲定时器 **`0`**；T1+T2（含 6 色 × 浅深色 × 全 3 级 × 白灰黑底默认 `0.94` 不透明度 WCAG ≥ 4.5:1 与 `TxDrawD2D` 真实字形像素回读）在 `dev` 与 `ASan` 100% 绿灯，独立对抗复审 **`0 P0 / 0 P1`**。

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
